#include "app/canvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <string>
#include <vector>

#include "core/lang.h"

namespace aim::app {

namespace {

// Центр пикселя GDI+ — целая точка, у SDL — середина клетки.
constexpr float kPixelCenter = 0.5F;
// Край сглаженной фигуры: полпикселя внутрь и наружу.
constexpr float kFeather = 0.5F;

struct Pt {
    float x = 0;
    float y = 0;
};

SDL_FColor to_fcolor(core::Rgba c, float coverage = 1.0F) {
    return {static_cast<float>(c.r) / 255.0F, static_cast<float>(c.g) / 255.0F,
            static_cast<float>(c.b) / 255.0F,
            static_cast<float>(c.a) / 255.0F * std::clamp(coverage, 0.0F, 1.0F)};
}

// Буферы фигур — одни на все кадры: после первых кадров фигура не
// выделяет памяти (AUD-39, D-69). Рисует один поток — главный.
struct Scratch {
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    std::vector<Pt> points;  // контур фигуры
    std::vector<int> inner;
    std::vector<int> outer;
    std::vector<std::array<int, 4>> ring;
    bool batching = false;  // Canvas::begin_batch: фигуры копятся до end_batch
};

Scratch& scratch() {
    static Scratch s;
    return s;
}

// Сборщик треугольников одного вызова SDL_RenderGeometry; в пакете —
// треугольники копятся к прежним и рисуются в Canvas::end_batch.
class Mesh {
public:
    Mesh() : s_(scratch()) {
        if (s_.batching) return;
        s_.vertices.clear();
        s_.indices.clear();
    }
    int vertex(Pt p, SDL_FColor c) {
        s_.vertices.push_back({{p.x, p.y}, c, {0, 0}});
        return static_cast<int>(s_.vertices.size()) - 1;
    }
    void triangle(int a, int b, int c) { s_.indices.insert(s_.indices.end(), {a, b, c}); }
    void quad(int a, int b, int c, int d) {  // a-b — одна сторона, d-c — другая
        triangle(a, b, c);
        triangle(a, c, d);
    }
    void draw(SDL_Renderer* r) const {
        if (!s_.batching) flush(r);
    }
    /// Нарисовать накопленное одним вызовом и начать с чистого.
    static void flush(SDL_Renderer* r) {
        Scratch& s = scratch();
        if (!s.indices.empty())
            SDL_RenderGeometry(r, nullptr, s.vertices.data(), static_cast<int>(s.vertices.size()),
                               s.indices.data(), static_cast<int>(s.indices.size()));
        s.vertices.clear();
        s.indices.clear();
    }

private:
    Scratch& s_;
};

// Точки эллипса с центром (cx, cy) и полуосями rx, ry — по часовой стрелке
// в координатах окна; в общем буфере контура.
const std::vector<Pt>& ellipse_points(float cx, float cy, float rx, float ry) {
    const float r = std::max(rx, ry);
    const int n = std::clamp(static_cast<int>(r * 1.5F), 16, 128);
    std::vector<Pt>& pts = scratch().points;
    pts.clear();
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * std::numbers::pi * i / n;
        pts.push_back(
            {cx + rx * static_cast<float>(std::cos(a)), cy + ry * static_cast<float>(std::sin(a))});
    }
    return pts;
}

// Контур скруглённого прямоугольника, как CreatePathForDrawRoundRect
// GraphABC: стороны x1…x2−1 и y1…y2−1, углы — четверти эллипса w×h; в
// общем буфере контура.
const std::vector<Pt>& round_rect_points(int x1, int y1, int x2, int y2, int w, int h) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    const float left = static_cast<float>(x1) + kPixelCenter;
    const float top = static_cast<float>(y1) + kPixelCenter;
    const float right = static_cast<float>(x2 - 1) + kPixelCenter;
    const float bottom = static_cast<float>(y2 - 1) + kPixelCenter;
    const float rx = std::min(static_cast<float>(w) / 2.0F, (right - left) / 2.0F);
    const float ry = std::min(static_cast<float>(h) / 2.0F, (bottom - top) / 2.0F);
    std::vector<Pt>& pts = scratch().points;
    pts.clear();
    if (rx <= 0 || ry <= 0) {
        pts.insert(pts.end(), {{left, top}, {right, top}, {right, bottom}, {left, bottom}});
        return pts;
    }
    const int steps = std::clamp(static_cast<int>(std::max(rx, ry)), 2, 16);
    const auto corner = [&](float cx, float cy, double from_deg) {
        for (int i = 0; i <= steps; ++i) {
            const double a = (from_deg + 90.0 * i / steps) * std::numbers::pi / 180.0;
            pts.push_back({cx + rx * static_cast<float>(std::cos(a)),
                           cy + ry * static_cast<float>(std::sin(a))});
        }
    };
    corner(right - rx, top + ry, 270);
    corner(right - rx, bottom - ry, 0);
    corner(left + rx, bottom - ry, 90);
    corner(left + rx, top + ry, 180);
    return pts;
}

// Нормаль наружу в вершине i выпуклого контура (обход по часовой стрелке в
// координатах окна), длиной под угол: смещение на d сдвигает обе стороны на d.
Pt outward(const std::vector<Pt>& p, std::size_t i) {
    const std::size_t n = p.size();
    const Pt prev = p[(i + n - 1) % n];
    const Pt cur = p[i];
    const Pt next = p[(i + 1) % n];
    const auto normal = [](Pt a, Pt b) {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::hypot(dx, dy);
        if (len == 0) return Pt{0, 0};
        return Pt{dy / len, -dx / len};
    };
    const Pt n1 = normal(prev, cur);
    const Pt n2 = normal(cur, next);
    Pt m{n1.x + n2.x, n1.y + n2.y};
    const float len = std::hypot(m.x, m.y);
    if (len < 1e-6F) return n1;
    m = {m.x / len, m.y / len};
    const float cosine = std::max(m.x * n1.x + m.y * n1.y, 0.25F);
    return {m.x / cosine, m.y / cosine};
}

// Залить выпуклый контур со сглаженным краем.
void fill_convex(SDL_Renderer* r, const std::vector<Pt>& p, core::Rgba color) {
    if (p.size() < 3 || color.a == 0) return;
    Mesh mesh;
    const SDL_FColor solid = to_fcolor(color);
    const SDL_FColor clear = to_fcolor(color, 0);
    Pt center{0, 0};
    for (const Pt& v : p) {
        center.x += v.x;
        center.y += v.y;
    }
    center = {center.x / static_cast<float>(p.size()), center.y / static_cast<float>(p.size())};
    const int c = mesh.vertex(center, solid);
    const std::size_t n = p.size();
    std::vector<int>& inner = scratch().inner;
    std::vector<int>& outer = scratch().outer;
    inner.resize(n);
    outer.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Pt o = outward(p, i);
        Pt in{p[i].x - o.x * kFeather, p[i].y - o.y * kFeather};
        // Фигура уже двух пикселей: внутренний край не заходит за центр.
        if (std::hypot(in.x - center.x, in.y - center.y) >
            std::hypot(p[i].x - center.x, p[i].y - center.y))
            in = center;
        inner[i] = mesh.vertex(in, solid);
        outer[i] = mesh.vertex({p[i].x + o.x * kFeather, p[i].y + o.y * kFeather}, clear);
    }
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t j = (i + 1) % n;
        mesh.triangle(c, inner[i], inner[j]);
        mesh.quad(inner[i], inner[j], outer[j], outer[i]);
    }
    mesh.draw(r);
}

// Обвести замкнутый контур пером ширины width со сглаженными краями.
void stroke_closed(SDL_Renderer* r, const std::vector<Pt>& p, float width, core::Rgba color) {
    if (p.size() < 3 || color.a == 0 || width <= 0) return;
    // Тоньше пикселя — край виден слабее, как у GDI+.
    const float coverage = std::min(width, 1.0F);
    const float half_core = std::max(width / 2.0F - kFeather, 0.0F);
    const float half_all = std::max(width, 1.0F) / 2.0F + kFeather;
    const SDL_FColor solid = to_fcolor(color, coverage);
    const SDL_FColor clear = to_fcolor(color, 0);
    Mesh mesh;
    const std::size_t n = p.size();
    std::vector<std::array<int, 4>>& ring = scratch().ring;
    ring.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Pt o = outward(p, i);
        const auto at = [&](float d) { return Pt{p[i].x + o.x * d, p[i].y + o.y * d}; };
        ring[i] = {mesh.vertex(at(-half_all), clear), mesh.vertex(at(-half_core), solid),
                   mesh.vertex(at(half_core), solid), mesh.vertex(at(half_all), clear)};
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto& a = ring[i];
        const auto& b = ring[(i + 1) % n];
        for (std::size_t k = 0; k < 3; ++k)
            mesh.quad(a[k], b[k], b[k + 1], a[k + 1]);
    }
    mesh.draw(r);
}

// Отрезок пером ширины width: торцы плоские, края сглажены.
void stroke_segment(Mesh& mesh, Pt a, Pt b, float width, core::Rgba color) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::hypot(dx, dy);
    if (len == 0) return;
    const Pt n{-dy / len, dx / len};
    const float coverage = std::min(width, 1.0F);
    const float half_core = std::max(width / 2.0F - kFeather, 0.0F);
    const float half_all = std::max(width, 1.0F) / 2.0F + kFeather;
    const SDL_FColor solid = to_fcolor(color, coverage);
    const SDL_FColor clear = to_fcolor(color, 0);
    const auto off = [&](Pt p, float d) { return Pt{p.x + n.x * d, p.y + n.y * d}; };
    const std::array<float, 4> ds{-half_all, -half_core, half_core, half_all};
    std::array<int, 4> va{};
    std::array<int, 4> vb{};
    for (std::size_t k = 0; k < 4; ++k) {
        const SDL_FColor c = (k == 0 || k == 3) ? clear : solid;
        va[k] = mesh.vertex(off(a, ds[k]), c);
        vb[k] = mesh.vertex(off(b, ds[k]), c);
    }
    for (std::size_t k = 0; k < 3; ++k)
        mesh.quad(va[k], vb[k], vb[k + 1], va[k + 1]);
}

// Дуга окружности (центр c, радиус radius) пером ширины width: от угла from
// на sweep радиан (углы окна: π/2 — вниз); края сглажены, торцы — по радиусу.
void stroke_arc(SDL_Renderer* r, Pt c, float radius, double from, double sweep, float width,
                core::Rgba color) {
    if (color.a == 0 || width <= 0 || radius <= 0) return;
    const float coverage = std::min(width, 1.0F);
    const float half_core = std::max(width / 2.0F - kFeather, 0.0F);
    const float half_all = std::max(width, 1.0F) / 2.0F + kFeather;
    const SDL_FColor solid = to_fcolor(color, coverage);
    const SDL_FColor clear = to_fcolor(color, 0);
    const int n = std::clamp(static_cast<int>(radius * std::abs(sweep)), 8, 128);
    Mesh mesh;
    std::array<int, 4> prev{};
    for (int i = 0; i <= n; ++i) {
        const double a = from + sweep * i / n;
        const auto dx = static_cast<float>(std::cos(a));
        const auto dy = static_cast<float>(std::sin(a));
        const auto at = [&](float d) {
            return Pt{c.x + (radius + d) * dx, c.y + (radius + d) * dy};
        };
        const std::array<int, 4> cur{
            mesh.vertex(at(-half_all), clear), mesh.vertex(at(-half_core), solid),
            mesh.vertex(at(half_core), solid), mesh.vertex(at(half_all), clear)};
        if (i > 0) {
            for (std::size_t k = 0; k < 3; ++k)
                mesh.quad(prev[k], cur[k], cur[k + 1], prev[k + 1]);
        }
        prev = cur;
    }
    mesh.draw(r);
}

Pt gdi(int x, int y) {
    return {static_cast<float>(x) + kPixelCenter, static_cast<float>(y) + kPixelCenter};
}

}  // namespace

Canvas::Canvas(SDL_Renderer* renderer, Text& text) : renderer_(renderer), text_(text) {}

Canvas::~Canvas() {
    forget_textures();
}

void Canvas::forget_textures() {
    for (const auto& [key, texture] : images_)
        if (texture != nullptr) SDL_DestroyTexture(texture);
    images_.clear();
    if (picture_ != nullptr) SDL_DestroyTexture(picture_);
    picture_ = nullptr;
    picture_id_ = 0;
    if (field_ != nullptr) SDL_DestroyTexture(field_);
    field_ = nullptr;
}

bool Canvas::begin_field(core::Field field) {
    if (field_ != nullptr && field_size_ != field) {
        SDL_DestroyTexture(field_);
        field_ = nullptr;
    }
    if (field_ == nullptr) {
        // Формат, которого нет у рендера, SDL заменит ближайшим (§10).
        field_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                   field.w, field.h);
        if (field_ == nullptr) return false;
        field_size_ = field;
        // Поле непрозрачно и уменьшается: без смешивания, сглаженно.
        SDL_SetTextureBlendMode(field_, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(field_, SDL_SCALEMODE_LINEAR);
    }
    Mesh::flush(renderer_);
    return SDL_SetRenderTarget(renderer_, field_);
}

void Canvas::end_field(const core::Rect& r) {
    Mesh::flush(renderer_);
    SDL_SetRenderTarget(renderer_, nullptr);
    if (field_ == nullptr) return;
    const SDL_FRect dst{static_cast<float>(r.x1), static_cast<float>(r.y1),
                        static_cast<float>(r.x2 - r.x1), static_cast<float>(r.y2 - r.y1)};
    SDL_RenderTexture(renderer_, field_, nullptr, &dst);
}

SDL_Texture* Canvas::image(std::uint64_t key, const std::function<core::Pixmap()>& make) {
    if (const auto it = images_.find(key); it != images_.end()) return it->second;
    if (images_.size() >= kMaxImages) {
        for (const auto& [k, texture] : images_)
            if (texture != nullptr) SDL_DestroyTexture(texture);
        images_.clear();
    }
    const core::Pixmap p = make();
    SDL_Texture* texture = nullptr;
    if (p.w > 0 && p.h > 0) {
        // Rgba — байты r, g, b, a подряд: формат RGBA32 (§10).
        texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                    p.w, p.h);
        if (texture != nullptr) {
            SDL_UpdateTexture(texture, nullptr, p.pixels.data(), p.w * 4);
            // Узор непрозрачен; угасание вдали — непрозрачностью вершин.
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        }
    }
    images_[key] = texture;
    return texture;
}

void Canvas::textured(std::span<const TexVertex> vertices, std::span<const int> indices,
                      SDL_Texture* texture, core::Rgba tint) {
    if (texture == nullptr || vertices.empty() || indices.empty()) return;
    // Фигуры, накопленные до узора, — под ним.
    Mesh::flush(renderer_);
    std::vector<SDL_Vertex>& v = scratch().vertices;
    v.clear();
    SDL_FColor color = to_fcolor(tint);
    for (const TexVertex& p : vertices) {
        color.a = p.a;
        v.push_back({{p.x, p.y}, color, {p.u, p.v}});
    }
    // Повтор узора — только на этот вызов: надписи SDL_ttf — тоже геометрия
    // с текстурой, им повтор не нужен (§10).
    SDL_TextureAddressMode u_mode = SDL_TEXTURE_ADDRESS_AUTO;
    SDL_TextureAddressMode v_mode = SDL_TEXTURE_ADDRESS_AUTO;
    SDL_GetRenderTextureAddressMode(renderer_, &u_mode, &v_mode);
    SDL_SetRenderTextureAddressMode(renderer_, SDL_TEXTURE_ADDRESS_WRAP, SDL_TEXTURE_ADDRESS_WRAP);
    SDL_RenderGeometry(renderer_, texture, v.data(), static_cast<int>(v.size()), indices.data(),
                       static_cast<int>(indices.size()));
    SDL_SetRenderTextureAddressMode(renderer_, u_mode, v_mode);
    v.clear();
}

bool Canvas::picture(const core::Rect& r, std::string_view bmp, std::uint64_t id) {
    if (bmp.empty()) return false;
    if (picture_ == nullptr || picture_id_ != id) {
        if (picture_ != nullptr) SDL_DestroyTexture(picture_);
        picture_ = nullptr;
        SDL_Surface* surface = SDL_LoadBMP_IO(SDL_IOFromConstMem(bmp.data(), bmp.size()), true);
        if (surface == nullptr) return false;
        picture_ = SDL_CreateTextureFromSurface(renderer_, surface);
        SDL_DestroySurface(surface);
        if (picture_ == nullptr) return false;
        picture_id_ = id;
    }
    float w = 0;
    float h = 0;
    if (!SDL_GetTextureSize(picture_, &w, &h) || w <= 0 || h <= 0) return false;
    const auto box_w = static_cast<float>(r.x2 - r.x1);
    const auto box_h = static_cast<float>(r.y2 - r.y1);
    const float scale = std::min(box_w / w, box_h / h);
    const SDL_FRect dst{static_cast<float>(r.x1) + (box_w - w * scale) / 2,
                        static_cast<float>(r.y1) + (box_h - h * scale) / 2, w * scale, h * scale};
    // Фигуры, накопленные до картинки, — под ней.
    Mesh::flush(renderer_);
    return SDL_RenderTexture(renderer_, picture_, nullptr, &dst);
}

void Canvas::clear(core::Rgba c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_RenderClear(renderer_);
}

void Canvas::fill_rect(int x1, int y1, int x2, int y2, core::Rgba color) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    if (color.a == 0) return;
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    const SDL_FRect rect{static_cast<float>(x1), static_cast<float>(y1),
                         static_cast<float>(x2 - x1), static_cast<float>(y2 - y1)};
    SDL_RenderFillRect(renderer_, &rect);
}

void Canvas::fill_round_rect(int x1, int y1, int x2, int y2, int w, int h, core::Rgba color) {
    fill_convex(renderer_, round_rect_points(x1, y1, x2, y2, w, h), color);
}

void Canvas::stroke_round_rect(int x1, int y1, int x2, int y2, int w, int h, Pen pen) {
    stroke_closed(renderer_, round_rect_points(x1, y1, x2, y2, w, h), static_cast<float>(pen.width),
                  pen.color);
}

void Canvas::fill_circle(int x, int y, int r, core::Rgba color) {
    if (r <= 0) return;
    const Pt c = gdi(x, y);
    fill_convex(renderer_, ellipse_points(c.x, c.y, static_cast<float>(r), static_cast<float>(r)),
                color);
}

void Canvas::fill_polygon(std::span<const IntPoint> points, core::Rgba color) {
    std::vector<Pt>& pts = scratch().points;
    pts.clear();
    for (const IntPoint& p : points)
        pts.push_back(gdi(p.x, p.y));
    fill_convex(renderer_, pts, color);
}

void Canvas::fill_polygon_sharp(std::span<const IntPoint> points, core::Rgba color) {
    if (points.size() < 3 || color.a == 0) return;
    Mesh mesh;
    const SDL_FColor solid = to_fcolor(color);
    std::vector<int>& v = scratch().inner;
    v.clear();
    for (const IntPoint& p : points)
        v.push_back(mesh.vertex(gdi(p.x, p.y), solid));
    for (std::size_t i = 1; i + 1 < v.size(); ++i)
        mesh.triangle(v.front(), v.at(i), v.at(i + 1));
    mesh.draw(renderer_);
}

void Canvas::stroke_circle(int x, int y, int r, Pen pen) {
    if (r <= 0) return;
    const Pt c = gdi(x, y);
    stroke_closed(renderer_, ellipse_points(c.x, c.y, static_cast<float>(r), static_cast<float>(r)),
                  static_cast<float>(pen.width), pen.color);
}

void Canvas::arc(int x, int y, double r, double from, double sweep, Pen pen) {
    stroke_arc(renderer_, gdi(x, y), static_cast<float>(r), from, sweep,
               static_cast<float>(pen.width), pen.color);
}

void Canvas::line(int x1, int y1, int x2, int y2, Pen pen) {
    if (pen.color.a == 0) return;
    Mesh mesh;
    stroke_segment(mesh, gdi(x1, y1), gdi(x2, y2), static_cast<float>(pen.width), pen.color);
    mesh.draw(renderer_);
}

void Canvas::polyline(std::span<const IntPoint> points, Pen pen) {
    if (points.size() < 2 || pen.color.a == 0) return;
    Mesh mesh;
    for (std::size_t i = 0; i + 1 < points.size(); ++i)
        stroke_segment(mesh, gdi(points[i].x, points[i].y), gdi(points[i + 1].x, points[i + 1].y),
                       static_cast<float>(pen.width), pen.color);
    mesh.draw(renderer_);
}

void Canvas::begin_batch() {
    Mesh::flush(renderer_);
    scratch().batching = true;
}

void Canvas::end_batch() {
    scratch().batching = false;
    Mesh::flush(renderer_);
}

void Canvas::note_language(std::string_view s) {
    // Только при проверке надписей и английском: в обычной игре строки кадра
    // не перебираются.
    if (!check_text_ || core::lang() != core::Lang::En) return;
    // Кириллица UTF-8 — U+0400…U+04FF: первый байт 0xD0…0xD3.
    const bool cyrillic = std::any_of(s.begin(), s.end(), [](char ch) {
        const auto b = static_cast<unsigned char>(ch);
        return b >= 0xD0U && b <= 0xD3U;
    });
    if (cyrillic && untranslated_.emplace(s).second)
        SDL_Log("надпись без перевода: %.*s", static_cast<int>(s.size()), s.data());
}

void Canvas::text(int x, int y, std::string_view s, Font font, core::Rgba color) {
    note_language(s);
    text_.out(static_cast<float>(x), static_cast<float>(y), s, font, color);
}

void Canvas::text_centered(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                           core::Rgba color) {
    text_box(x1, y1, x2, y2, s, font, color, true);
}

void Canvas::text_left(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                       core::Rgba color) {
    text_box(x1, y1, x2, y2, s, font, color, false);
}

void Canvas::text_box(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                      core::Rgba color, bool centered) {
    const SDL_Rect box{x1, y1, x2 - x1, y2 - y1};
    if (box.w <= 0 || box.h <= 0) return;
    note_language(s);
    // Перенос — по ширине прямоугольника, как DrawString GDI+.
    const std::vector<std::string> lines = text_.wrap(s, font, box.w);
    const int line_h = text_.height(font);
    const int block = line_h * static_cast<int>(lines.size());
    const float top = centered
                          ? static_cast<float>(box.y) + static_cast<float>(box.h - block) / 2.0F
                          : static_cast<float>(box.y);
    // Обрезка — только если текст выходит за прямоугольник: смена области
    // обрезки рвёт пакет отрисовки SDL.
    int widest = 0;
    for (const std::string& line : lines)
        widest = std::max(widest, text_.measure(line, font));
    const bool clip = block > box.h || widest > box.w;
    if (clip && check_text_ && clipped_.emplace(s).second)
        SDL_Log("надпись не помещается в %d×%d (строк %zu): %.*s", box.w, box.h, lines.size(),
                static_cast<int>(s.size()), s.data());
    if (clip) SDL_SetRenderClipRect(renderer_, &box);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const int w = text_.measure(lines[i], font);
        text_.out(
            static_cast<float>(box.x) + (centered ? static_cast<float>(box.w - w) / 2.0F : 0.0F),
            top + static_cast<float>(line_h) * static_cast<float>(i), lines[i], font, color);
    }
    if (clip) SDL_SetRenderClipRect(renderer_, nullptr);
}

void Canvas::pair_centered(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                           core::Rgba label, core::Rgba value, std::string_view widest) {
    const std::size_t sep = s.find(": ");
    const std::string_view head = sep == std::string_view::npos ? "" : s.substr(0, sep + 2);
    const std::string_view tail = sep == std::string_view::npos ? s : s.substr(sep + 2);
    const int head_w = text_.measure(head, font);
    int tail_w = text_.measure(tail, font);
    if (const std::size_t at = widest.find(": "); at != std::string_view::npos)
        tail_w = std::max(tail_w, text_.measure(widest.substr(at + 2), font));
    const int total = head_w + tail_w;
    const int line_h = text_.height(font);
    if (total > x2 - x1 || line_h > y2 - y1) {
        text_centered(x1, y1, x2, y2, s, font, value);
        return;
    }
    const float left = static_cast<float>(x1) + static_cast<float>(x2 - x1 - total) / 2.0F;
    const float top = static_cast<float>(y1) + static_cast<float>(y2 - y1 - line_h) / 2.0F;
    note_language(s);
    text_.out(left, top, head, font, label);
    text_.out(left + static_cast<float>(head_w), top, tail, font, value);
}

int Canvas::text_width(std::string_view s, Font font) {
    return text_.width(s, font);
}

}  // namespace aim::app

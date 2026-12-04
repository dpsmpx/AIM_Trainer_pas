#pragma once

// Холст программы: фигуры и надписи со сглаживанием. Цвет, перо и шрифт —
// в каждом вызове: картинка не зависит от того, что рисовали до неё
// (AUD-46; прежний холст держал кисть, перо и шрифт между вызовами, как
// GraphABC образца). Надпись — без подложки.
//
// Координаты — целые; сглаживание — как у GDI+ со SmoothingMode.AntiAlias:
// центр пикселя — в целой точке, край фигуры размыт на пиксель. fill_rect —
// без сглаживания, как FillRectangle.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include "app/text.h"
#include "core/layout.h"
#include "core/palette.h"
#include "core/texture_art.h"

namespace aim::app {

// Размеры шрифта, пунктов (D-43): один для всего текста; крупнее — только
// заголовки экранов и панелей, заголовок итога и реакция замера на цвет,
// отсчёт.
inline constexpr int kTextSize = 12;
inline constexpr int kTitleSize = 20;
inline constexpr int kHeadlineSize = 32;
inline constexpr int kCountdownSize = 120;
/// Цвет темы с прозрачностью a (0…255): мигание и угасание по своему закону.
inline core::Rgba with_alpha(core::Rgba c, int a) {
    c.a = static_cast<std::uint8_t>(std::clamp(a, 0, 255));
    return c;
}

/// Цвет темы с прозрачностью, умноженной на share (0…1): мигание, угасание,
/// появление (D-44).
inline core::Rgba faded(core::Rgba c, double share) {
    const double a = static_cast<double>(c.a) * std::clamp(share, 0.0, 1.0);
    c.a = static_cast<std::uint8_t>(std::lround(a));
    return c;
}

struct IntPoint {
    int x = 0;
    int y = 0;
};

/// Вершина треугольника с текстурой: точка окна и координаты текстуры в
/// долях (D-104).
struct TexVertex {
    float x = 0;
    float y = 0;
    float u = 0;
    float v = 0;
    float a = 1;  ///< непрозрачность узора: вдали он угасает
};

/// Перо: цвет и толщина линии, px.
struct Pen {
    core::Rgba color;
    int width = 1;
};

// Шрифты надписей (D-43): один размер для всего текста; крупнее — только
// заголовки экранов и панелей, заголовок итога и реакция замера на цвет,
// отсчёт.
inline constexpr Font kText{.size = kTextSize};
inline constexpr Font kTextBold{.size = kTextSize, .weight = Weight::Bold};
inline constexpr Font kTitle{.size = kTitleSize};
inline constexpr Font kTitleBold{.size = kTitleSize, .weight = Weight::Bold};
inline constexpr Font kHeadline{.size = kHeadlineSize};
inline constexpr Font kCountdown{.size = kCountdownSize};

class Canvas {
public:
    Canvas(SDL_Renderer* renderer, Text& text);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&&) = delete;
    Canvas& operator=(Canvas&&) = delete;

    // ---- Фигуры ----
    /// Всё окно цветом c.
    void clear(core::Rgba c);
    /// Прямоугольник [x1, x2) × [y1, y2) без сглаживания.
    void fill_rect(int x1, int y1, int x2, int y2, core::Rgba color);
    /// Скруглённый прямоугольник: углы — дуги w×h.
    void fill_round_rect(int x1, int y1, int x2, int y2, int w, int h, core::Rgba color);
    void fill_round_rect(const core::Rect& r, int w, int h, core::Rgba color) {
        fill_round_rect(r.x1, r.y1, r.x2, r.y2, w, h, color);
    }
    /// Контур скруглённого прямоугольника.
    void stroke_round_rect(int x1, int y1, int x2, int y2, int w, int h, Pen pen);
    void stroke_round_rect(const core::Rect& r, int w, int h, Pen pen) {
        stroke_round_rect(r.x1, r.y1, r.x2, r.y2, w, h, pen);
    }
    void fill_circle(int x, int y, int r, core::Rgba color);
    void stroke_circle(int x, int y, int r, Pen pen);
    /// Выпуклый многоугольник; вершины — по часовой стрелке на экране.
    void fill_polygon(std::span<const IntPoint> points, core::Rgba color);
    /// Выпуклый многоугольник без сглаживания края, обход любой: грани
    /// 3D-сцены (D-58) — у сглаживания край по биссектрисе углов, на
    /// гранях, обрезанных ближней плоскостью, он уходит далеко.
    void fill_polygon_sharp(std::span<const IntPoint> points, core::Rgba color);
    /// Отрезок; торцы плоские.
    void line(int x1, int y1, int x2, int y2, Pen pen);
    /// Ломаная.
    void polyline(std::span<const IntPoint> points, Pen pen);
    /// Дуга окружности радиуса r: от угла from на sweep радиан (углы окна:
    /// 0 — вправо, π/2 — вниз).
    void arc(int x, int y, double r, double from, double sweep, Pen pen);
    /// Фигуры между begin_batch и end_batch рисуются одним вызовом
    /// отрисовки, в том же порядке, — кадр тот же (частицы меню, D-69).
    /// Текст в пакет не входит: между ними — только фигуры.
    void begin_batch();
    void end_batch();

    // ---- Текст: без подложки ----
    /// Строка с левым верхним углом в (x, y).
    void text(int x, int y, std::string_view s, Font font, core::Rgba color);
    /// По центру прямоугольника, с переносом по словам и обрезкой по нему.
    void text_centered(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                       core::Rgba color);
    void text_centered(const core::Rect& r, std::string_view s, Font font, core::Rgba color) {
        text_centered(r.x1, r.y1, r.x2, r.y2, s, font, color);
    }
    /// То же, но строки — от левого края прямоугольника, блок — сверху.
    void text_left(int x1, int y1, int x2, int y2, std::string_view s, Font font, core::Rgba color);
    /// «Подпись: значение» одной строкой по центру прямоугольника (D-43):
    /// подпись — цветом label, значение — value; без «: » — вся строка
    /// цветом value. Не помещается в ширину — переносом, как text_centered.
    /// widest — та же строка с самым длинным значением: значение — в поле
    /// его ширины, и подпись не сдвигается при смене числа.
    void pair_centered(int x1, int y1, int x2, int y2, std::string_view s, Font font,
                       core::Rgba label, core::Rgba value, std::string_view widest = {});
    void pair_centered(const core::Rect& r, std::string_view s, Font font, core::Rgba label,
                       core::Rgba value) {
        pair_centered(r.x1, r.y1, r.x2, r.y2, s, font, label, value);
    }
    /// Ширина строки, px, и ещё 1 — как TextWidth.
    int text_width(std::string_view s, Font font);
    /// Высота строки шрифта, px: рамки — по ней (D-43).
    int line_height(Font font) { return text_.height(font); }
    /// Сколько строк займёт s при переносе по ширине width.
    int text_lines(std::string_view s, Font font, int width) {
        return static_cast<int>(text_.wrap(s, font, width).size());
    }
    /// Строки s при переносе по ширине width — рисовать по одной.
    std::vector<std::string> wrap(std::string_view s, Font font, int width) {
        return text_.wrap(s, font, width);
    }
    /// Шрифт всех надписей (настройка «Шрифт», D-43).
    void set_family(Family family) { text_.set_family(family); }
    [[nodiscard]] Family family() const { return text_.family(); }

    /// Проверка текста (--text-check, D-43): надпись, которая не поместилась
    /// в свой прямоугольник, — в журнал, по разу на строку.
    void check_text(bool on) { check_text_ = on; }
    /// Сколько разных надписей не поместилось.
    [[nodiscard]] std::size_t clipped_texts() const { return clipped_.size(); }
    /// С проверкой текста на английском (D-54): сколько разных надписей
    /// осталось с кириллицей — без перевода.
    [[nodiscard]] std::size_t untranslated_texts() const { return untranslated_.size(); }

    [[nodiscard]] SDL_Renderer* renderer() const { return renderer_; }

    // ---- Картинка (кадр записи игры, D-99) ----
    /// BMP bmp в прямоугольник r с сохранением сторон, по центру. Текстура —
    /// одна: новая — когда меняется id. Не читается — false.
    bool picture(const core::Rect& r, std::string_view bmp, std::uint64_t id);

    // ---- Узоры 3D-сцен (D-104) ----
    /// Текстура из картинки make() под ключом key: делается один раз, пока
    /// не forget_textures; не создалась — nullptr. Ключей больше
    /// kMaxImages — прежние забываются (тема в редакторе меняется на ходу).
    SDL_Texture* image(std::uint64_t key, const std::function<core::Pixmap()>& make);
    /// Треугольники indices (тройки номеров вершин) с текстурой texture,
    /// повтором узора; цвет вершин — tint (свет грани), умножает узор, их
    /// непрозрачность — a вершины (поверх подложки).
    void textured(std::span<const TexVertex> vertices, std::span<const int> indices,
                  SDL_Texture* texture, core::Rgba tint);
    static constexpr std::size_t kMaxImages = 64;

    // ---- Поле в текстуре (живой предпросмотр мастера, D-101) ----
    /// Дальше — в текстуру поля field: её точки — логические пиксели поля,
    /// у неё своя раскладка (§10). Текстуры нет — false, рисовать некуда.
    bool begin_field(core::Field field);
    /// Обратно в окно; текстура поля — уменьшенно в r.
    void end_field(const core::Rect& r);

    /// Устройство рендера сброшено (§10): текстуры картинки, поля и узоров
    /// — заново при следующем показе.
    void forget_textures();

private:
    /// Надпись с кириллицей на английском — в журнал и счёт (проверка
    /// текста).
    void note_language(std::string_view s);
    /// Текст в прямоугольнике с переносом: по центру или от левого края.
    void text_box(int x1, int y1, int x2, int y2, std::string_view s, Font font, core::Rgba color,
                  bool centered);

    SDL_Renderer* renderer_;
    Text& text_;
    SDL_Texture* picture_ = nullptr;
    std::uint64_t picture_id_ = 0;
    SDL_Texture* field_ = nullptr;                  // поле предпросмотра
    std::map<std::uint64_t, SDL_Texture*> images_;  // узоры 3D-сцен (D-104)
    core::Field field_size_;
    bool check_text_ = false;
    std::set<std::string, std::less<>> clipped_;
    std::set<std::string, std::less<>> untranslated_;
};

}  // namespace aim::app

#include "app/view.h"

namespace aim::app {

void fit_view(SDL_Renderer* renderer, Text& text, core::Field logical) {
    int w = 0;
    int h = 0;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
    // Та же раскладка — рендер сам следит за размером окна (§10).
    if (!SDL_GetRenderLogicalPresentation(renderer, &w, &h, &mode) || w != logical.w ||
        h != logical.h || mode != SDL_LOGICAL_PRESENTATION_LETTERBOX) {
        SDL_SetRenderLogicalPresentation(renderer, logical.w, logical.h,
                                         SDL_LOGICAL_PRESENTATION_LETTERBOX);
    }
    const SDL_FPoint scale = view_scale(renderer);
    text.set_scale(scale.x, scale.y);
}

SDL_FPoint view_scale(SDL_Renderer* renderer) {
    int w = 0;
    int h = 0;
    SDL_FRect rect{};
    if (!SDL_GetRenderLogicalPresentation(renderer, &w, &h, nullptr) || w <= 0 || h <= 0 ||
        !SDL_GetRenderLogicalPresentationRect(renderer, &rect) || !(rect.w > 0.0F) ||
        !(rect.h > 0.0F)) {
        return {1.0F, 1.0F};
    }
    return {rect.w / static_cast<float>(w), rect.h / static_cast<float>(h)};
}

core::Field window_field(SDL_Window* window, SDL_Renderer* renderer) {
    int w = 0;
    int h = 0;
    SDL_GetRenderOutputSize(renderer, &w, &h);
    return core::field_of(w, h, static_cast<double>(SDL_GetWindowDisplayScale(window)));
}

}  // namespace aim::app

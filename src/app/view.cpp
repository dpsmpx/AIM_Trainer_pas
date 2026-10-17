#include "app/view.h"

#include "core/screen.h"

namespace aim::app {

void fit_view(SDL_Renderer* renderer, Text& text) {
    SDL_SetRenderLogicalPresentation(renderer, core::kWindowWidth, core::kWindowHeight,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    const SDL_FPoint scale = view_scale(renderer);
    text.set_scale(scale.x, scale.y);
}

SDL_FPoint view_scale(SDL_Renderer* renderer) {
    SDL_FRect rect{};
    if (!SDL_GetRenderLogicalPresentationRect(renderer, &rect) || !(rect.w > 0.0F) ||
        !(rect.h > 0.0F)) {
        return {1.0F, 1.0F};
    }
    return {rect.w / core::kWindowWidth, rect.h / core::kWindowHeight};
}

}  // namespace aim::app

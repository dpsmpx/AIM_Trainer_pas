#include "platform/clipboard.h"

#include <SDL3/SDL.h>

namespace aim::platform {

std::string clipboard_text() {
    // SDL отдаёт копию, пустую — если текста нет; освобождает вызвавший.
    char* clip = SDL_GetClipboardText();
    std::string out = clip != nullptr ? clip : "";
    SDL_free(clip);
    return out;
}

bool set_clipboard_text(std::string_view text, std::string& error) {
    if (SDL_SetClipboardText(std::string(text).c_str())) return true;
    error = SDL_GetError();
    return false;
}

}  // namespace aim::platform

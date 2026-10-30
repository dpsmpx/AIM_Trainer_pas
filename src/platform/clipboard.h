#pragma once

// Буфер обмена системы (D-98, D-111): текст — через SDL, как сверено по
// исходнику (docs/ARCHITECTURE.md, §10). Нужна видео-подсистема SDL.
// Переводы строк — как есть: на Windows SDL сам пишет «\r\n», при чтении
// их чистит тот, кто вставляет (core::TextEdit::paste).

#include <string>
#include <string_view>

namespace aim::platform {

/// Текст буфера; нет текста или видео не запущено — пусто.
std::string clipboard_text();
/// Текст — в буфер; пустой — буфер очищается. false — error.
bool set_clipboard_text(std::string_view text, std::string& error);

}  // namespace aim::platform

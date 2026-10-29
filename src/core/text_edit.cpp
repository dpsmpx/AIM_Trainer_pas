#include "core/text_edit.h"

#include <algorithm>

namespace aim::core {

namespace {

bool continuation(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

// Начало знака после at и до at.
std::size_t next_char(std::string_view s, std::size_t at) {
    if (at >= s.size()) return s.size();
    ++at;
    while (at < s.size() && continuation(s[at]))
        ++at;
    return at;
}

std::size_t prev_char(std::string_view s, std::size_t at) {
    if (at == 0) return 0;
    --at;
    while (at > 0 && continuation(s[at]))
        --at;
    return at;
}

// Ряды знаков для слов: слово (буквы, цифры, «_», не ASCII), пробелы
// (и перевод строки), прочее.
enum class CharClass : std::uint8_t { Word, Space, Other };

CharClass class_of(char c) {
    const auto u = static_cast<unsigned char>(c);
    if (c == ' ' || c == '\t' || c == '\n') return CharClass::Space;
    if (u >= 0x80U || c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z'))
        return CharClass::Word;
    return CharClass::Other;
}

// Начало слова слева от at: пробелы, затем ряд одного рода.
std::size_t word_left(std::string_view s, std::size_t at) {
    while (at > 0 && class_of(s[at - 1]) == CharClass::Space)
        --at;
    if (at == 0) return 0;
    const CharClass kind = class_of(s[prev_char(s, at)]);
    while (at > 0 && class_of(s[prev_char(s, at)]) == kind)
        at = prev_char(s, at);
    return at;
}

// Конец слова справа от at: пробелы, затем ряд одного рода.
std::size_t word_right(std::string_view s, std::size_t at) {
    while (at < s.size() && class_of(s[at]) == CharClass::Space)
        ++at;
    if (at >= s.size()) return s.size();
    const CharClass kind = class_of(s[at]);
    while (at < s.size() && class_of(s[at]) == kind)
        at = next_char(s, at);
    return at;
}

// Текст для правки: «\r\n» и «\r» — «\n», табуляция — пробелы ступени,
// прочие управляющие знаки — мимо; keep_newlines — нет: и «\n» мимо.
std::string cleaned(std::string_view text, bool keep_newlines) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') continue;
            if (keep_newlines) out += '\n';
        } else if (c == '\n') {
            if (keep_newlines) out += '\n';
        } else if (c == '\t') {
            out.append(static_cast<std::size_t>(kIndentWidth), ' ');
        } else if (static_cast<unsigned char>(c) >= 0x20U && c != '\x7F') {
            out += c;
        }
    }
    return out;
}

char closer_of(char c) {
    return c == '{' ? '}' : c == '[' ? ']' : '"';
}

// Пару ставить, когда за курсором — конец строки, пробел или знак,
// перед которым скобка не мешает.
bool pair_before(char next) {
    return next == 0 || next == '\n' || next == ' ' || next == '}' || next == ']' || next == ',' ||
           next == ':';
}

}  // namespace

TextEdit::TextEdit(std::string_view text) {
    reset(text);
}

void TextEdit::reset(std::string_view text) {
    text_ = cleaned(text, true);
    reindex();
    caret_ = 0;
    anchor_ = 0;
    goal_ = -1;
    history_.clear();
    done_ = 0;
    merge_ = false;
    ++revision_;
}

std::pair<std::size_t, std::size_t> TextEdit::selection() const {
    return {std::min(caret_, anchor_), std::max(caret_, anchor_)};
}

std::string TextEdit::selected() const {
    const auto [from, to] = selection();
    return text_.substr(from, to - from);
}

void TextEdit::reindex() {
    starts_.assign(1, 0);
    for (std::size_t i = 0; i < text_.size(); ++i)
        if (text_[i] == '\n') starts_.push_back(i + 1);
}

int TextEdit::line_of(std::size_t at) const {
    const auto it = std::upper_bound(starts_.begin(), starts_.end(), at);
    return static_cast<int>(it - starts_.begin()) - 1;
}

std::size_t TextEdit::line_start(int line) const {
    return starts_[static_cast<std::size_t>(line)];
}

std::size_t TextEdit::line_end(int line) const {
    return line + 1 < line_count() ? starts_[static_cast<std::size_t>(line) + 1] - 1 : text_.size();
}

std::string_view TextEdit::line(int line) const {
    if (line < 0 || line >= line_count()) return {};
    return std::string_view(text_).substr(line_start(line), line_end(line) - line_start(line));
}

LineColumn TextEdit::position(std::size_t at) const {
    at = std::min(at, text_.size());
    const int line = line_of(at);
    int column = 0;
    for (std::size_t i = line_start(line); i < at; i = next_char(text_, i))
        ++column;
    return {.line = line, .column = column};
}

std::size_t TextEdit::offset(LineColumn p) const {
    const int line = std::clamp(p.line, 0, line_count() - 1);
    std::size_t at = line_start(line);
    const std::size_t end = line_end(line);
    for (int c = 0; c < p.column && at < end; ++c)
        at = next_char(text_, at);
    return at;
}

char TextEdit::before(std::size_t at) const {
    return at > 0 ? text_[at - 1] : '\0';
}

char TextEdit::after(std::size_t at) const {
    return at < text_.size() ? text_[at] : '\0';
}

bool TextEdit::inside_string(std::size_t at) const {
    // Строка JSON не переходит через перевод строки: хватает своей.
    bool in = false;
    for (std::size_t i = line_start(line_of(at)); i < at; ++i) {
        if (in && text_[i] == '\\') {
            ++i;
        } else if (text_[i] == '"') {
            in = !in;
        }
    }
    return in;
}

void TextEdit::set_caret(std::size_t at, bool extend) {
    caret_ = at;
    if (!extend) anchor_ = at;
    merge_ = false;
}

// ---- Движение ----

void TextEdit::move(Motion motion, bool extend, int page) {
    const bool vertical = motion == Motion::Up || motion == Motion::Down ||
                          motion == Motion::PageUp || motion == Motion::PageDown;
    if (!vertical) goal_ = -1;
    const auto [from, to] = selection();
    std::size_t at = caret_;
    switch (motion) {
        case Motion::Left: at = has_selection() && !extend ? from : prev_char(text_, caret_); break;
        case Motion::Right: at = has_selection() && !extend ? to : next_char(text_, caret_); break;
        case Motion::WordLeft: at = word_left(text_, caret_); break;
        case Motion::WordRight: at = word_right(text_, caret_); break;
        case Motion::Home: {
            const int line = line_of(caret_);
            std::size_t first = line_start(line);
            while (first < line_end(line) && text_[first] == ' ')
                ++first;
            at = caret_ == first ? line_start(line) : first;
            break;
        }
        case Motion::End: at = line_end(line_of(caret_)); break;
        case Motion::DocStart: at = 0; break;
        case Motion::DocEnd: at = text_.size(); break;
        case Motion::Up:
        case Motion::Down:
        case Motion::PageUp:
        case Motion::PageDown: {
            const LineColumn p = position(caret_);
            if (goal_ < 0) goal_ = p.column;
            const int step = motion == Motion::Up       ? -1
                             : motion == Motion::Down   ? 1
                             : motion == Motion::PageUp ? -std::max(page, 1)
                                                        : std::max(page, 1);
            const int line = p.line + step;
            if (line < 0) {
                at = 0;
            } else if (line >= line_count()) {
                at = text_.size();
            } else {
                at = offset({.line = line, .column = goal_});
            }
            break;
        }
    }
    set_caret(at, extend);
}

void TextEdit::place(std::size_t at, bool extend) {
    at = std::min(at, text_.size());
    while (at > 0 && at < text_.size() && continuation(text_[at]))
        --at;
    goal_ = -1;
    set_caret(at, extend);
}

void TextEdit::select_word(std::size_t at) {
    place(at, false);
    at = caret_;
    // На конце строки — слово слева.
    if (at == text_.size() || text_[at] == '\n') {
        if (at == 0 || text_[at - 1] == '\n') return;
        at = prev_char(text_, at);
    }
    const CharClass kind = class_of(text_[at]);
    const auto same = [&](std::size_t i) { return text_[i] != '\n' && class_of(text_[i]) == kind; };
    std::size_t begin = at;
    while (begin > 0 && same(prev_char(text_, begin)))
        begin = prev_char(text_, begin);
    std::size_t end = at;
    // Прочие знаки — по одному: «"», «:», «{» — каждый сам по себе.
    if (kind == CharClass::Other) {
        begin = at;
        end = next_char(text_, at);
    } else {
        while (end < text_.size() && same(end))
            end = next_char(text_, end);
    }
    select(begin, end);
}

void TextEdit::select_line(std::size_t at) {
    const int line = line_of(std::min(at, text_.size()));
    const std::size_t end = line + 1 < line_count() ? line_start(line + 1) : text_.size();
    select(line_start(line), end);
}

void TextEdit::select_all() {
    select(0, text_.size());
}

void TextEdit::select(std::size_t from, std::size_t to) {
    place(from, false);
    place(to, true);
}

// ---- Правка ----

void TextEdit::apply(std::size_t at, std::size_t remove, std::string_view insert) {
    text_.replace(at, remove, insert);
    reindex();
    ++revision_;
}

void TextEdit::change(std::size_t from, std::size_t to, std::string_view inserted,
                      std::size_t caret, bool typing) {
    Edit e{.at = from,
           .removed = text_.substr(from, to - from),
           .inserted = std::string(inserted),
           .caret_before = caret_,
           .anchor_before = anchor_,
           .caret_after = caret,
           .typing = typing};
    history_.resize(done_);
    if (typing && merge_ && !history_.empty() && history_.back().typing && e.removed.empty() &&
        history_.back().at + history_.back().inserted.size() == from) {
        history_.back().inserted += e.inserted;
        history_.back().caret_after = caret;
    } else {
        history_.push_back(std::move(e));
        if (history_.size() > static_cast<std::size_t>(kMaxUndo)) history_.erase(history_.begin());
    }
    done_ = history_.size();
    apply(from, to - from, inserted);
    caret_ = caret;
    anchor_ = caret;
    goal_ = -1;
    merge_ = typing;
}

void TextEdit::erase_selection() {
    const auto [from, to] = selection();
    if (from != to) change(from, to, {}, from);
}

void TextEdit::type(std::string_view text) {
    const std::string clean = cleaned(text, false);
    if (clean.empty()) return;
    const auto [from, to] = selection();
    if (clean.size() == 1) {
        const char c = clean.front();
        const char next = after(caret_);
        // Шаг через закрывающую, если она уже стоит.
        if (!has_selection() && next == c &&
            (c == '}' || c == ']' || (c == '"' && inside_string(caret_)))) {
            place(next_char(text_, caret_), false);
            return;
        }
        const bool opener = c == '{' || c == '[' || (c == '"' && !inside_string(from));
        if (opener && has_selection()) {
            const std::string wrapped = c + selected() + closer_of(c);
            change(from, to, wrapped, from + wrapped.size() - 1);
            return;
        }
        if (opener && pair_before(next)) {
            change(from, to, std::string{c, closer_of(c)}, from + 1);
            return;
        }
        // Закрывающая скобка в отступе — на ступень левее.
        if ((c == '}' || c == ']') && !has_selection()) {
            const std::size_t start = line_start(line_of(caret_));
            const std::string_view head = std::string_view(text_).substr(start, caret_ - start);
            if (head.size() >= static_cast<std::size_t>(kIndentWidth) &&
                head.find_first_not_of(' ') == std::string_view::npos) {
                const std::size_t cut = caret_ - static_cast<std::size_t>(kIndentWidth);
                change(cut, caret_, clean, cut + 1);
                return;
            }
        }
    }
    change(from, to, clean, from + clean.size(), true);
}

void TextEdit::enter() {
    auto [from, to] = selection();
    const int line = line_of(from);
    const std::size_t start = line_start(line);
    const std::size_t end = line_end(line_of(to));
    std::size_t indent = 0;
    while (start + indent < line_end(line) && text_[start + indent] == ' ')
        ++indent;
    // Пробелы по краям разрыва — прочь.
    while (from > start && text_[from - 1] == ' ')
        --from;
    while (to < end && text_[to] == ' ')
        ++to;
    const char prev = from > start ? text_[from - 1] : '\0';
    const char next = to < end ? text_[to] : '\0';
    const bool open = prev == '{' || prev == '[';
    const bool close = next == '}' || next == ']';
    const auto spaces = [](std::size_t n) { return std::string(n, ' '); };
    const auto step = static_cast<std::size_t>(kIndentWidth);
    std::string inserted;
    std::size_t caret = 0;
    if (open) {
        inserted = "\n" + spaces(indent + step);
        caret = from + inserted.size();
        if (close && next == closer_of(prev)) inserted += "\n" + spaces(indent);
    } else {
        inserted = "\n" + spaces(close ? (indent > step ? indent - step : 0) : indent);
        caret = from + inserted.size();
    }
    change(from, to, inserted, caret);
}

void TextEdit::tab(bool shift) {
    const auto step = static_cast<std::size_t>(kIndentWidth);
    if (!has_selection() && !shift) {
        const int column = position(caret_).column;
        const std::size_t n = step - static_cast<std::size_t>(column) % step;
        change(caret_, caret_, std::string(n, ' '), caret_ + n);
        return;
    }
    const auto [from, to] = selection();
    const int first = line_of(from);
    int last = line_of(to);
    if (last > first && to == line_start(last)) --last;
    std::string block;
    for (int l = first; l <= last; ++l) {
        std::string_view text = line(l);
        if (shift) {
            std::size_t n = 0;
            while (n < step && n < text.size() && text[n] == ' ')
                ++n;
            text.remove_prefix(n);
        } else if (!text.empty()) {
            block += std::string(step, ' ');
        }
        block += text;
        if (l < last) block += '\n';
    }
    const std::size_t begin = line_start(first);
    const std::size_t old_end = line_end(last);
    if (block == std::string_view(text_).substr(begin, old_end - begin)) return;
    if (!has_selection()) {
        // Shift+Tab без выделения: курсор — на том же знаке строки.
        const std::size_t removed = (old_end - begin) - block.size();
        const std::size_t column = caret_ - begin;
        change(begin, old_end, block, begin + (column > removed ? column - removed : 0));
        return;
    }
    change(begin, old_end, block, begin + block.size());
    anchor_ = begin;
}

void TextEdit::backspace(bool word) {
    if (has_selection()) {
        erase_selection();
        return;
    }
    if (caret_ == 0) return;
    const char prev = before(caret_);
    const char next = after(caret_);
    if (!word && (prev == '{' || prev == '[' || prev == '"') && next == closer_of(prev)) {
        change(caret_ - 1, caret_ + 1, {}, caret_ - 1);
        return;
    }
    const std::size_t start = line_start(line_of(caret_));
    const std::size_t column = caret_ - start;
    if (!word && column > 0 &&
        std::string_view(text_).substr(start, column).find_first_not_of(' ') ==
            std::string_view::npos) {
        const auto step = static_cast<std::size_t>(kIndentWidth);
        const std::size_t n = column % step == 0 ? step : column % step;
        change(caret_ - n, caret_, {}, caret_ - n);
        return;
    }
    const std::size_t from = word ? word_left(text_, caret_) : prev_char(text_, caret_);
    change(from, caret_, {}, from);
}

void TextEdit::erase(bool word) {
    if (has_selection()) {
        erase_selection();
        return;
    }
    if (caret_ >= text_.size()) return;
    const std::size_t to = word ? word_right(text_, caret_) : next_char(text_, caret_);
    change(caret_, to, {}, caret_);
}

std::string TextEdit::cut() {
    if (!has_selection()) return {};
    std::string out = selected();
    erase_selection();
    return out;
}

void TextEdit::paste(std::string_view text) {
    const std::string clean = cleaned(text, true);
    const auto [from, to] = selection();
    if (clean.empty() && from == to) return;
    change(from, to, clean, from + clean.size());
}

void TextEdit::replace_all(std::string_view text, std::size_t caret) {
    const std::string clean = cleaned(text, true);
    // Правка — только то, что сменилось: отмена хранит меньше.
    std::size_t head = 0;
    while (head < text_.size() && head < clean.size() && text_[head] == clean[head])
        ++head;
    std::size_t tail = 0;
    while (tail < text_.size() - head && tail < clean.size() - head &&
           text_[text_.size() - 1 - tail] == clean[clean.size() - 1 - tail])
        ++tail;
    // Граница правки — на начале знака UTF-8.
    while (head > 0 && head < text_.size() && continuation(text_[head]))
        --head;
    while (tail > 0 && continuation(text_[text_.size() - tail]))
        --tail;
    caret = std::min(caret, clean.size());
    if (clean != text_)
        change(head, text_.size() - tail,
               std::string_view(clean).substr(head, clean.size() - head - tail), caret);
    place(caret, false);
}

// ---- Отмена ----

bool TextEdit::undo() {
    if (done_ == 0) return false;
    const Edit& e = history_[--done_];
    apply(e.at, e.inserted.size(), e.removed);
    caret_ = e.caret_before;
    anchor_ = e.anchor_before;
    goal_ = -1;
    merge_ = false;
    return true;
}

bool TextEdit::redo() {
    if (done_ >= history_.size()) return false;
    const Edit& e = history_[done_++];
    apply(e.at, e.removed.size(), e.inserted);
    caret_ = e.caret_after;
    anchor_ = e.caret_after;
    goal_ = -1;
    merge_ = false;
    return true;
}

}  // namespace aim::core

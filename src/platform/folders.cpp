#include "platform/folders.h"

#include <array>
#include <utility>

#include "core/lang.h"

namespace aim::platform {

bool open_folder(const std::string& dir, std::string& error) {
    // SDL_OpenURL отдаёт строку ShellExecute на Windows и xdg-open на Linux:
    // обе понимают и путь папки.
    if (SDL_OpenURL(dir.c_str())) return true;
    error = SDL_GetError();
    return false;
}

FolderPicker::FolderPicker() : state_(std::make_shared<State>()) {}

bool FolderPicker::open() const {
    const std::lock_guard lock(state_->mutex);
    return state_->open;
}

bool FolderPicker::begin() {
    const std::lock_guard lock(state_->mutex);
    if (state_->open) return false;
    state_->open = true;
    return true;
}

void FolderPicker::show(SDL_Window* window, const std::string& start) {
    if (!begin()) return;
    // У ответа своя ссылка на состояние: окно программы могут закрыть раньше,
    // чем придёт ответ диалога.
    auto* holder = new std::shared_ptr<State>(state_);
    SDL_ShowOpenFolderDialog(on_answer, holder, window, start.empty() ? nullptr : start.c_str(),
                             false);
}

void FolderPicker::show_file(SDL_Window* window, const std::string& start) {
    if (!begin()) return;
    // Фильтр должен жить до ответа (SDL_dialog.h): он статический. Шаблон —
    // расширения без «*.» через «;» (SDL_dialog_utils.c, validate_list);
    // регистр zenity и портал не различают (§10) — «.DPAIM» тоже виден.
    static constexpr std::array<SDL_DialogFileFilter, 1> kFilters{{{"dpaim", "dpaim"}}};
    auto* holder = new std::shared_ptr<State>(state_);
    SDL_ShowOpenFileDialog(on_answer, holder, window, kFilters.data(),
                           static_cast<int>(kFilters.size()),
                           start.empty() ? nullptr : start.c_str(), false);
}

void FolderPicker::show_video(SDL_Window* window, const std::string& start) {
    if (!begin()) return;
    // Расширения — в обоих регистрах: zenity на Linux сравнивает с учётом
    // регистра. Имена фильтров — на языке интерфейса; массивы статические,
    // как у show_file.
    constexpr const char* kVideo =
        "mp4;MP4;mkv;MKV;mov;MOV;avi;AVI;webm;WEBM;m4v;M4V;wmv;WMV;flv;FLV;ts;TS";
    static constexpr std::array<SDL_DialogFileFilter, 2> kRu{
        {{"Видео", kVideo}, {"Все файлы", "*"}}};
    static constexpr std::array<SDL_DialogFileFilter, 2> kEn{
        {{"Video", kVideo}, {"All files", "*"}}};
    const auto& filters = core::lang() == core::Lang::En ? kEn : kRu;
    auto* holder = new std::shared_ptr<State>(state_);
    SDL_ShowOpenFileDialog(on_answer, holder, window, filters.data(),
                           static_cast<int>(filters.size()),
                           start.empty() ? nullptr : start.c_str(), false);
}

void SDLCALL FolderPicker::on_answer(void* userdata, const char* const* files, int /*filter*/) {
    const std::unique_ptr<std::shared_ptr<State>> holder(
        static_cast<std::shared_ptr<State>*>(userdata));
    State& state = **holder;
    FolderChoice choice;
    if (files == nullptr)
        choice.error = SDL_GetError();
    else if (files[0] != nullptr)
        choice.path = files[0];
    const std::lock_guard lock(state.mutex);
    state.open = false;
    state.answer = std::move(choice);
}

std::optional<FolderChoice> FolderPicker::take() {
    const std::lock_guard lock(state_->mutex);
    return std::exchange(state_->answer, std::nullopt);
}

}  // namespace aim::platform

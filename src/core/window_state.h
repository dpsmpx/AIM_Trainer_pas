#pragma once

// Окно между запусками (D-53): место и размер обычного окна, развёрнуто
// ли, полный экран — пишутся в aim_trainer.ini (core/profile_file.h); при
// запуске окно ставится туда же, если оно видно на одном из мониторов.

#include <optional>
#include <span>

namespace aim::core {

/// Прямоугольник экрана: левый верхний угол и размер, в координатах
/// рабочего стола (бывают и отрицательными — монитор слева от главного).
struct Area {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    friend bool operator==(const Area&, const Area&) = default;
};

struct WindowState {
    Area window;  ///< обычное окно: не развёрнутое и не во весь экран
    bool maximized = false;
    bool fullscreen = false;

    friend bool operator==(const WindowState&, const WindowState&) = default;
};

/// Место окна при запуске по записанному saved: displays — рабочие области
/// мониторов. Окно, верх которого не виден ни на одном мониторе (монитор
/// отключён, разрешение меньше), — пусто: окно как при первом запуске.
/// Окно больше рабочей области своего монитора — по ней, и сдвигается в
/// неё; меньше min_w × min_h — до них.
std::optional<Area> place_window(const Area& saved, std::span<const Area> displays, int min_w,
                                 int min_h);

}  // namespace aim::core

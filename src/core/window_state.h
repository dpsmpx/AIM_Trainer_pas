#pragma once

// Окно между запусками (D-53): место и размер обычного окна, развёрнуто
// ли, полный экран — пишутся в aim_trainer.ini (core/profile_file.h); при
// запуске окно ставится туда же, если оно видно на одном из мониторов,
// иначе — по центру главного.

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

/// Рамка окна вокруг его области (её размер и место — в Area), пикселей:
/// заголовок сверху и края.
struct Borders {
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
};

/// Место окна при запуске по записанному saved: displays — рабочие области
/// мониторов, главный — первый; borders — рамка окна. Окно, верх которого
/// не виден ни на одном мониторе (монитор отключён, разрешение меньше), — по
/// центру главного (D-53). Соседние мониторы под окном — одна область: окно
/// на стыке остаётся, где было. Окно с рамкой больше области — по ней, и
/// сдвигается в неё так, чтобы заголовок был на мониторе; меньше
/// min_w × min_h — до них. Нет мониторов или записано пустое — пусто: окно
/// как при первом запуске.
std::optional<Area> place_window(const Area& saved, std::span<const Area> displays, int min_w,
                                 int min_h, Borders borders = {});

}  // namespace aim::core

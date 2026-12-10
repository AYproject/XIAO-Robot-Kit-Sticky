#pragma once

#include "esp_err.h"

enum class ButtonAction {
    UpClick,
    DownClick,
    DownLongPress,
    OkClick,
    OkLongPress,
};

using HeadTouchCallback = void (*)(int panel_x, int panel_y);
using HeadButtonCallback = void (*)(ButtonAction action);

esp_err_t head_input_init(HeadTouchCallback on_touch, HeadButtonCallback on_button);

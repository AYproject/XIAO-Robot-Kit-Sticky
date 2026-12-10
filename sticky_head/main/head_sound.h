#pragma once

#include "esp_err.h"

enum class SoundEffect {
    Boot,
    Click,
    Happy,
    Love,
    Boop,
    Surprised,
    Dizzy,
    Party,
    Turbo,
    Sleepy,
    Angry,
};

esp_err_t head_sound_init();
void head_sound_play(SoundEffect effect);
void head_sound_set_muted(bool muted);
bool head_sound_is_muted();

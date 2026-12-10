#pragma once

#include <cstdint>

constexpr int VoiceStop = 100;
bool voice_init();
bool voice_start(uint32_t token);
void voice_release();
void voice_cancel();

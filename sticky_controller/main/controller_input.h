#pragma once

#include <cstdint>

void controller_touch(bool down, int x, int y);
void controller_page(int delta);
void controller_ptt(bool down);
void controller_recognizing(uint32_t token);
void controller_recognized(uint32_t token, int action);
void controller_power_off();

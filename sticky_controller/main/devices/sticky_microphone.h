#pragma once

#include <cstddef>
#include <cstdint>
#include "esp_err.h"

// Official Sticky PDM input, 16 kHz signed 16-bit mono PCM.
esp_err_t sticky_microphone_init();
esp_err_t sticky_microphone_start();
esp_err_t sticky_microphone_read(int16_t *samples, size_t count, size_t &actual);
void sticky_microphone_stop();

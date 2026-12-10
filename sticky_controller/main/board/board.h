#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

// Keeps the board powered and puts shared peripherals into a safe idle state.
esp_err_t board_init();

// Shared I2C1 bus used by the onboard sensors.
i2c_master_bus_handle_t board_sensor_i2c_bus();

// Returns true when external USB 5V power is detected on PIN_EXTERNAL_POWER.
bool board_external_power_present();

// Powers off peripherals, waits for side buttons to be released, then cuts
// VDD_3V3 via the hardware latch on battery power (or enters deep sleep while
// keeping BQ25616 charging enabled when USB power is connected).
[[noreturn]] void board_power_off();

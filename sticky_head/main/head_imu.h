#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

enum class MotionCue {
    None,
    Drive,      // Steady forward/back motion or chassis vibration
    TurnLeft,   // Yaw left
    TurnRight,  // Yaw right
    Spin,       // Fast/sustained rotation -> Dizzy!
    Dance,      // Rhythmic left-right oscillation -> Party!
    Bump,       // Sudden shock or pickup -> Surprised!
};

using HeadMotionCallback = void (*)(MotionCue cue);

esp_err_t head_imu_init(i2c_master_bus_handle_t bus, HeadMotionCallback callback);
bool head_imu_is_moving();

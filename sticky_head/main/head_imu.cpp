#include "head_imu.h"

#include <atomic>
#include <cmath>
#include <cstdint>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pin_config.h"

namespace {
constexpr char kTag[] = "head_imu";
constexpr uint8_t kRegWhoAmI = 0x0F;
constexpr uint8_t kExpectedWhoAmI = 0x6A;
constexpr uint8_t kRegCtrl1Xl = 0x10;
constexpr uint8_t kRegCtrl2G  = 0x11;
constexpr uint8_t kRegCtrl3C  = 0x12;
constexpr uint8_t kRegOutXLoG = 0x22;  // 12 bytes: Gx,Gy,Gz,Ax,Ay,Az

constexpr float kAccelScaleG = 0.000061f;     // +/-2g
constexpr float kGyroScaleDps = 0.0175f;      // +/-500 dps
constexpr int kPollMs = 50;                   // 20 Hz

i2c_master_dev_handle_t s_dev = nullptr;
HeadMotionCallback s_cb = nullptr;
std::atomic<bool> s_moving{false};

esp_err_t write_reg(uint8_t reg, uint8_t val)
{
    const uint8_t data[2] = {reg, val};
    return i2c_master_transmit(s_dev, data, sizeof(data), 100);
}

esp_err_t read_regs(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, 100);
}

int16_t le16(const uint8_t *p)
{
    return static_cast<int16_t>((static_cast<uint16_t>(p[1]) << 8) | p[0]);
}

bool read_sample(float &gx, float &gy, float &gz, float &ax, float &ay, float &az)
{
    uint8_t raw[12]{};
    if (read_regs(kRegOutXLoG, raw, sizeof(raw)) != ESP_OK) return false;
    gx = le16(raw + 0) * kGyroScaleDps;
    gy = le16(raw + 2) * kGyroScaleDps;
    gz = le16(raw + 4) * kGyroScaleDps;
    ax = le16(raw + 6) * kAccelScaleG;
    ay = le16(raw + 8) * kAccelScaleG;
    az = le16(raw + 10) * kAccelScaleG;
    return true;
}

void imu_task(void *)
{
    // Auto-calibrate gyro bias and baseline gravity unit vector at boot (~300 ms)
    float bgx = 0, bgy = 0, bgz = 0;
    float gx_sum = 0, gy_sum = 0, gz_sum = 0;
    float ax_sum = 0, ay_sum = 0, az_sum = 0;
    int cal_n = 0;
    for (int i = 0; i < 15; ++i) {
        float gx, gy, gz, ax, ay, az;
        if (read_sample(gx, gy, gz, ax, ay, az)) {
            gx_sum += gx; gy_sum += gy; gz_sum += gz;
            ax_sum += ax; ay_sum += ay; az_sum += az;
            ++cal_n;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    float g_unit_x = 0.0f, g_unit_y = -1.0f, g_unit_z = 0.0f;
    if (cal_n > 0) {
        bgx = gx_sum / cal_n;
        bgy = gy_sum / cal_n;
        bgz = gz_sum / cal_n;
        const float anorm = std::sqrt(ax_sum * ax_sum + ay_sum * ay_sum + az_sum * az_sum);
        if (anorm > 0.1f) {
            g_unit_x = ax_sum / anorm;
            g_unit_y = ay_sum / anorm;
            g_unit_z = az_sum / anorm;
        }
    }
    ESP_LOGI(kTag, "Calibrated bias=(%.1f,%.1f,%.1f) dps, g=(%.2f,%.2f,%.2f)",
             static_cast<double>(bgx), static_cast<double>(bgy), static_cast<double>(bgz),
             static_cast<double>(g_unit_x), static_cast<double>(g_unit_y), static_cast<double>(g_unit_z));

    float prev_ax = g_unit_x, prev_ay = g_unit_y, prev_az = g_unit_z;
    float accum_yaw_deg = 0.0f;
    int prev_yaw_sign = 0;
    int reversals = 0;
    int reversal_decay = 0;
    int drive_streak = 0;
    int left_streak = 0;
    int right_streak = 0;
    TickType_t cooldown_until = 0;

    TickType_t next_tick = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&next_tick, pdMS_TO_TICKS(kPollMs));
        float gx, gy, gz, ax, ay, az;
        if (!read_sample(gx, gy, gz, ax, ay, az)) continue;

        gx -= bgx; gy -= bgy; gz -= bgz;

        // Slowly track gravity direction when stationary so pickup/orientation adapts
        const float anorm = std::sqrt(ax * ax + ay * ay + az * az);
        const float gyro_mag = std::sqrt(gx * gx + gy * gy + gz * gz);
        const float accel_dyn = std::fabs(anorm - 1.0f);
        const float jerk = std::sqrt((ax - prev_ax) * (ax - prev_ax) +
                                     (ay - prev_ay) * (ay - prev_ay) +
                                     (az - prev_az) * (az - prev_az));
        prev_ax = ax; prev_ay = ay; prev_az = az;

        const bool active = accel_dyn > 0.08f || jerk > 0.12f || gyro_mag > 12.0f;
        s_moving.store(active);

        if (!active && anorm > 0.85f && anorm < 1.15f) {
            // Very slow low-pass gravity & gyro bias tracking during stillness
            g_unit_x = g_unit_x * 0.98f + (ax / anorm) * 0.02f;
            g_unit_y = g_unit_y * 0.98f + (ay / anorm) * 0.02f;
            g_unit_z = g_unit_z * 0.98f + (az / anorm) * 0.02f;
            const float gn = std::sqrt(g_unit_x * g_unit_x + g_unit_y * g_unit_y + g_unit_z * g_unit_z);
            if (gn > 0.1f) { g_unit_x /= gn; g_unit_y /= gn; g_unit_z /= gn; }
        }

        // Project 3-axis gyro onto gravity vector -> horizontal yaw rate (dps)
        const float yaw_dps = gx * g_unit_x + gy * g_unit_y + gz * g_unit_z;

        // Track spin integration & dance oscillation
        if (std::fabs(yaw_dps) > 25.0f) {
            accum_yaw_deg += yaw_dps * (kPollMs / 1000.0f);
            const int sign = yaw_dps > 0 ? 1 : -1;
            if (prev_yaw_sign != 0 && sign != prev_yaw_sign && std::fabs(yaw_dps) > 35.0f) {
                ++reversals;
                reversal_decay = 24;  // ~1.2 s window
            }
            prev_yaw_sign = sign;
        } else {
            accum_yaw_deg *= 0.85f;
        }
        if (reversal_decay > 0) {
            if (--reversal_decay == 0) reversals = 0;
        }

        // Tilt deviation from baseline gravity (detects picking up / tipping the robot)
        const float dot_g = anorm > 0.1f ? (ax * g_unit_x + ay * g_unit_y + az * g_unit_z) / anorm : 1.0f;

        const TickType_t now = xTaskGetTickCount();
        if (static_cast<int32_t>(now - cooldown_until) < 0) continue;

        MotionCue cue = MotionCue::None;
        if (std::fabs(accum_yaw_deg) > 150.0f || std::fabs(yaw_dps) > 145.0f) {
            cue = MotionCue::Spin;
            accum_yaw_deg = 0.0f;
            reversals = 0;
            cooldown_until = now + pdMS_TO_TICKS(2600);
        } else if (reversals >= 3) {
            cue = MotionCue::Dance;
            reversals = 0;
            accum_yaw_deg = 0.0f;
            cooldown_until = now + pdMS_TO_TICKS(2600);
        } else if (accel_dyn > 0.65f || jerk > 0.90f || dot_g < 0.72f) {
            cue = MotionCue::Bump;
            cooldown_until = now + pdMS_TO_TICKS(2000);
        } else if (yaw_dps > 36.0f) {
            if (++left_streak >= 3) {
                cue = MotionCue::TurnLeft;
                left_streak = 0;
                cooldown_until = now + pdMS_TO_TICKS(900);
            }
            right_streak = 0;
        } else if (yaw_dps < -36.0f) {
            if (++right_streak >= 3) {
                cue = MotionCue::TurnRight;
                right_streak = 0;
                cooldown_until = now + pdMS_TO_TICKS(900);
            }
            left_streak = 0;
        } else if (accel_dyn > 0.14f || jerk > 0.22f) {
            if (++drive_streak >= 4) {
                cue = MotionCue::Drive;
                drive_streak = 0;
                cooldown_until = now + pdMS_TO_TICKS(1100);
            }
            left_streak = right_streak = 0;
        } else {
            drive_streak = left_streak = right_streak = 0;
        }

        if (cue != MotionCue::None && s_cb) {
            s_cb(cue);
        }
    }
}
}  // namespace

esp_err_t head_imu_init(i2c_master_bus_handle_t bus, HeadMotionCallback callback)
{
    if (!bus) return ESP_ERR_INVALID_ARG;
    s_cb = callback;

    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = LSM6DS3_I2C_ADDR;
    cfg.scl_speed_hz = 400000;
    esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &s_dev);
    if (err != ESP_OK) return err;

    uint8_t who = 0;
    err = read_regs(kRegWhoAmI, &who, 1);
    if (err != ESP_OK || who != kExpectedWhoAmI) {
        ESP_LOGW(kTag, "LSM6DS3TR-C not found (err=%s who=0x%02X)", esp_err_to_name(err), who);
        return err != ESP_OK ? err : ESP_ERR_NOT_FOUND;
    }

    // Accel 104 Hz +/-2g, Gyro 104 Hz +/-500 dps, BDU + auto-increment
    if ((err = write_reg(kRegCtrl3C, 0x44)) != ESP_OK) return err;
    if ((err = write_reg(kRegCtrl1Xl, 0x40)) != ESP_OK) return err;
    if ((err = write_reg(kRegCtrl2G, 0x44)) != ESP_OK) return err;

    vTaskDelay(pdMS_TO_TICKS(80));
    ESP_LOGI(kTag, "LSM6DS3TR-C 6-axis IMU ready (WHO_AM_I=0x%02X)", who);
    return xTaskCreate(imu_task, "head_imu", 4096, nullptr, 4, nullptr) == pdPASS
        ? ESP_OK : ESP_ERR_NO_MEM;
}

bool head_imu_is_moving()
{
    return s_moving.load();
}

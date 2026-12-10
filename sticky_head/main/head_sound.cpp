#include "head_sound.h"

#include <atomic>
#include <cstdint>

#include "driver/ledc.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "pin_config.h"

namespace {
constexpr ledc_mode_t kSpeedMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr uint32_t kDutyOn = 240;

struct Tone {
    uint16_t freq_hz;  // 0 = pause
    uint16_t ms;
};

QueueHandle_t s_queue = nullptr;
std::atomic<bool> s_muted{false};

void set_duty(uint32_t duty)
{
    ledc_set_duty(kSpeedMode, kChannel, duty);
    ledc_update_duty(kSpeedMode, kChannel);
}

void play_seq(const Tone *tones, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (s_muted.load()) break;
        if (tones[i].freq_hz > 0) {
            ledc_set_freq(kSpeedMode, kTimer, tones[i].freq_hz);
            set_duty(kDutyOn);
        } else {
            set_duty(0);
        }
        vTaskDelay(pdMS_TO_TICKS(tones[i].ms));
    }
    set_duty(0);
}

void sound_task(void *)
{
    SoundEffect fx{};
    for (;;) {
        if (xQueueReceive(s_queue, &fx, portMAX_DELAY) != pdTRUE) continue;
        if (s_muted.load()) continue;
        switch (fx) {
        case SoundEffect::Boot: {
            constexpr Tone seq[] = {{1047, 70}, {0, 20}, {1319, 70}, {0, 20}, {1568, 90}, {0, 20}, {2093, 130}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Click: {
            constexpr Tone seq[] = {{2200, 22}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Happy: {
            constexpr Tone seq[] = {{1319, 55}, {0, 15}, {1760, 60}, {0, 15}, {2093, 95}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Love: {
            constexpr Tone seq[] = {{1568, 60}, {1976, 60}, {2349, 60}, {0, 15}, {3136, 110}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Boop: {
            constexpr Tone seq[] = {{1400, 45}, {2100, 55}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Surprised: {
            constexpr Tone seq[] = {{950, 35}, {1650, 35}, {2550, 75}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Dizzy: {
            constexpr Tone seq[] = {{2300, 45}, {1750, 45}, {2050, 45}, {1450, 45}, {1700, 45}, {1100, 80}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Party: {
            constexpr Tone seq[] = {{1319, 50}, {0, 15}, {1568, 50}, {0, 15}, {1976, 50}, {0, 15}, {1568, 45}, {2093, 95}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Turbo: {
            constexpr Tone seq[] = {{1750, 40}, {2350, 65}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Sleepy: {
            constexpr Tone seq[] = {{1150, 85}, {920, 95}, {720, 120}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        case SoundEffect::Angry: {
            constexpr Tone seq[] = {{620, 60}, {0, 20}, {520, 95}};
            play_seq(seq, sizeof(seq) / sizeof(seq[0]));
            break;
        }
        }
    }
}
}  // namespace

esp_err_t head_sound_init()
{
    ledc_timer_config_t timer_config = {};
    timer_config.speed_mode = kSpeedMode;
    timer_config.timer_num = kTimer;
    timer_config.duty_resolution = LEDC_TIMER_10_BIT;
    timer_config.freq_hz = 2000;
    timer_config.clk_cfg = LEDC_AUTO_CLK;
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_config), "head_sound", "timer");

    ledc_channel_config_t ch = {};
    ch.gpio_num = PIN_BUZZER;
    ch.speed_mode = kSpeedMode;
    ch.channel = kChannel;
    ch.intr_type = LEDC_INTR_DISABLE;
    ch.timer_sel = kTimer;
    ch.duty = 0;
    ch.hpoint = 0;
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch), "head_sound", "channel");

    s_queue = xQueueCreate(1, sizeof(SoundEffect));
    if (!s_queue) return ESP_ERR_NO_MEM;
    return xTaskCreate(sound_task, "head_sound", 2560, nullptr, 3, nullptr) == pdPASS
        ? ESP_OK : ESP_ERR_NO_MEM;
}

void head_sound_play(SoundEffect effect)
{
    if (!s_queue || s_muted.load()) return;
    xQueueOverwrite(s_queue, &effect);
}

void head_sound_set_muted(bool muted)
{
    s_muted.store(muted);
}

bool head_sound_is_muted()
{
    return s_muted.load();
}

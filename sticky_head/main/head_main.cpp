#include <atomic>
#include <cmath>
#include <cstdint>

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "head_face.h"
#include "head_imu.h"
#include "head_input.h"
#include "head_sound.h"
#include "nvs_flash.h"
#include "sticky_battery.h"
#include "sticky_display.h"
#include "sticky_sht40.h"

namespace {
constexpr char kTag[] = "sticky_head";
constexpr int kExprCount = static_cast<int>(Expression::Count);
constexpr unsigned kDarkPartialLimit = 12;

enum class EvKind : uint8_t { Touch, Button, Motion };
struct Ev {
    EvKind kind;
    int a;
    int b;
};

QueueHandle_t s_events = nullptr;
QueueHandle_t s_frames = nullptr;
std::atomic<bool> s_visible_flipped{false};
std::atomic<bool> s_refreshing{false};
std::atomic<bool> s_power_off_drawn{false};

bool reached(TickType_t now, TickType_t deadline)
{
    return static_cast<int32_t>(now - deadline) >= 0;
}

void post_ev(const Ev &ev)
{
    if (s_events) xQueueSend(s_events, &ev, 0);
}

void on_touch(int x, int y)     { post_ev({EvKind::Touch, x, y}); }
void on_button(ButtonAction a)  { post_ev({EvKind::Button, static_cast<int>(a), 0}); }
void on_motion(MotionCue cue)   { post_ev({EvKind::Motion, static_cast<int>(cue), 0}); }

void render_task(void *)
{
    Canvas *canvas = sticky_display_canvas();
    const bool has_bat = sticky_battery_init(board_sensor_i2c_bus()) == ESP_OK;
    int battery = -1;
    int temp_c = -100;
    TickType_t sensor_due = xTaskGetTickCount();
    HeadState req{}, last{};
    bool first = true;
    bool has_req = false;
    unsigned partials_since_full = 0;

    for (;;) {
        if (xQueueReceive(s_frames, &req, pdMS_TO_TICKS(15000)) == pdTRUE) has_req = true;
        if (!has_req) continue;

        const TickType_t now = xTaskGetTickCount();
        if (reached(now, sensor_due)) {
            if (has_bat) {
                BatteryReading br{};
                if (sticky_battery_read(br) == ESP_OK) battery = br.percent;
            }
            Sht40Reading sr{};
            if (sticky_sht40_read(sr) == ESP_OK) {
                temp_c = static_cast<int>(std::lround(sr.temperature_c));
            }
            sensor_due = now + pdMS_TO_TICKS(15000);
        }
        req.battery = battery;
        req.temp_c = temp_c;

        const bool same = !first &&
            !req.power_off &&
            last.expression == req.expression &&
            last.blinking == req.blinking &&
            last.dark_visor == req.dark_visor &&
            last.flipped == req.flipped &&
            last.auto_mode == req.auto_mode &&
            last.muted == req.muted &&
            last.gaze_x == req.gaze_x &&
            last.gaze_y == req.gaze_y &&
            last.battery == req.battery &&
            last.temp_c == req.temp_c;
        if (same) continue;

        const bool force_full = first ||
            req.power_off ||
            last.dark_visor != req.dark_visor ||
            last.flipped != req.flipped ||
            partials_since_full >= kDarkPartialLimit;

        s_refreshing.store(true);
        draw_head_screen(*canvas, req);
        const esp_err_t err = force_full
            ? sticky_display_refresh_monochrome()
            : sticky_display_refresh_partial();
        s_refreshing.store(false);

        if (req.power_off) {
            sticky_display_sleep();
            s_power_off_drawn.store(true);
            for (;;) vTaskDelay(portMAX_DELAY);
        }

        if (err == ESP_OK) {
            first = false;
            last = req;
            partials_since_full = force_full ? 0 : (partials_since_full + 1);
            s_visible_flipped.store(req.flipped);
        } else {
            first = true;
            ESP_LOGW(kTag, "Display refresh failed: %s", esp_err_to_name(err));
        }
    }
}

void push_frame(const HeadState &state)
{
    if (s_frames) xQueueOverwrite(s_frames, &state);
}

void brain_task(void *)
{
    HeadState state{};
    uint32_t rng = 0x5A17BEEFu;
    auto next_rand = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    const TickType_t boot_now = xTaskGetTickCount();
    TickType_t reaction_until = boot_now + pdMS_TO_TICKS(2600);
    TickType_t blink_due = boot_now + pdMS_TO_TICKS(4800);
    TickType_t blink_end = 0;
    TickType_t gaze_due = boot_now + pdMS_TO_TICKS(7500);
    TickType_t mood_due = boot_now + pdMS_TO_TICKS(24000);
    TickType_t last_activity = boot_now;
    int poke_combo = 0;

    // Greet cheerfully on startup!
    state.expression = Expression::Happy;
    push_frame(state);
    head_sound_play(SoundEffect::Boot);
    ESP_LOGI(kTag, "Mecha Head online (480x800 Dark Visor, Auto IMU + Touch)");

    for (;;) {
        Ev ev{};
        const bool got = xQueueReceive(s_events, &ev, pdMS_TO_TICKS(80)) == pdTRUE;
        const TickType_t now = xTaskGetTickCount();
        bool dirty = false;

        if (got) {
            last_activity = now;
            if (ev.kind == EvKind::Touch) {
                const HeadHit hit = head_hit(s_visible_flipped.load(), ev.a, ev.b);
                ESP_LOGI(kTag, "Touch (%d,%d) flip=%d -> hit=%d",
                         ev.a, ev.b, s_visible_flipped.load(), static_cast<int>(hit));
                state.blinking = false;
                switch (hit) {
                case HeadHit::PetForehead:
                    if (state.expression == Expression::Happy) {
                        state.expression = Expression::Love;
                        head_sound_play(SoundEffect::Love);
                    } else {
                        state.expression = Expression::Happy;
                        head_sound_play(SoundEffect::Happy);
                    }
                    state.gaze_x = state.gaze_y = 0;
                    reaction_until = now + pdMS_TO_TICKS(3500);
                    dirty = true;
                    break;
                case HeadHit::PokeEyes:
                    ++poke_combo;
                    if (poke_combo % 3 == 1) {
                        state.expression = Expression::Surprised;
                        head_sound_play(SoundEffect::Surprised);
                    } else if (poke_combo % 3 == 2) {
                        state.expression = Expression::Wink;
                        head_sound_play(SoundEffect::Boop);
                    } else {
                        state.expression = Expression::Angry;
                        head_sound_play(SoundEffect::Angry);
                    }
                    state.gaze_x = state.gaze_y = 0;
                    reaction_until = now + pdMS_TO_TICKS(3000);
                    dirty = true;
                    break;
                case HeadHit::TickleChin:
                    state.expression = state.expression == Expression::Party
                        ? Expression::Cool : Expression::Party;
                    state.gaze_x = state.gaze_y = 0;
                    head_sound_play(SoundEffect::Party);
                    reaction_until = now + pdMS_TO_TICKS(3500);
                    dirty = true;
                    break;
                case HeadHit::Prev: {
                    const int idx = (static_cast<int>(state.expression) + kExprCount - 1) % kExprCount;
                    state.expression = static_cast<Expression>(idx);
                    state.auto_mode = false;
                    state.gaze_x = state.gaze_y = 0;
                    head_sound_play(SoundEffect::Click);
                    dirty = true;
                    break;
                }
                case HeadHit::Next: {
                    const int idx = (static_cast<int>(state.expression) + 1) % kExprCount;
                    state.expression = static_cast<Expression>(idx);
                    state.auto_mode = false;
                    state.gaze_x = state.gaze_y = 0;
                    head_sound_play(SoundEffect::Click);
                    dirty = true;
                    break;
                }
                case HeadHit::ToggleAuto:
                    state.auto_mode = !state.auto_mode;
                    if (state.auto_mode) {
                        state.expression = Expression::Neutral;
                        reaction_until = 0;
                        head_sound_play(SoundEffect::Happy);
                    } else {
                        head_sound_play(SoundEffect::Click);
                    }
                    dirty = true;
                    break;
                case HeadHit::Flip:
                    state.flipped = !state.flipped;
                    head_sound_play(SoundEffect::Click);
                    ESP_LOGI(kTag, "Portrait flip -> %s", state.flipped ? "180deg" : "0deg");
                    dirty = true;
                    break;
                case HeadHit::ToggleTheme:
                    state.dark_visor = !state.dark_visor;
                    head_sound_play(SoundEffect::Click);
                    ESP_LOGI(kTag, "Theme -> %s", state.dark_visor ? "Dark Visor" : "Light Paper");
                    dirty = true;
                    break;
                case HeadHit::ToggleSound:
                    state.muted = !state.muted;
                    head_sound_set_muted(state.muted);
                    if (!state.muted) head_sound_play(SoundEffect::Click);
                    ESP_LOGI(kTag, "Sound -> %s", state.muted ? "MUTE" : "ON");
                    dirty = true;
                    break;
                default:
                    break;
                }
            } else if (ev.kind == EvKind::Button) {
                const auto act = static_cast<ButtonAction>(ev.a);
                state.blinking = false;
                if (act == ButtonAction::UpClick) {
                    const int idx = (static_cast<int>(state.expression) + kExprCount - 1) % kExprCount;
                    state.expression = static_cast<Expression>(idx);
                    state.auto_mode = false;
                    state.gaze_x = state.gaze_y = 0;
                    head_sound_play(SoundEffect::Click);
                    dirty = true;
                } else if (act == ButtonAction::DownClick) {
                    const int idx = (static_cast<int>(state.expression) + 1) % kExprCount;
                    state.expression = static_cast<Expression>(idx);
                    state.auto_mode = false;
                    state.gaze_x = state.gaze_y = 0;
                    head_sound_play(SoundEffect::Click);
                    dirty = true;
                } else if (act == ButtonAction::DownLongPress) {
                    ESP_LOGI(kTag, "Power off requested via DOWN 3s hold");
                    head_sound_play(SoundEffect::Sleepy);
                    state.power_off = true;
                    state.expression = Expression::Sleepy;
                    state.blinking = false;
                    state.gaze_x = state.gaze_y = 0;
                    push_frame(state);
                    vTaskDelay(pdMS_TO_TICKS(350));
                    const TickType_t wait_end = xTaskGetTickCount() + pdMS_TO_TICKS(6000);
                    while (!s_power_off_drawn.load() && !reached(xTaskGetTickCount(), wait_end)) {
                        vTaskDelay(pdMS_TO_TICKS(50));
                    }
                    board_power_off();
                } else if (act == ButtonAction::OkClick) {
                    state.dark_visor = !state.dark_visor;
                    head_sound_play(SoundEffect::Click);
                    dirty = true;
                } else if (act == ButtonAction::OkLongPress) {
                    state.muted = !state.muted;
                    head_sound_set_muted(state.muted);
                    if (!state.muted) head_sound_play(SoundEffect::Happy);
                    dirty = true;
                }
            } else if (ev.kind == EvKind::Motion && state.auto_mode) {
                const auto cue = static_cast<MotionCue>(ev.a);
                state.blinking = false;
                state.gaze_x = state.gaze_y = 0;
                switch (cue) {
                case MotionCue::Spin:
                    state.expression = Expression::Dizzy;
                    head_sound_play(SoundEffect::Dizzy);
                    reaction_until = now + pdMS_TO_TICKS(3200);
                    dirty = true;
                    break;
                case MotionCue::Dance:
                    state.expression = Expression::Party;
                    head_sound_play(SoundEffect::Party);
                    reaction_until = now + pdMS_TO_TICKS(3200);
                    dirty = true;
                    break;
                case MotionCue::Bump:
                    state.expression = Expression::Surprised;
                    head_sound_play(SoundEffect::Surprised);
                    reaction_until = now + pdMS_TO_TICKS(2400);
                    dirty = true;
                    break;
                case MotionCue::TurnLeft:
                    state.expression = state.flipped ? Expression::LookRight : Expression::LookLeft;
                    reaction_until = now + pdMS_TO_TICKS(1500);
                    dirty = true;
                    break;
                case MotionCue::TurnRight:
                    state.expression = state.flipped ? Expression::LookLeft : Expression::LookRight;
                    reaction_until = now + pdMS_TO_TICKS(1500);
                    dirty = true;
                    break;
                case MotionCue::Drive:
                    if (state.expression != Expression::Focused) {
                        head_sound_play(SoundEffect::Turbo);
                    }
                    state.expression = Expression::Focused;
                    reaction_until = now + pdMS_TO_TICKS(1800);
                    dirty = true;
                    break;
                default:
                    break;
                }
                if (dirty) {
                    ESP_LOGI(kTag, "IMU cue=%d -> %s", ev.a, expression_name(state.expression));
                }
            }
        }

        // Living idle animation & state decay in Auto mode
        if (state.auto_mode) {
            if (head_imu_is_moving()) last_activity = now;

            if (reaction_until != 0 && reached(now, reaction_until)) {
                reaction_until = 0;
                state.expression = Expression::Neutral;
                state.gaze_x = state.gaze_y = 0;
                state.blinking = false;
                blink_due = now + pdMS_TO_TICKS(3800 + (next_rand() % 2500));
                dirty = true;
            }

            // Finish blink frame quickly
            if (state.blinking && reached(now, blink_end)) {
                state.blinking = false;
                dirty = true;
            }

            // Sleepy after 90s of stillness
            if (reaction_until == 0 && state.expression == Expression::Neutral &&
                !state.blinking && (now - last_activity) > pdMS_TO_TICKS(90000)) {
                state.expression = Expression::Sleepy;
                state.gaze_x = state.gaze_y = 0;
                head_sound_play(SoundEffect::Sleepy);
                dirty = true;
            }

            // Natural blink & gaze wander while Neutral idle
            if (reaction_until == 0 && state.expression == Expression::Neutral && !state.blinking) {
                if (reached(now, blink_due)) {
                    state.blinking = true;
                    blink_end = now + pdMS_TO_TICKS(450);
                    blink_due = now + pdMS_TO_TICKS(4500 + (next_rand() % 3000));
                    dirty = true;
                } else if (reached(now, gaze_due)) {
                    constexpr int8_t gx_opts[] = {-22, 0, 0, 22};
                    constexpr int8_t gy_opts[] = {-8, 0, 0, 8};
                    state.gaze_x = gx_opts[next_rand() % 4];
                    state.gaze_y = gy_opts[next_rand() % 4];
                    gaze_due = now + pdMS_TO_TICKS(6500 + (next_rand() % 4000));
                    dirty = true;
                } else if (reached(now, mood_due)) {
                    constexpr Expression idle_moods[] = {
                        Expression::Wink, Expression::Happy, Expression::Cool
                    };
                    state.expression = idle_moods[next_rand() % 3];
                    state.gaze_x = state.gaze_y = 0;
                    reaction_until = now + pdMS_TO_TICKS(3200);
                    mood_due = now + pdMS_TO_TICKS(22000 + (next_rand() % 12000));
                    dirty = true;
                }
            }
        }

        if (dirty) push_frame(state);
    }
}
}  // namespace

extern "C" void app_main()
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(board_init());
    sticky_sht40_init(board_sensor_i2c_bus());
    ESP_ERROR_CHECK(sticky_display_init());
    ESP_ERROR_CHECK(head_sound_init());

    s_events = xQueueCreate(24, sizeof(Ev));
    s_frames = xQueueCreate(1, sizeof(HeadState));
    configASSERT(s_events && s_frames);

    configASSERT(xTaskCreate(render_task, "panel", 6144, nullptr, 3, nullptr) == pdPASS);
    configASSERT(xTaskCreate(brain_task, "brain", 4096, nullptr, 6, nullptr) == pdPASS);

    ESP_ERROR_CHECK(head_input_init(on_touch, on_button));
    if (head_imu_init(board_sensor_i2c_bus(), on_motion) != ESP_OK) {
        ESP_LOGW(kTag, "IMU unavailable; continuing with touch + idle life");
    }
}

#include "head_input.h"

#include <algorithm>
#include <cstdint>

#include "button_gpio.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gt911.h"
#include "iot_button.h"
#include "pin_config.h"

namespace {
constexpr char kTag[] = "head_input";
constexpr uint16_t kDisplayWidth = 800;
constexpr uint16_t kDisplayHeight = 480;
constexpr uint16_t kPortraitWidth = 480;
constexpr uint16_t kPortraitHeight = 800;

i2c_master_bus_handle_t s_touch_bus = nullptr;
GT911 s_gt911;
button_handle_t s_btn_up = nullptr;
button_handle_t s_btn_down = nullptr;
button_handle_t s_btn_ok = nullptr;
HeadTouchCallback s_touch_cb = nullptr;
HeadButtonCallback s_btn_cb = nullptr;

uint16_t scale_coord(uint16_t value, uint16_t src_max, uint16_t dst_max)
{
    const uint16_t clamped = std::min(value, src_max);
    return static_cast<uint16_t>((static_cast<uint32_t>(clamped) * dst_max + src_max / 2U) / src_max);
}

void map_gt911_to_panel(uint16_t tx, uint16_t ty, uint16_t &dx, uint16_t &dy)
{
    const uint16_t px = scale_coord(tx, kDisplayWidth, kPortraitWidth - 1U);
    const uint16_t my = std::min(ty, kDisplayHeight);
    const uint16_t py = scale_coord(kDisplayHeight - my, kDisplayHeight, kPortraitHeight - 1U);
    const uint16_t fbx = kDisplayWidth - py - 1U;
    const uint16_t fby = px;
    dx = kDisplayWidth - fbx - 1U;
    dy = kDisplayHeight - fby - 1U;
}

void touch_task(void *)
{
    bool was_down = false;
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        GTPoint pts[2] = {};
        const int8_t count = s_gt911.read_points(pts, 2);
        if (count == 1) {
            if (!was_down) {
                uint16_t x = 0, y = 0;
                map_gt911_to_panel(pts[0].x, pts[0].y, x, y);
                if (s_touch_cb) s_touch_cb(x, y);
                was_down = true;
            }
        } else if (count != GT911::kNoUpdate) {
            was_down = false;
        }
        vTaskDelayUntil(&next, pdMS_TO_TICKS(30));
    }
}

void on_up_click(void *, void *)         { if (s_btn_cb) s_btn_cb(ButtonAction::UpClick); }
void on_down_click(void *, void *)       { if (s_btn_cb) s_btn_cb(ButtonAction::DownClick); }
void on_down_long_press(void *, void *)  { if (s_btn_cb) s_btn_cb(ButtonAction::DownLongPress); }
void on_ok_click(void *, void *)         { if (s_btn_cb) s_btn_cb(ButtonAction::OkClick); }
void on_ok_long_press(void *, void *)    { if (s_btn_cb) s_btn_cb(ButtonAction::OkLongPress); }

esp_err_t make_button(int gpio, uint16_t long_press_ms, button_handle_t *handle)
{
    button_config_t cfg = {};
    cfg.long_press_time = long_press_ms;
    cfg.short_press_time = 180;
    button_gpio_config_t gcfg = {};
    gcfg.gpio_num = gpio;
    gcfg.active_level = 0;
    return iot_button_new_gpio_device(&cfg, &gcfg, handle);
}
}  // namespace

esp_err_t head_input_init(HeadTouchCallback on_touch, HeadButtonCallback on_button)
{
    s_touch_cb = on_touch;
    s_btn_cb = on_button;

    // Physical buttons (DOWN 3s long press = hardware power off; OK 1.2s = mute)
    if (make_button(PIN_BTN_UP, 1500, &s_btn_up) == ESP_OK) {
        iot_button_register_cb(s_btn_up, BUTTON_SINGLE_CLICK, nullptr, on_up_click, nullptr);
    }
    if (make_button(PIN_BTN_DOWN, 3000, &s_btn_down) == ESP_OK) {
        iot_button_register_cb(s_btn_down, BUTTON_SINGLE_CLICK, nullptr, on_down_click, nullptr);
        iot_button_register_cb(s_btn_down, BUTTON_LONG_PRESS_START, nullptr, on_down_long_press, nullptr);
    }
    if (make_button(PIN_BTN_OK, 1200, &s_btn_ok) == ESP_OK) {
        iot_button_register_cb(s_btn_ok, BUTTON_SINGLE_CLICK, nullptr, on_ok_click, nullptr);
        iot_button_register_cb(s_btn_ok, BUTTON_LONG_PRESS_START, nullptr, on_ok_long_press, nullptr);
    }

    // GT911 touch controller
    gpio_config_t pwr = {};
    pwr.pin_bit_mask = 1ULL << PIN_TOUCH_EN;
    pwr.mode = GPIO_MODE_OUTPUT;
    gpio_config(&pwr);
    gpio_set_level(static_cast<gpio_num_t>(PIN_TOUCH_EN), 1);
    vTaskDelay(pdMS_TO_TICKS(250));

    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.i2c_port = I2C_NUM_0;
    bus_cfg.sda_io_num = static_cast<gpio_num_t>(PIN_TOUCH_SDA);
    bus_cfg.scl_io_num = static_cast<gpio_num_t>(PIN_TOUCH_SCL);
    bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = 1;
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_touch_bus);
    if (err != ESP_OK) return err;

    if (!s_gt911.begin(PIN_TOUCH_INT, PIN_TOUCH_RST, kDisplayWidth, kDisplayHeight, s_touch_bus)) {
        ESP_LOGE(kTag, "GT911 init failed");
        return ESP_FAIL;
    }
    uint16_t sw = 0, sh = 0;
    s_gt911.readResolution(sw, sh);
    ESP_LOGI(kTag, "GT911 ready: sensor=%ux%u addr=0x%02X", sw, sh, s_gt911.address());
    return xTaskCreate(touch_task, "head_touch", 4096, nullptr, 5, nullptr) == pdPASS
        ? ESP_OK : ESP_ERR_NO_MEM;
}

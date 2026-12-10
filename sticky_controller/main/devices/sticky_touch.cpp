#include "sticky_touch.h"

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "controller_input.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gt911.h"
#include "pin_config.h"

namespace {

constexpr char kTag[] = "sticky_touch";
constexpr uint16_t kDisplayWidth = 800;
constexpr uint16_t kDisplayHeight = 480;
constexpr uint16_t kPortraitWidth = 480;
constexpr uint16_t kPortraitHeight = 800;
constexpr TickType_t kPollInterval = pdMS_TO_TICKS(30);
constexpr uint32_t kTaskStackSize = 4096;
constexpr UBaseType_t kTaskPriority = 5;
constexpr TickType_t kStopTimeout = pdMS_TO_TICKS(200);

i2c_master_bus_handle_t s_touch_bus = nullptr;
GT911 s_controller;
TaskHandle_t s_touch_task = nullptr;
std::atomic<bool> s_stop_requested{false};
std::atomic<bool> s_task_running{false};
std::atomic<bool> s_polling_paused{false};
bool s_controller_ready = false;
bool s_touching = false;
uint16_t s_last_x = 0;
uint16_t s_last_y = 0;

uint16_t scale_coordinate(uint16_t value,
                          uint16_t source_max,
                          uint16_t target_max)
{
    const uint16_t clamped = std::min(value, source_max);
    return static_cast<uint16_t>(
        (static_cast<uint32_t>(clamped) * target_max + source_max / 2U) /
        source_max);
}

void transform_touch_coordinate(uint16_t touch_x,
                                uint16_t touch_y,
                                uint16_t &display_x,
                                uint16_t &display_y)
{
    // Convert the GT911 portrait-oriented coordinates into the display's
    // original landscape framebuffer coordinates.
    const uint16_t portrait_x =
        scale_coordinate(touch_x, kDisplayWidth, kPortraitWidth - 1U);
    const uint16_t mapped_y = std::min(touch_y, kDisplayHeight);
    const uint16_t portrait_y =
        scale_coordinate(kDisplayHeight - mapped_y,
                         kDisplayHeight,
                         kPortraitHeight - 1U);

    const uint16_t framebuffer_x = kDisplayWidth - portrait_y - 1U;
    const uint16_t framebuffer_y = portrait_x;

    // sticky_display rotates the framebuffer by 180 degrees before sending it
    // to the panel. GT911 coordinates are independent of that display-layer
    // rotation, so apply the same rotation here and expose normal physical
    // screen coordinates to the app.
    display_x = kDisplayWidth - framebuffer_x - 1U;
    display_y = kDisplayHeight - framebuffer_y - 1U;
}

void touch_task(void *)
{
    TickType_t next_poll = xTaskGetTickCount();
    while (true) {
        if (s_stop_requested) {
            s_polling_paused.store(true);
            vTaskDelay(kPollInterval);
            next_poll = xTaskGetTickCount();
            continue;
        }
        s_polling_paused.store(false);

        GTPoint points[2] = {};
        const int8_t count = s_controller.read_points(points, 2);
        if (count == 1) {
            transform_touch_coordinate(points[0].x, points[0].y, s_last_x, s_last_y);
            controller_touch(true, s_last_x, s_last_y);
            s_touching = true;
        } else if (count != GT911::kNoUpdate) {
            if (s_touching) controller_touch(false, s_last_x, s_last_y);
            s_touching = false;
        }

        vTaskDelayUntil(&next_poll, kPollInterval);
    }

}

}  // namespace

esp_err_t sticky_touch_init()
{
    if (s_task_running.load()) {
        s_polling_paused.store(false);
        s_stop_requested.store(false);
        return ESP_OK;
    }
    if (s_controller_ready) {
        s_stop_requested.store(false);
        s_touching = false;
        s_task_running.store(true);
        if (xTaskCreate(touch_task, "sticky_touch", kTaskStackSize, nullptr,
                        kTaskPriority, &s_touch_task) != pdPASS) {
            s_task_running.store(false);
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }
    s_stop_requested = false;
    gpio_config_t power_config = {};
    power_config.pin_bit_mask = 1ULL << PIN_TOUCH_EN;
    power_config.mode = GPIO_MODE_OUTPUT;
    power_config.pull_up_en = GPIO_PULLUP_DISABLE;
    power_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    power_config.intr_type = GPIO_INTR_DISABLE;

    esp_err_t result = gpio_config(&power_config);
    if (result != ESP_OK) {
        return result;
    }
    result = gpio_set_level(static_cast<gpio_num_t>(PIN_TOUCH_EN), 1);
    if (result != ESP_OK) {
        return result;
    }
    vTaskDelay(pdMS_TO_TICKS(250));

    i2c_master_bus_config_t bus_config = {};
    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = static_cast<gpio_num_t>(PIN_TOUCH_SDA);
    bus_config.scl_io_num = static_cast<gpio_num_t>(PIN_TOUCH_SCL);
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = 1;
    result = s_touch_bus == nullptr
        ? i2c_new_master_bus(&bus_config, &s_touch_bus) : ESP_OK;
    if (result != ESP_OK) {
        return result;
    }

    if (!s_controller.begin(PIN_TOUCH_INT,
                            PIN_TOUCH_RST,
                            kDisplayWidth,
                            kDisplayHeight,
                            s_touch_bus)) {
        ESP_LOGE(kTag, "GT911 initialization failed");
        s_controller.deinit();
        return ESP_FAIL;
    }
    s_controller_ready = true;

    uint16_t sensor_width = 0;
    uint16_t sensor_height = 0;
    s_controller.readResolution(sensor_width, sensor_height);
    ESP_LOGI(kTag, "GT911 ready: sensor=%ux%u display=%ux%u address=0x%02X",
             sensor_width, sensor_height,
             kDisplayWidth, kDisplayHeight, s_controller.address());

    s_task_running.store(true);
    if (xTaskCreate(touch_task,
                    "sticky_touch",
                    kTaskStackSize,
                    nullptr,
                    kTaskPriority,
                    &s_touch_task) != pdPASS) {
        s_task_running.store(false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t sticky_touch_stop()
{
    if (!s_task_running.load()) {
        return ESP_OK;
    }

    s_stop_requested = true;
    const TickType_t deadline = xTaskGetTickCount() + kStopTimeout;
    while (!s_polling_paused.load()) {
        if (static_cast<int32_t>(xTaskGetTickCount() - deadline) >= 0) {
            ESP_LOGE(kTag, "Timed out while stopping touch task");
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    ESP_LOGI(kTag, "Touch polling stopped");
    return ESP_OK;
}

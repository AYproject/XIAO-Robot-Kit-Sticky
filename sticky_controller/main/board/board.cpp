#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pin_config.h"

namespace {

i2c_master_bus_handle_t s_sensor_i2c_bus = nullptr;

esp_err_t configure_output(gpio_num_t pin, uint32_t level)
{
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << pin;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    esp_err_t result = gpio_config(&config);
    if (result == ESP_OK) {
        result = gpio_set_level(pin, level);
    }
    return result;
}

}  // namespace

esp_err_t board_init()
{
    const bool woke_from_deep_sleep =
        esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED;

    if (woke_from_deep_sleep) {
        // Return the wake button from RTC IO to normal digital GPIO.
        rtc_gpio_deinit(static_cast<gpio_num_t>(PIN_POWER_BTN));
        // POWER_HOLD and POWER_LOCK were retained across deep sleep. Preload
        // both output levels before releasing the holds so the board never
        // briefly drops its own power latch.
        gpio_set_direction(static_cast<gpio_num_t>(PIN_POWER_HOLD),
                           GPIO_MODE_OUTPUT);
        gpio_set_level(static_cast<gpio_num_t>(PIN_POWER_HOLD), 1);
        gpio_set_direction(static_cast<gpio_num_t>(PIN_POWER_LOCK),
                           GPIO_MODE_OUTPUT);
        gpio_set_level(static_cast<gpio_num_t>(PIN_POWER_LOCK), 1);
    }

    gpio_deep_sleep_hold_dis();
    constexpr gpio_num_t kPossiblyHeldPins[] = {
        static_cast<gpio_num_t>(PIN_POWER_HOLD),
        static_cast<gpio_num_t>(PIN_POWER_LOCK),
        static_cast<gpio_num_t>(PIN_POWER_BTN),
        static_cast<gpio_num_t>(PIN_EPD_EN),
        static_cast<gpio_num_t>(PIN_TOUCH_EN),
        static_cast<gpio_num_t>(PIN_TOUCH_RST),
        static_cast<gpio_num_t>(PIN_MIC_EN),
        static_cast<gpio_num_t>(PIN_SD_EN),
        static_cast<gpio_num_t>(PIN_BUZZER),
        static_cast<gpio_num_t>(PIN_BAT_CHG_EN),
    };
    for (gpio_num_t pin : kPossiblyHeldPins) {
        gpio_hold_dis(pin);
    }

    // Hold the board power first, then allow the rails to settle before
    // configuring buses and peripherals.
    gpio_config_t power_config = {};
    power_config.pin_bit_mask =
        (1ULL << PIN_POWER_HOLD) | (1ULL << PIN_POWER_LOCK);
    power_config.mode = GPIO_MODE_OUTPUT;
    power_config.pull_up_en = GPIO_PULLUP_DISABLE;
    power_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    power_config.intr_type = GPIO_INTR_DISABLE;

    esp_err_t result = gpio_config(&power_config);
    if (result != ESP_OK) {
        return result;
    }

    result = gpio_set_level(static_cast<gpio_num_t>(PIN_POWER_HOLD), 1);
    if (result != ESP_OK) {
        return result;
    }
    result = gpio_set_level(static_cast<gpio_num_t>(PIN_POWER_LOCK), 1);
    if (result != ESP_OK) {
        return result;
    }
    vTaskDelay(pdMS_TO_TICKS(100));

    // Enable BQ25616 battery charging (EN_BAT_CHGn / GPIO39 is active low;
    // GPIO39 defaults to JTAG MTCK with internal pull-up after reset, which
    // otherwise leaves charging disabled).
    result = configure_output(static_cast<gpio_num_t>(PIN_BAT_CHG_EN), 0);
    if (result != ESP_OK) {
        return result;
    }

    gpio_config_t ext_pwr_config = {};
    ext_pwr_config.pin_bit_mask = 1ULL << PIN_EXTERNAL_POWER;
    ext_pwr_config.mode = GPIO_MODE_INPUT;
    ext_pwr_config.pull_up_en = GPIO_PULLUP_DISABLE;
    ext_pwr_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    ext_pwr_config.intr_type = GPIO_INTR_DISABLE;
    result = gpio_config(&ext_pwr_config);
    if (result != ESP_OK) {
        return result;
    }

    result = gpio_install_isr_service(0);
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
        return result;
    }

    // MicroSD and the e-paper panel share SPI2. Keep SD deselected during
    // display initialization. SD_EN is active high; sticky_sdcard_init()
    // powers the card off later, before the first SD access.
    result = configure_output(static_cast<gpio_num_t>(PIN_SD_CS), 1);
    if (result != ESP_OK) {
        return result;
    }
    result = configure_output(static_cast<gpio_num_t>(PIN_SD_EN), 1);
    if (result != ESP_OK) {
        return result;
    }

    i2c_master_bus_config_t sensor_bus_config = {};
    sensor_bus_config.i2c_port = I2C_NUM_1;
    sensor_bus_config.sda_io_num = static_cast<gpio_num_t>(PIN_SENSOR_SDA);
    sensor_bus_config.scl_io_num = static_cast<gpio_num_t>(PIN_SENSOR_SCL);
    sensor_bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    sensor_bus_config.glitch_ignore_cnt = 7;
    sensor_bus_config.flags.enable_internal_pullup = 1;
    result = i2c_new_master_bus(&sensor_bus_config, &s_sensor_i2c_bus);
    if (result != ESP_OK) {
        return result;
    }

    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}

i2c_master_bus_handle_t board_sensor_i2c_bus()
{
    return s_sensor_i2c_bus;
}

bool board_external_power_present()
{
    return gpio_get_level(static_cast<gpio_num_t>(PIN_EXTERNAL_POWER)) != 0;
}

[[noreturn]] void board_power_off()
{
    constexpr char kTag[] = "board_power";
    constexpr gpio_num_t kHold = static_cast<gpio_num_t>(PIN_POWER_HOLD);
    constexpr gpio_num_t kLock = static_cast<gpio_num_t>(PIN_POWER_LOCK);
    constexpr gpio_num_t kButtons[] = {
        static_cast<gpio_num_t>(PIN_BTN_OK),
        static_cast<gpio_num_t>(PIN_BTN_UP),
        static_cast<gpio_num_t>(PIN_BTN_DOWN),
    };
    constexpr gpio_num_t kPeripheralOff[] = {
        static_cast<gpio_num_t>(PIN_TOUCH_RST),
        static_cast<gpio_num_t>(PIN_TOUCH_EN),
        static_cast<gpio_num_t>(PIN_MIC_EN),
        static_cast<gpio_num_t>(PIN_SD_EN),
        static_cast<gpio_num_t>(PIN_EPD_EN),
        static_cast<gpio_num_t>(PIN_BUZZER),
    };

    ESP_LOGI(kTag, "Shutting down peripherals and waiting for button release...");
    for (gpio_num_t pin : kPeripheralOff) {
        gpio_set_level(pin, 0);
        gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    }

    // Wait until all side buttons have been released for 80 ms.
    TickType_t released_since = xTaskGetTickCount();
    bool released = false;
    for (;;) {
        bool all_up = true;
        for (gpio_num_t btn : kButtons) {
            if (gpio_get_level(btn) == 0) {
                all_up = false;
                break;
            }
        }
        const TickType_t now = xTaskGetTickCount();
        if (!all_up) {
            released = false;
        } else if (!released) {
            released_since = now;
            released = true;
        } else if (now - released_since >= pdMS_TO_TICKS(80)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    if (!board_external_power_present()) {
        ESP_LOGI(kTag, "Battery mode: cutting VDD_3V3 hardware latch");
        gpio_hold_dis(kHold);
        gpio_hold_dis(kLock);
        gpio_set_level(kHold, 0);
        gpio_set_level(kLock, 0);
        esp_rom_delay_us(20);
        gpio_set_level(kLock, 1);
        esp_rom_delay_us(20);
        gpio_set_level(kLock, 0);
        vTaskDelay(pdMS_TO_TICKS(300));
    }

    // External USB power keeps VDD_3V3 active; enter deep sleep while keeping
    // BQ25616 charging enabled (GPIO39=0) and wake on side AI/OK power button.
    ESP_LOGI(kTag, "USB power present: entering deep sleep (charging kept ON, AI key to wake)");
    gpio_set_level(kHold, 1);
    gpio_set_level(kLock, 1);
    gpio_set_level(static_cast<gpio_num_t>(PIN_BAT_CHG_EN), 0);
    gpio_hold_en(kHold);
    gpio_hold_en(kLock);
    gpio_hold_en(static_cast<gpio_num_t>(PIN_BAT_CHG_EN));
    for (gpio_num_t pin : kPeripheralOff) {
        gpio_hold_en(pin);
    }
    rtc_gpio_pullup_en(static_cast<gpio_num_t>(PIN_POWER_BTN));
    esp_sleep_enable_ext1_wakeup_io(1ULL << PIN_POWER_BTN, ESP_EXT1_WAKEUP_ANY_LOW);
    gpio_deep_sleep_hold_en();
    esp_deep_sleep_start();
}

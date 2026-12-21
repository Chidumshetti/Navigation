#ifdef BUTTON_TEST

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "BUTTON_TEST";
static constexpr gpio_num_t BUTTON_GPIO = GPIO_NUM_6;
static constexpr int64_t SHORT_PRESS_US = 50000;
static constexpr int64_t LONG_PRESS_US = 2000000;
static constexpr int64_t DEBOUNCE_US = 30000;

extern "C" void app_main(void)
{
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << static_cast<uint32_t>(BUTTON_GPIO);
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));

    ESP_LOGI(TAG, "Button test started");
    ESP_LOGI(TAG, "Wiring: GPIO %d -> normally-open push button -> GND",
             static_cast<int>(BUTTON_GPIO));
    ESP_LOGI(TAG, "Released=HIGH, Pressed=LOW");

    int stable_level = gpio_get_level(BUTTON_GPIO);
    int sampled_level = stable_level;
    int64_t last_change_us = esp_timer_get_time();
    int64_t press_start_us = 0;
    bool pressed = false;
    int64_t press_count = 0;
    int64_t last_status_us = esp_timer_get_time();

    while (true) {
        const int64_t now_us = esp_timer_get_time();
        const int level = gpio_get_level(BUTTON_GPIO);

        if (level != sampled_level) {
            sampled_level = level;
            last_change_us = now_us;
        }

        if (level == sampled_level &&
            now_us - last_change_us >= DEBOUNCE_US &&
            level != stable_level) {
            stable_level = level;

            if (stable_level == 0) {
                pressed = true;
                press_start_us = now_us;
                ESP_LOGI(TAG, "PRESS detected (GPIO %d=LOW)",
                         static_cast<int>(BUTTON_GPIO));
            } else if (pressed) {
                pressed = false;
                const int64_t duration_us = now_us - press_start_us;
                press_count++;

                if (duration_us >= LONG_PRESS_US) {
                    ESP_LOGI(TAG, "RELEASE #%lld: LONG press, %lld ms",
                             static_cast<long long>(press_count),
                             static_cast<long long>(duration_us / 1000));
                } else if (duration_us >= SHORT_PRESS_US) {
                    ESP_LOGI(TAG, "RELEASE #%lld: SHORT press, %lld ms",
                             static_cast<long long>(press_count),
                             static_cast<long long>(duration_us / 1000));
                } else {
                    ESP_LOGW(TAG, "RELEASE #%lld: TOO SHORT, %lld ms",
                             static_cast<long long>(press_count),
                             static_cast<long long>(duration_us / 1000));
                }
            }

        }

        if (now_us - last_status_us >= 1000000) {
            last_status_us = now_us;
            ESP_LOGI(TAG, "State: %s (GPIO %d=%d)",
                     stable_level == 0 ? "PRESSED" : "RELEASED",
                     static_cast<int>(BUTTON_GPIO),
                     stable_level);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

#endif // BUTTON_TEST

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "clock_output.h"
#include "speaker_output.h"
#include "photodiode_adc.h"
#include "room_detection.h"
#include "project_config.h"
#include "room_config.h"
#include "optical_result.h"

static const char *TAG = "LIGHT_ROOM_SYS";

#if !defined(SPEAKER_TEST) && !defined(SENSE_SWEEP)
extern "C" void app_main(void)
{
    init_clock_output();
    init_speaker_output();
    init_photodiode_adc();
    init_fft_tables();

    ESP_LOGI(TAG, "Photodiode ADC on GPIO %d | 10 kHz clock on GPIO %d | Speaker on GPIO %d",
             static_cast<int>(PHOTO_GPIO),
             static_cast<int>(CLOCK_OUT_GPIO),
             static_cast<int>(SPEAKER_GPIO));
    ESP_LOGI(TAG, "Room tolerance: +/-%.0f%%", MAX_FREQ_ERROR_RATIO * 100.0);

    int pending_room_id = -1;
    int confirm_count = 0;
    int active_room_id = -1;
    int64_t last_announce_us = 0;
    int64_t last_light_log_us = 0;

    while (true) {
        OpticalResult res;
        const bool beacon_found = measure_optical_frequency(res);
        const double freq_hz = res.peak_hz;
        const int32_t pp = static_cast<int32_t>(res.amp_pp_counts + 0.5f);

        const int64_t now_us = esp_timer_get_time();
        if ((now_us - last_light_log_us) >= LIGHT_LOG_PERIOD_US) {
            last_light_log_us = now_us;
            log_light_level(res);
        }

        if (!beacon_found) {
            pending_room_id = -1;
            confirm_count = 0;
            active_room_id = -1;
            continue;
        }

        double error_pct = 0.0;
        const RoomConfig *room = match_room(freq_hz, error_pct);
        if (room == nullptr) {
            pending_room_id = -1;
            confirm_count = 0;
            ESP_LOGW(TAG, "Measured %.1f Hz (ripple=%ld counts) -> Outside all +/-25%% room bands",
                     freq_hz, static_cast<long>(pp));
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (room->id == pending_room_id) {
            confirm_count++;
        } else {
            pending_room_id = room->id;
            confirm_count = 1;
        }

        ESP_LOGI(TAG, "Beacon: %.1f Hz (ripple=%ld counts) -> %s (target %.0f Hz, error %+.1f%%) [%d/%d]",
                 freq_hz,
                 static_cast<long>(pp),
                 room->name,
                 room->target_hz,
                 error_pct,
                 confirm_count,
                 REQUIRED_CONFIRMATIONS);

        if (confirm_count >= REQUIRED_CONFIRMATIONS) {
            const int64_t now = esp_timer_get_time();
            const bool room_changed = (room->id != active_room_id);
            const bool repeat_due = (now - last_announce_us) >= REPEAT_ANNOUNCE_US;

            if (room_changed || repeat_due) {
                active_room_id = room->id;
                speaker_announce_room(*room);
                last_announce_us = esp_timer_get_time();
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        }
    }
}
#endif

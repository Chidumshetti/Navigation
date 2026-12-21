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

enum class NavigationState {
    Browse,
    Locked,
};

static const RoomConfig *first_room_on_current_floor()
{
    for (const auto &room : ROOMS) {
        if (room.floor_id == CURRENT_FLOOR_ID) {
            return &room;
        }
    }
    return nullptr;
}

static const RoomConfig *next_room_on_current_floor(const RoomConfig *current)
{
    bool found_current = false;
    for (const auto &room : ROOMS) {
        if (room.floor_id != CURRENT_FLOOR_ID) {
            continue;
        }
        if (found_current) {
            return &room;
        }
        if (&room == current) {
            found_current = true;
        }
    }
    return first_room_on_current_floor();
}

static const NavigationRoute *find_navigation_route(int from_room_id, int to_room_id)
{
    for (const auto &route : NAVIGATION_ROUTES) {
        if (route.floor_id == CURRENT_FLOOR_ID &&
            route.from_room_id == from_room_id &&
            route.to_room_id == to_room_id) {
            return &route;
        }
    }
    return nullptr;
}

static const RoomConfig *find_room_by_id(int room_id)
{
    for (const auto &room : ROOMS) {
        if (room.id == room_id) {
            return &room;
        }
    }
    return nullptr;
}

static void announce_navigation(const RoomConfig *current_room, const RoomConfig *target_room)
{
    if (current_room == nullptr || target_room == nullptr) {
        return;
    }

    if (target_room->id == current_room->id) {
        speaker_announce_destination_reached();
        return;
    }

    speaker_announce_room(*current_room);

    const NavigationRoute *route =
        find_navigation_route(current_room->id, target_room->id);
    if (route != nullptr) {
        for (size_t i = 0; i < route->instruction_count; ++i) {
            speaker_announce_direction(route->instructions[i].direction,
                                       route->instructions[i].text);
        }
        return;
    }

    ESP_LOGI(TAG, "No configured route from %s to %s",
             current_room->name,
             target_room->name);
    speaker_announce_direction(NavigationDirection::Straight,
                               "Proceed to destination");
}

static void init_navigation_button()
{
    gpio_config_t button_conf = {};
    button_conf.pin_bit_mask =
        1ULL << static_cast<uint32_t>(NAV_BUTTON_GPIO);
    button_conf.mode = GPIO_MODE_INPUT;
    button_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    button_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    button_conf.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&button_conf));
}

#if !defined(SPEAKER_TEST) && !defined(SENSE_SWEEP) && !defined(BUTTON_TEST)
extern "C" void app_main(void)
{
    init_clock_output();
    init_speaker_output();
    init_photodiode_adc();
    init_navigation_button();
    init_fft_tables();
    photodiode_adc_stop();
    bool adc_running = false;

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
    NavigationState navigation_state = NavigationState::Browse;
    const RoomConfig *browse_room = first_room_on_current_floor();
    const RoomConfig *locked_room = nullptr;
    const RoomConfig *current_room = nullptr;
    bool browse_started = false;
    bool button_pressed = false;
    int64_t button_press_start_us = 0;

    ESP_LOGI(TAG, "Floor navigation ready on floor %d", CURRENT_FLOOR_ID);

    while (true) {
        const bool button_is_low = gpio_get_level(NAV_BUTTON_GPIO) == 0;
        const int64_t button_now_us = esp_timer_get_time();

        if (button_is_low && !button_pressed) {
            button_pressed = true;
            button_press_start_us = button_now_us;
        } else if (!button_is_low && button_pressed) {
            const int64_t press_duration_us =
                button_now_us - button_press_start_us;
            button_pressed = false;

            if (press_duration_us >= NAV_BUTTON_LONG_PRESS_US) {
                if (navigation_state == NavigationState::Browse) {
                    if (browse_room == nullptr) {
                        ESP_LOGW(TAG, "No rooms configured for floor %d",
                                 CURRENT_FLOOR_ID);
                    } else if (!browse_started) {
                        browse_started = true;
                        speaker_announce_room(*browse_room);
                    } else {
                        locked_room = browse_room;
                        navigation_state = NavigationState::Locked;
                        browse_started = false;
                        ESP_LOGI(TAG, "Locked destination: %s", locked_room->name);
                        if (!adc_running) {
                            photodiode_adc_start();
                            adc_running = true;
                        }
                        if (current_room != nullptr) {
                            announce_navigation(current_room, locked_room);
                        } else {
                            ESP_LOGI(TAG, "Destination selected: %s",
                                     locked_room->name);
                        }
                    }
                } else {
                    navigation_state = NavigationState::Browse;
                    browse_room = first_room_on_current_floor();
                    locked_room = nullptr;
                    current_room = nullptr;
                    browse_started = false;
                    ESP_LOGI(TAG, "Navigation unlocked");
                    if (adc_running) {
                        photodiode_adc_stop();
                        adc_running = false;
                    }
                }
            } else if (press_duration_us >= NAV_BUTTON_SHORT_PRESS_US) {
                if (navigation_state == NavigationState::Browse) {
                    browse_room = next_room_on_current_floor(browse_room);
                    if (browse_room != nullptr) {
                        ESP_LOGI(TAG, "Browse: %s", browse_room->name);
                        speaker_announce_room(*browse_room);
                    }
                } else if (navigation_state == NavigationState::Locked) {
                    announce_navigation(current_room, locked_room);
                }
            }
        }

        if (navigation_state == NavigationState::Browse) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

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
                current_room = room;
                if (navigation_state == NavigationState::Locked &&
                    locked_room != nullptr) {
                    announce_navigation(current_room, locked_room);
                } else {
                    speaker_announce_room(*room);
                }
                    speaker_announce_proximity(res.raw_avg);
                last_announce_us = esp_timer_get_time();
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        }
    }
}
#endif

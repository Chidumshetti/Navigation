#include "speaker_output.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "esp_adc/adc_continuous.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "project_config.h"
#include "photodiode_adc.h"
#include "direction_audio.h"
#include "arrival_audio.h"
#include <algorithm>

static const char *TAG = "LIGHT_ROOM_SYS";

static inline void speaker_set_duty_paced(uint32_t duty, int64_t &next_tick_us)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
    next_tick_us += AUDIO_SAMPLE_PERIOD_US;
    while (esp_timer_get_time() < next_tick_us) {
    }
}

static void speaker_play_pcm(const uint8_t *pcm, size_t len, float gain)
{
    int64_t next_tick_us = esp_timer_get_time();

    for (uint32_t d = 0; d <= 128; d += 4) {
        speaker_set_duty_paced(d, next_tick_us);
    }

    for (size_t i = 0; i < len; ++i) {
        const float centered = static_cast<float>(pcm[i]) - 128.0f;
        const float amplified = 128.0f + centered * gain;
        const uint32_t duty = static_cast<uint32_t>(
            std::clamp(amplified, 0.0f, 255.0f));
        speaker_set_duty_paced(duty, next_tick_us);
    }

    for (int32_t d = 128; d >= 0; d -= 4) {
        speaker_set_duty_paced(static_cast<uint32_t>(d), next_tick_us);
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

void init_speaker_output()
{
    ledc_timer_config_t timer_conf = {};
    timer_conf.speed_mode = LEDC_LOW_SPEED_MODE;
    timer_conf.duty_resolution = SPEAKER_PWM_RES;
    timer_conf.timer_num = LEDC_TIMER_1;
    timer_conf.freq_hz = SPEAKER_PWM_CARRIER_HZ;
    timer_conf.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer_conf));

    ledc_channel_config_t ch_conf = {};
    ch_conf.gpio_num = SPEAKER_GPIO;
    ch_conf.speed_mode = LEDC_LOW_SPEED_MODE;
    ch_conf.channel = LEDC_CHANNEL_1;
    ch_conf.timer_sel = LEDC_TIMER_1;
    ch_conf.duty = 0;
    ch_conf.hpoint = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&ch_conf));
}

void speaker_announce_room(const RoomConfig &room)
{
    ESP_LOGI(TAG, "Speaker saying -> \"%s\"", room.name);
    const bool adc_was_running = photodiode_adc_is_running();
    if (adc_was_running) photodiode_adc_stop();
    speaker_play_pcm(room.audio_pcm, room.audio_len, SPEAKER_PCM_GAIN);
    if (adc_was_running) photodiode_adc_start();
}

void speaker_announce_direction(NavigationDirection direction, const char *text)
{
    ESP_LOGI(TAG, "Navigation -> %s", text);
    const bool adc_was_running = photodiode_adc_is_running();
    if (adc_was_running) photodiode_adc_stop();

    if (direction == NavigationDirection::Left ||
        direction == NavigationDirection::Right ||
        direction == NavigationDirection::Straight) {
        if (direction == NavigationDirection::Left) {
            speaker_play_pcm(LEFT_PCM, LEFT_PCM_LEN, SPEAKER_PCM_GAIN);
        } else if (direction == NavigationDirection::Right) {
            speaker_play_pcm(RIGHT_PCM, RIGHT_PCM_LEN, SPEAKER_PCM_GAIN);
        } else {
            speaker_play_pcm(STRAIGHT_PCM, STRAIGHT_PCM_LEN, SPEAKER_PCM_GAIN);
        }
        if (adc_was_running) photodiode_adc_start();
        return;
    }

    uint32_t tone_hz = 900;
    uint32_t pulse_ms = 160;
    uint32_t pulse_count = 1;

    switch (direction) {
    case NavigationDirection::Left:
        tone_hz = 700;
        pulse_count = 2;
        break;
    case NavigationDirection::Right:
        tone_hz = 1100;
        pulse_count = 2;
        break;
    case NavigationDirection::Straight:
        tone_hz = 900;
        pulse_count = 3;
        pulse_ms = 120;
        break;
    case NavigationDirection::Arrive:
        tone_hz = 1300;
        pulse_count = 2;
        pulse_ms = 260;
        break;
    }

    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, tone_hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, SPEAKER_TONE_DUTY);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);

    for (uint32_t i = 0; i < pulse_count; ++i) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, SPEAKER_TONE_DUTY);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(pulse_ms));
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, SPEAKER_PWM_CARRIER_HZ);
    if (adc_was_running) photodiode_adc_start();
}

void speaker_announce_destination_reached()
{
    ESP_LOGI(TAG, "Destination reached");
    const bool adc_was_running = photodiode_adc_is_running();
    if (adc_was_running) photodiode_adc_stop();
    speaker_play_pcm(
        DESTINATION_REACHED_PCM,
        DESTINATION_REACHED_PCM_LEN,
        SPEAKER_PCM_GAIN);
    if (adc_was_running) photodiode_adc_start();
}

void speaker_announce_proximity(int32_t raw_avg)
{
    uint32_t tone_hz = 700;
    uint32_t pulse_count = 1;

    if (raw_avg >= DISTANCE_VERY_NEAR_RAW) {
        tone_hz = 1500;
        pulse_count = 4;
        ESP_LOGI(TAG, "Approximate distance: Very near (<25 cm)");
    } else if (raw_avg >= DISTANCE_NEAR_RAW) {
        tone_hz = 1200;
        pulse_count = 3;
        ESP_LOGI(TAG, "Approximate distance: Near (25-50 cm)");
    } else if (raw_avg >= DISTANCE_MEDIUM_RAW) {
        tone_hz = 900;
        pulse_count = 2;
        ESP_LOGI(TAG, "Approximate distance: Medium (50-100 cm)");
    } else {
        tone_hz = 700;
        pulse_count = 1;
        ESP_LOGI(TAG, "Approximate distance: Far (>100 cm)");
    }

    const bool adc_was_running = photodiode_adc_is_running();
    if (adc_was_running) photodiode_adc_stop();
    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, tone_hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, SPEAKER_TONE_DUTY);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);

    for (uint32_t i = 0; i < pulse_count; ++i) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, SPEAKER_TONE_DUTY);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(140));
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(140));
    }

    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_1, SPEAKER_PWM_CARRIER_HZ);
    if (adc_was_running) photodiode_adc_start();
}

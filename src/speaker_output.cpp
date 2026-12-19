#include "speaker_output.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "esp_adc/adc_continuous.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "project_config.h"
#include "photodiode_adc.h"

static const char *TAG = "LIGHT_ROOM_SYS";

static inline void speaker_set_duty_paced(uint32_t duty, int64_t &next_tick_us)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
    next_tick_us += AUDIO_SAMPLE_PERIOD_US;
    while (esp_timer_get_time() < next_tick_us) {
    }
}

static void speaker_play_pcm(const uint8_t *pcm, size_t len)
{
    int64_t next_tick_us = esp_timer_get_time();

    for (uint32_t d = 0; d <= 128; d += 4) {
        speaker_set_duty_paced(d, next_tick_us);
    }

    for (size_t i = 0; i < len; ++i) {
        speaker_set_duty_paced(pcm[i], next_tick_us);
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
    photodiode_adc_stop();
    speaker_play_pcm(room.audio_pcm, room.audio_len);
    photodiode_adc_start();
}

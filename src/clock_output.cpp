#include "clock_output.h"

#include "esp_err.h"
#include "driver/ledc.h"
#include "project_config.h"

void init_clock_output()
{
    ledc_timer_config_t timer_conf = {};
    timer_conf.speed_mode = LEDC_LOW_SPEED_MODE;
    timer_conf.duty_resolution = CLOCK_LEDC_RES;
    timer_conf.timer_num = LEDC_TIMER_0;
    timer_conf.freq_hz = CLOCK_OUT_FREQ_HZ;
    timer_conf.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer_conf));

    ledc_channel_config_t ch_conf = {};
    ch_conf.gpio_num = CLOCK_OUT_GPIO;
    ch_conf.speed_mode = LEDC_LOW_SPEED_MODE;
    ch_conf.channel = LEDC_CHANNEL_0;
    ch_conf.timer_sel = LEDC_TIMER_0;
    ch_conf.duty = CLOCK_LEDC_HALF_DUTY;
    ch_conf.hpoint = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&ch_conf));
}

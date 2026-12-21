#pragma once

#include <cstddef>
#include <cstdint>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "room_audio.h"

static constexpr gpio_num_t PHOTO_GPIO = GPIO_NUM_3;
static constexpr gpio_num_t CLOCK_OUT_GPIO = GPIO_NUM_4;
static constexpr gpio_num_t SPEAKER_GPIO = GPIO_NUM_5;
static constexpr gpio_num_t NAV_BUTTON_GPIO = GPIO_NUM_6;
static constexpr int64_t NAV_BUTTON_SHORT_PRESS_US = 50000;
static constexpr int64_t NAV_BUTTON_LONG_PRESS_US = 2000000;

static constexpr uint32_t CLOCK_OUT_FREQ_HZ = 10000;
static constexpr ledc_timer_bit_t CLOCK_LEDC_RES = LEDC_TIMER_10_BIT;
static constexpr uint32_t CLOCK_LEDC_HALF_DUTY =
    1U << (static_cast<uint32_t>(CLOCK_LEDC_RES) - 1);

static constexpr uint32_t SPEAKER_PWM_CARRIER_HZ = 62500;
static constexpr ledc_timer_bit_t SPEAKER_PWM_RES = LEDC_TIMER_8_BIT;
static constexpr float SPEAKER_PCM_GAIN = 1.0f;
static constexpr uint32_t SPEAKER_TONE_DUTY = 64;
static constexpr int64_t AUDIO_SAMPLE_PERIOD_US =
    1000000 / ROOM_AUDIO_SAMPLE_RATE_HZ;
static constexpr int64_t REPEAT_ANNOUNCE_US = 4000000;

static constexpr uint32_t ADC_SAMPLE_FREQ_HZ = 50000;
static constexpr uint32_t ADC_FRAME_BYTES = 1024;
static constexpr uint32_t ADC_STORE_BUF_BYTES = 4096;
static constexpr size_t FFT_N = 4096;
static constexpr size_t CAPTURE_SAMPLES = FFT_N;
static constexpr int FFT_AVERAGE_COUNT = 4;
static constexpr int REQUIRED_CONFIRMATIONS = 2;

static constexpr float MIN_SNR_DB = 10.0f;
static constexpr double MIN_BEACON_FREQ_HZ = 1500.0;
static constexpr double MAX_BEACON_FREQ_HZ = 12500.0;
static constexpr int64_t LIGHT_LOG_PERIOD_US = 1000000;
static constexpr int32_t DISTANCE_VERY_NEAR_RAW = 180;
static constexpr int32_t DISTANCE_NEAR_RAW = 140;
static constexpr int32_t DISTANCE_MEDIUM_RAW = 100;

static constexpr int STUCK_HIGH_MV = 2500;
static constexpr int DARK_MV = 15;
static constexpr double MAX_FREQ_ERROR_RATIO = 0.25;

// ============================================================================
// SPEAKER-ONLY SONG PLAYER (built in the [env:speaker-test] environment)
//
// Wiring under test:  GPIO 5 -> 120R -> (+)cap(-) -> (+)speaker(-) -> GND
// (For maximum loudness, use an NPN driver or PAM8403/LM386 amp on GPIO 5.)
//
// Plays "LOSER - Tame Impala Spider-Man Brand New Day" (16 kHz, 8-bit PCM,
// loudness-maximized full 0..255 PWM modulation) in a loop at full volume.
// ============================================================================
#ifdef SPEAKER_TEST

#include <cstddef>
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "driver/ledc.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "hal/ledc_ll.h"
#include "soc/ledc_struct.h"

extern const uint8_t SONG_PCM_START[] asm("_binary_song_pcm_start");
extern const uint8_t SONG_PCM_END[]   asm("_binary_song_pcm_end");

__asm__(
    ".section .rodata.song_pcm, \"a\", @progbits\n"
    ".balign 4\n"
    ".global _binary_song_pcm_start\n"
    "_binary_song_pcm_start:\n"
    ".incbin \"src/song.pcm\"\n"
    ".global _binary_song_pcm_end\n"
    "_binary_song_pcm_end:\n"
    ".previous\n"
);

static constexpr gpio_num_t SPEAKER_GPIO = GPIO_NUM_5;
static constexpr ledc_mode_t MODE = LEDC_LOW_SPEED_MODE;
static constexpr ledc_timer_t TIMER = LEDC_TIMER_1;
static constexpr ledc_channel_t CHANNEL = LEDC_CHANNEL_1;

static constexpr uint32_t SONG_SAMPLE_RATE_HZ = 16000;
static constexpr uint32_t PWM_CARRIER_HZ = 156250; // 80 MHz / 256 / 2 (ultrasonic, low ripple)
static constexpr uint32_t GPTIMER_RES_HZ = 1600000; // 1.6 MHz -> alarm 100 = exact 16 kHz
static constexpr int SPEAKER_PCM_GAIN_NUM = 20;
static constexpr int SPEAKER_PCM_GAIN_DEN = 10;

static constexpr size_t RING_SIZE = 4096; // 256 ms SRAM buffer at 16 kHz (power of 2)
static constexpr size_t RING_MASK = RING_SIZE - 1;

static const char *TAG = "SPEAKER_SONG";

static uint8_t s_ring[RING_SIZE];
static volatile uint32_t s_wr_idx = 0;
static volatile uint32_t s_rd_idx = 0;

static void init_pwm_speaker()
{
    ledc_timer_config_t t = {};
    t.speed_mode = MODE;
    t.duty_resolution = LEDC_TIMER_8_BIT;
    t.timer_num = TIMER;
    t.freq_hz = PWM_CARRIER_HZ;
    t.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));

    ledc_channel_config_t c = {};
    c.gpio_num = SPEAKER_GPIO;
    c.speed_mode = MODE;
    c.channel = CHANNEL;
    c.timer_sel = TIMER;
    c.duty = 0;
    c.hpoint = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

static void ramp_duty(uint32_t from, uint32_t to)
{
    const int step = (to >= from) ? 2 : -2;
    for (int d = static_cast<int>(from);
         (step > 0) ? (d <= static_cast<int>(to)) : (d >= static_cast<int>(to));
         d += step) {
        ledc_set_duty(MODE, CHANNEL, static_cast<uint32_t>(d));
        ledc_update_duty(MODE, CHANNEL);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    ledc_set_duty(MODE, CHANNEL, to);
    ledc_update_duty(MODE, CHANNEL);
}

static bool IRAM_ATTR on_audio_tick(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *)
{
    const uint32_t wr = __atomic_load_n(&s_wr_idx, __ATOMIC_ACQUIRE);
    const uint32_t rd = s_rd_idx;
    uint32_t duty = 128;
    if (rd != wr) {
        const int sample = s_ring[rd & RING_MASK];
        int amplified = 128 + ((sample - 128) * SPEAKER_PCM_GAIN_NUM) /
                               SPEAKER_PCM_GAIN_DEN;
        if (amplified < 0) amplified = 0;
        if (amplified > 255) amplified = 255;
        duty = static_cast<uint32_t>(amplified);
        __atomic_store_n(&s_rd_idx, rd + 1, __ATOMIC_RELEASE);
    }
    ledc_ll_set_duty_int_part(&LEDC, MODE, CHANNEL, duty);
    ledc_ll_set_duty_start(&LEDC, MODE, CHANNEL);
    ledc_ll_ls_channel_update(&LEDC, MODE, CHANNEL);
    return false;
}

static gptimer_handle_t init_audio_timer()
{
    gptimer_handle_t timer = nullptr;
    gptimer_config_t cfg = {};
    cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    cfg.direction = GPTIMER_COUNT_UP;
    cfg.resolution_hz = GPTIMER_RES_HZ;
    ESP_ERROR_CHECK(gptimer_new_timer(&cfg, &timer));

    gptimer_event_callbacks_t cbs = {};
    cbs.on_alarm = on_audio_tick;
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer, &cbs, nullptr));
    ESP_ERROR_CHECK(gptimer_enable(timer));

    gptimer_alarm_config_t alarm_cfg = {};
    alarm_cfg.alarm_count = GPTIMER_RES_HZ / SONG_SAMPLE_RATE_HZ;
    alarm_cfg.reload_count = 0;
    alarm_cfg.flags.auto_reload_on_alarm = true;
    ESP_ERROR_CHECK(gptimer_set_alarm_action(timer, &alarm_cfg));
    return timer;
}

static void play_song_once(gptimer_handle_t timer, const uint8_t *pcm, size_t len)
{
    __atomic_store_n(&s_wr_idx, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&s_rd_idx, 0, __ATOMIC_RELEASE);

    // Pre-fill ring buffer before starting timer
    size_t pos = 0;
    while (pos < len && pos < (RING_SIZE - 1)) {
        s_ring[pos & RING_MASK] = pcm[pos];
        pos++;
    }
    __atomic_store_n(&s_wr_idx, static_cast<uint32_t>(pos), __ATOMIC_RELEASE);

    ramp_duty(0, 128);
    ESP_ERROR_CHECK(gptimer_set_raw_count(timer, 0));
    ESP_ERROR_CHECK(gptimer_start(timer));

    const uint32_t total_sec = static_cast<uint32_t>(len / SONG_SAMPLE_RATE_HZ);
    uint32_t last_log_sec = 0;

    while (pos < len) {
        const uint32_t rd = __atomic_load_n(&s_rd_idx, __ATOMIC_ACQUIRE);
        uint32_t wr = s_wr_idx;
        const uint32_t used = wr - rd;
        uint32_t free_space = (RING_SIZE - 1) - used;

        while (free_space > 0 && pos < len) {
            s_ring[wr & RING_MASK] = pcm[pos++];
            wr++;
            free_space--;
        }
        __atomic_store_n(&s_wr_idx, wr, __ATOMIC_RELEASE);

        const uint32_t cur_sec = static_cast<uint32_t>(pos / SONG_SAMPLE_RATE_HZ);
        if (cur_sec >= last_log_sec + 5) {
            last_log_sec = cur_sec;
            ESP_LOGI(TAG, "Playing [%02lu:%02lu / %02lu:%02lu]",
                     static_cast<unsigned long>(cur_sec / 60),
                     static_cast<unsigned long>(cur_sec % 60),
                     static_cast<unsigned long>(total_sec / 60),
                     static_cast<unsigned long>(total_sec % 60));
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }

    // Wait for ring buffer to drain cleanly
    while (__atomic_load_n(&s_rd_idx, __ATOMIC_ACQUIRE) != s_wr_idx) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    ESP_ERROR_CHECK(gptimer_stop(timer));
    ramp_duty(128, 0);
}

extern "C" void app_main(void)
{
    const size_t song_len = static_cast<size_t>(SONG_PCM_END - SONG_PCM_START);
    const uint32_t duration_sec = static_cast<uint32_t>(song_len / SONG_SAMPLE_RATE_HZ);

    ESP_LOGI(TAG, "==== FULL-VOLUME SONG PLAYER on GPIO %d ====", static_cast<int>(SPEAKER_GPIO));
    ESP_LOGI(TAG, "Track: LOSER - Tame Impala Spider-Man Brand New Day");
    ESP_LOGI(TAG, "Audio: %u bytes @ %lu Hz (%lu:%02lu), 8-bit full-swing PWM (%lu Hz carrier)",
             static_cast<unsigned>(song_len),
             static_cast<unsigned long>(SONG_SAMPLE_RATE_HZ),
             static_cast<unsigned long>(duration_sec / 60),
             static_cast<unsigned long>(duration_sec % 60),
             static_cast<unsigned long>(PWM_CARRIER_HZ));

    init_pwm_speaker();
    gptimer_handle_t timer = init_audio_timer();

    int play_count = 0;
    while (true) {
        ESP_LOGI(TAG, "Play #%d starting...", ++play_count);
        play_song_once(timer, SONG_PCM_START, song_len);
        ESP_LOGI(TAG, "Song finished. Replaying in 2 s...");
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

#endif // SPEAKER_TEST

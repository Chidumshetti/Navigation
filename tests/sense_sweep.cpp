// ============================================================================
// SENSITIVITY SWEEP FIRMWARE (built in [env:sense-sweep], -DSENSE_SWEEP)
//
// Automatic trial and error on the photodiode input (GPIO 3, 56k load).
// For each ADC sample rate and attenuation it takes REPEATS captures and scores:
//   * FFT tone detection (window 1024 / 2048 / 4096): peak Hz, ripple, SNR
//   * Zero-crossing "0/1" detection with different hysteresis thresholds
//     (the +/- counts a sample must cross to count as a 1 or a 0)
// against the expected beacon frequency TARGET_HZ (+/-10%).
// Machine-readable lines start with "SW," so the PC can parse them.
// ============================================================================
#ifdef SENSE_SWEEP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_timer.h"

static constexpr gpio_num_t PHOTO_GPIO = GPIO_NUM_3;
static constexpr gpio_num_t CLOCK_OUT_GPIO = GPIO_NUM_4;
static constexpr double TARGET_HZ = 8100.0;
static constexpr double TOL = 0.10;
static constexpr int REPEATS = 12;
static constexpr size_t NMAX = 4096;
static constexpr float SNR_MIN_DB = 15.0f;

static const int HYST[] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48};
static constexpr int NH = sizeof(HYST) / sizeof(HYST[0]);
static const size_t FFT_SIZES[] = {1024, 2048, 4096};
static constexpr int NF = 3;

struct Cfg { uint32_t fs; adc_atten_t atten; bool clock_on; const char *atten_name; };
static const Cfg CFGS[] = {
    {20000, ADC_ATTEN_DB_12, true, "12dB"},
    {40000, ADC_ATTEN_DB_12, true, "12dB"},
    {50000, ADC_ATTEN_DB_12, true, "12dB"},
    {50000, ADC_ATTEN_DB_2_5, true, "2.5dB"},
    {50000, ADC_ATTEN_DB_12, false, "12dB"},  // 10 kHz clock OFF
};
static constexpr int AVG_MAX = 16;          // average up to 16 power spectra (Welch)
static const int AVG_CHECK[] = {1, 2, 4, 8, 16};
static constexpr int NA = 5;
static constexpr int AVG_REPEATS = 6;
static float s_acc[NMAX / 2];

static uint16_t s_raw[NMAX];
static float s_re[NMAX], s_im[NMAX], s_cos[NMAX / 2], s_sin[NMAX / 2], s_hp[NMAX];
static adc_continuous_data_t s_frame[256];
static adc_continuous_handle_t s_adc = nullptr;
static adc_channel_t s_chan;
static adc_unit_t s_unit;

static void clock_out(bool on)
{
    static bool inited = false;
    if (!inited) {
        ledc_timer_config_t t = {};
        t.speed_mode = LEDC_LOW_SPEED_MODE; t.duty_resolution = LEDC_TIMER_10_BIT;
        t.timer_num = LEDC_TIMER_0; t.freq_hz = 10000; t.clk_cfg = LEDC_AUTO_CLK;
        ESP_ERROR_CHECK(ledc_timer_config(&t));
        ledc_channel_config_t c = {};
        c.gpio_num = CLOCK_OUT_GPIO; c.speed_mode = LEDC_LOW_SPEED_MODE;
        c.channel = LEDC_CHANNEL_0; c.timer_sel = LEDC_TIMER_0; c.duty = 512;
        ESP_ERROR_CHECK(ledc_channel_config(&c));
        inited = true;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, on ? 512 : 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void adc_start(uint32_t fs, adc_atten_t atten)
{
    if (s_adc) {
        adc_continuous_stop(s_adc);
        adc_continuous_deinit(s_adc);
        s_adc = nullptr;
    }
    ESP_ERROR_CHECK(adc_continuous_io_to_channel(PHOTO_GPIO, &s_unit, &s_chan));
    adc_continuous_handle_cfg_t h = {};
    h.max_store_buf_size = 8192; h.conv_frame_size = 1024; h.flags.flush_pool = 1;
    ESP_ERROR_CHECK(adc_continuous_new_handle(&h, &s_adc));
    adc_digi_pattern_config_t p = {};
    p.atten = atten; p.channel = s_chan; p.unit = s_unit; p.bit_width = ADC_BITWIDTH_12;
    adc_continuous_config_t d = {};
    d.pattern_num = 1; d.adc_pattern = &p; d.sample_freq_hz = fs; d.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    ESP_ERROR_CHECK(adc_continuous_config(s_adc, &d));
    ESP_ERROR_CHECK(adc_continuous_start(s_adc));
}

static void capture(size_t n)
{
    // Discard one buffer of possibly stale samples, then collect a contiguous block
    adc_continuous_flush_pool(s_adc);
    size_t got = 0;
    while (got < n) {
        uint32_t ns = 0;
        if (adc_continuous_read_parse(s_adc, s_frame, 256, &ns, 200) != ESP_OK) continue;
        for (uint32_t i = 0; i < ns && got < n; ++i)
            if (s_frame[i].valid) s_raw[got++] = static_cast<uint16_t>(s_frame[i].raw_data);
    }
}

static float mv_per_count(adc_atten_t atten)
{
    adc_cali_handle_t h = nullptr;
    adc_cali_curve_fitting_config_t c = {};
    c.unit_id = s_unit; c.chan = s_chan; c.atten = atten; c.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_curve_fitting(&c, &h) != ESP_OK) return 0.8f;
    int a = 0, b = 0;
    adc_cali_raw_to_voltage(h, 1000, &a);
    adc_cali_raw_to_voltage(h, 3000, &b);
    adc_cali_delete_scheme_curve_fitting(h);
    return (b - a) / 2000.0f;
}

static void fft(float *re, float *im, size_t n)
{
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t half = len >> 1, step = NMAX / len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < half; ++k) {
                const float wr = s_cos[k * step], wi = -s_sin[k * step];
                const size_t a = i + k, b = a + half;
                const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
            }
    }
}

// FFT tone search on the first n samples. Returns peak Hz, SNR dB, ripple p-p counts.
static void fft_analyze(size_t n, uint32_t fs, double &hz, float &snr, float &pp)
{
    double mean = 0;
    for (size_t i = 0; i < n; ++i) mean += s_raw[i];
    mean /= n;
    for (size_t i = 0; i < n; ++i) {
        // Hann: 0.5 - 0.5 cos(2*pi*i/n); cos table covers 0..pi, use symmetry for pi..2pi
        const size_t idx = i * (NMAX / n);
        const float cs = idx < NMAX / 2 ? s_cos[idx] : -s_cos[idx - NMAX / 2];
        s_re[i] = (s_raw[i] - static_cast<float>(mean)) * (0.5f - 0.5f * cs);
        s_im[i] = 0;
    }
    fft(s_re, s_im, n);
    const double bin = static_cast<double>(fs) / n;
    size_t kmin = static_cast<size_t>(500.0 / bin) + 1;
    size_t kmax = static_cast<size_t>(std::min(20000.0, fs * 0.48) / bin);
    if (kmax > n / 2 - 2) kmax = n / 2 - 2;
    // power into s_hp (scratch), find peak
    size_t kp = kmin;
    for (size_t k = kmin - 1; k <= kmax + 1; ++k) s_hp[k] = s_re[k] * s_re[k] + s_im[k] * s_im[k];
    for (size_t k = kmin; k <= kmax; ++k) if (s_hp[k] > s_hp[kp]) kp = k;
    const size_t nb = kmax - kmin + 1;
    for (size_t k = 0; k < nb; ++k) s_im[k] = s_hp[kmin + k];
    std::nth_element(s_im, s_im + nb / 2, s_im + nb);
    const float med = std::max(s_im[nb / 2], 1e-9f);
    snr = 10.f * log10f(s_hp[kp] / med);
    const float a = sqrtf(s_hp[kp - 1]), b = sqrtf(s_hp[kp]), c = sqrtf(s_hp[kp + 1]);
    const float den = a - 2 * b + c;
    const float dl = fabsf(den) > 1e-12f ? 0.5f * (a - c) / den : 0;
    hz = (kp + dl) * bin;
    pp = 8.f * b / n;
}

// Zero-crossing 0/1 detection: high-pass (fc ~1 kHz), then a sample is "1" above +h and "0" below -h.
static double zc_freq(size_t n, uint32_t fs, int h)
{
    bool hi = s_hp[0] > 0;
    long first = -1, last = -1, edges = 0;
    for (size_t i = 1; i < n; ++i) {
        if (!hi && s_hp[i] >= h) { hi = true; if (first < 0) first = i; last = i; edges++; }
        else if (hi && s_hp[i] <= -h) hi = false;
    }
    if (edges < 4 || last <= first) return 0;
    return (edges - 1) * static_cast<double>(fs) / (last - first);
}

static bool ok(double f) { return fabs(f - TARGET_HZ) <= TARGET_HZ * TOL; }

static double median(double *v, int n)
{
    std::sort(v, v + n);
    return v[n / 2];
}

// Averaged-spectrum test: accumulate |X|^2 of K consecutive 4096-sample Hann FFTs.
static void power_spectrum(uint32_t fs)
{
    double mean = 0;
    for (size_t i = 0; i < NMAX; ++i) mean += s_raw[i];
    mean /= NMAX;
    for (size_t i = 0; i < NMAX; ++i) {
        const float cs = i < NMAX / 2 ? s_cos[i] : -s_cos[i - NMAX / 2];
        s_re[i] = (s_raw[i] - static_cast<float>(mean)) * (0.5f - 0.5f * cs);
        s_im[i] = 0;
    }
    fft(s_re, s_im, NMAX);
    for (size_t k = 0; k < NMAX / 2; ++k) s_acc[k] += s_re[k] * s_re[k] + s_im[k] * s_im[k];
}

static void eval_acc(uint32_t fs, int K, double &hz, float &snr, float &pp)
{
    const double bin = static_cast<double>(fs) / NMAX;
    size_t kmin = static_cast<size_t>(500.0 / bin) + 1;
    size_t kmax = static_cast<size_t>(std::min(20000.0, fs * 0.48) / bin);
    size_t kp = kmin;
    for (size_t k = kmin; k <= kmax; ++k) if (s_acc[k] > s_acc[kp]) kp = k;
    const size_t nb = kmax - kmin + 1;
    for (size_t k = 0; k < nb; ++k) s_im[k] = s_acc[kmin + k];
    std::nth_element(s_im, s_im + nb / 2, s_im + nb);
    snr = 10.f * log10f(s_acc[kp] / std::max(s_im[nb / 2], 1e-9f));
    const float a = sqrtf(s_acc[kp - 1]), b = sqrtf(s_acc[kp]), c = sqrtf(s_acc[kp + 1]);
    const float den = a - 2 * b + c;
    hz = (kp + (fabsf(den) > 1e-12f ? 0.5f * (a - c) / den : 0)) * bin;
    pp = 8.f * sqrtf(s_acc[kp] / K) / NMAX;
}

extern "C" void app_main(void)
{
    for (size_t k = 0; k < NMAX / 2; ++k) {
        s_cos[k] = cosf(6.28318530718f * k / NMAX);
        s_sin[k] = sinf(6.28318530718f * k / NMAX);
    }
    vTaskDelay(pdMS_TO_TICKS(1500));
    printf("\nSW,BEGIN_AVG,target=%.0f\n", TARGET_HZ);
    for (int pass = 1;; ++pass) {
        printf("SW,PASS,%d\n", pass);
        for (const Cfg &cfg : CFGS) {
            clock_out(cfg.clock_on);
            adc_start(cfg.fs, cfg.atten);
            vTaskDelay(pdMS_TO_TICKS(50));
            for (int rep = 0; rep < AVG_REPEATS; ++rep) {
                for (size_t k = 0; k < NMAX / 2; ++k) s_acc[k] = 0;
                int ci = 0;
                const int64_t t0 = esp_timer_get_time();
                for (int K = 1; K <= AVG_MAX; ++K) {
                    capture(NMAX);
                    power_spectrum(cfg.fs);
                    if (ci < NA && K == AVG_CHECK[ci]) {
                        double hz; float snr, pp;
                        eval_acc(cfg.fs, K, hz, snr, pp);
                        printf("SW,AVG,fs=%lu,atten=%s,clock=%s,rep=%d,K=%d,ms=%lld,hz=%.1f,snr=%.1f,pp=%.2f\n",
                               (unsigned long)cfg.fs, cfg.atten_name, cfg.clock_on ? "on" : "off", rep, K,
                               (long long)((esp_timer_get_time() - t0) / 1000), hz, snr, pp);
                        ci++;
                    }
                }
                fflush(stdout);
            }
        }
        printf("SW,PASS_END,%d\n", pass);
    }
}

#endif // SENSE_SWEEP

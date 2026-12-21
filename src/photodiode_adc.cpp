#include "photodiode_adc.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "project_config.h"

static const char *TAG = "LIGHT_ROOM_SYS";

static adc_continuous_handle_t s_adc_handle = nullptr;
static adc_unit_t s_adc_unit = ADC_UNIT_1;
static adc_channel_t s_adc_chan = ADC_CHANNEL_3;
static adc_cali_handle_t s_cali_handle = nullptr;
static bool s_adc_running = false;

static uint16_t s_raw_samples[CAPTURE_SAMPLES];
static float s_fft_re[FFT_N];
static float s_fft_im[FFT_N];
static float s_window[FFT_N];
static float s_cos_tab[FFT_N / 2];
static float s_sin_tab[FFT_N / 2];
static float s_power[FFT_N / 2];
static adc_continuous_data_t s_parsed_frame[ADC_FRAME_BYTES / SOC_ADC_DIGI_RESULT_BYTES];

void photodiode_adc_stop()
{
    if (!s_adc_running) {
        return;
    }
    esp_err_t err = adc_continuous_stop(s_adc_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ADC stop failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_ERROR_CHECK(adc_continuous_flush_pool(s_adc_handle));
    s_adc_running = false;
}

void photodiode_adc_start()
{
    if (s_adc_running) {
        return;
    }
    esp_err_t err = adc_continuous_start(s_adc_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ADC start failed: %s", esp_err_to_name(err));
        return;
    }
    s_adc_running = true;
}

bool photodiode_adc_is_running()
{
    return s_adc_running;
}

void init_photodiode_adc()
{
    ESP_ERROR_CHECK(adc_continuous_io_to_channel(PHOTO_GPIO, &s_adc_unit, &s_adc_chan));

    adc_continuous_handle_cfg_t handle_cfg = {};
    handle_cfg.max_store_buf_size = ADC_STORE_BUF_BYTES;
    handle_cfg.conv_frame_size = ADC_FRAME_BYTES;
    handle_cfg.flags.flush_pool = 1;
    ESP_ERROR_CHECK(adc_continuous_new_handle(&handle_cfg, &s_adc_handle));

    adc_digi_pattern_config_t pattern = {};
    pattern.atten = ADC_ATTEN_DB_12;
    pattern.channel = static_cast<uint8_t>(s_adc_chan);
    pattern.unit = static_cast<uint8_t>(s_adc_unit);
    pattern.bit_width = ADC_BITWIDTH_12;

    adc_continuous_config_t dig_cfg = {};
    dig_cfg.pattern_num = 1;
    dig_cfg.adc_pattern = &pattern;
    dig_cfg.sample_freq_hz = ADC_SAMPLE_FREQ_HZ;
    dig_cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    ESP_ERROR_CHECK(adc_continuous_config(s_adc_handle, &dig_cfg));

    ESP_ERROR_CHECK(adc_continuous_start(s_adc_handle));
    s_adc_running = true;

    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = s_adc_unit;
    cali_cfg.chan = s_adc_chan;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali_handle) != ESP_OK) {
        s_cali_handle = nullptr;
        ESP_LOGW(TAG, "ADC calibration unavailable, using approximate mV");
    }
}

static int raw_to_mv(int raw)
{
    int mv = 0;
    if (s_cali_handle != nullptr &&
        adc_cali_raw_to_voltage(s_cali_handle, raw, &mv) == ESP_OK) {
        return mv;
    }
    return (raw * 3100) / 4095;
}

void log_light_level(const OpticalResult &r)
{
    const int32_t raw_avg = r.raw_avg;
    const int mv = raw_to_mv(raw_avg);
    const float photo_ua = static_cast<float>(mv) / 56.0f;
    const float ripple_ua = r.amp_pp_counts * 0.8f / 56.0f;
    ESP_LOGI(TAG, "Light: raw %4ld | %4d mV | ~%.1f uA DC | noise p-p %ld | "
                  "PEAK %.1f Hz, ripple %.1f counts (~%.3f uA p-p), SNR %.1f dB %s",
             static_cast<long>(raw_avg), mv, photo_ua, static_cast<long>(r.time_pp),
             r.peak_hz, r.amp_pp_counts, ripple_ua, r.snr_db,
             (r.snr_db >= MIN_SNR_DB) ? "<- SIGNAL" : "(noise only)");

    if (mv >= STUCK_HIGH_MV) {
        ESP_LOGW(TAG, "  -> GPIO %d is ~%d mV. If this does NOT drop when you cover the sensor, "
                      "the photodiode is BACKWARDS (forward-biased). Flip it: short leg/cathode to 3.3V.",
                 static_cast<int>(PHOTO_GPIO), mv);
    } else if (mv <= DARK_MV) {
        ESP_LOGW(TAG, "  -> GPIO %d is ~0 V. Shine a torch/sunlight on it. If still 0: check the wire "
                      "from the diode/resistor junction to GPIO %d, or it may be an IR-only (black) photodiode.",
                 static_cast<int>(PHOTO_GPIO), static_cast<int>(PHOTO_GPIO));
    }
}

static bool capture_samples(size_t count)
{
    size_t collected = 0;
    const uint32_t max_frame_samples = sizeof(s_parsed_frame) / sizeof(s_parsed_frame[0]);

    while (collected < count) {
        uint32_t num_samples = 0;
        const esp_err_t err = adc_continuous_read_parse(
            s_adc_handle, s_parsed_frame, max_frame_samples, &num_samples, 100);
        if (err == ESP_ERR_TIMEOUT) {
            continue;
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "ADC read error: %s", esp_err_to_name(err));
            return false;
        }

        for (uint32_t i = 0; i < num_samples && collected < count; ++i) {
            if (s_parsed_frame[i].valid && s_parsed_frame[i].channel == s_adc_chan) {
                s_raw_samples[collected++] = static_cast<uint16_t>(s_parsed_frame[i].raw_data);
            }
        }
    }
    return true;
}

void init_fft_tables()
{
    constexpr float TWO_PI = 6.28318530718f;
    for (size_t i = 0; i < FFT_N; ++i) {
        s_window[i] = 0.5f - 0.5f * cosf(TWO_PI * static_cast<float>(i) /
                                                static_cast<float>(FFT_N - 1));
    }
    for (size_t k = 0; k < FFT_N / 2; ++k) {
        s_cos_tab[k] = cosf(TWO_PI * static_cast<float>(k) / static_cast<float>(FFT_N));
        s_sin_tab[k] = sinf(TWO_PI * static_cast<float>(k) / static_cast<float>(FFT_N));
    }
}

static void fft_inplace(float *re, float *im)
{
    for (size_t i = 1, j = 0; i < FFT_N; ++i) {
        size_t bit = FFT_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (size_t len = 2; len <= FFT_N; len <<= 1) {
        const size_t half = len >> 1;
        const size_t step = FFT_N / len;
        for (size_t i = 0; i < FFT_N; i += len) {
            for (size_t k = 0; k < half; ++k) {
                const float wr = s_cos_tab[k * step];
                const float wi = -s_sin_tab[k * step];
                const size_t a = i + k;
                const size_t b = a + half;
                const float tr = re[b] * wr - im[b] * wi;
                const float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
        }
    }
}

bool measure_optical_frequency(OpticalResult &r)
{
    r = OpticalResult{};
    int64_t raw_sum = 0;
    int32_t mn = INT32_MAX, mx = INT32_MIN;
    for (size_t k = 0; k < FFT_N / 2; ++k) s_power[k] = 0.0f;

    for (int average = 0; average < FFT_AVERAGE_COUNT; ++average) {
        if (!capture_samples(CAPTURE_SAMPLES)) {
            return false;
        }

        int64_t block_sum = 0;
        for (size_t i = 0; i < FFT_N; ++i) {
            const int32_t v = s_raw_samples[i];
            block_sum += v;
            raw_sum += v;
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }

        const float mean = static_cast<float>(block_sum) / static_cast<float>(FFT_N);
        for (size_t i = 0; i < FFT_N; ++i) {
            s_fft_re[i] = (static_cast<float>(s_raw_samples[i]) - mean) * s_window[i];
            s_fft_im[i] = 0.0f;
        }

        fft_inplace(s_fft_re, s_fft_im);

        for (size_t k = 0; k < FFT_N / 2; ++k) {
            s_power[k] += s_fft_re[k] * s_fft_re[k] + s_fft_im[k] * s_fft_im[k];
        }
    }

    const int64_t total_samples =
        static_cast<int64_t>(FFT_N) * static_cast<int64_t>(FFT_AVERAGE_COUNT);
    r.raw_avg = static_cast<int32_t>(raw_sum / total_samples);
    r.time_pp = mx - mn;

    const double bin_hz = static_cast<double>(ADC_SAMPLE_FREQ_HZ) /
                          static_cast<double>(FFT_N);
    const size_t kmin = static_cast<size_t>(MIN_BEACON_FREQ_HZ / bin_hz) + 1;
    size_t kmax = static_cast<size_t>(MAX_BEACON_FREQ_HZ / bin_hz);
    if (kmax > FFT_N / 2 - 2) kmax = FFT_N / 2 - 2;

    size_t kpk = kmin;
    for (size_t k = kmin; k <= kmax; ++k) {
        if (s_power[k] > s_power[kpk]) kpk = k;
    }

    const size_t nb = kmax - kmin + 1;
    for (size_t k = 0; k < nb; ++k) s_fft_im[k] = s_power[kmin + k];
    std::nth_element(s_fft_im, s_fft_im + nb / 2, s_fft_im + nb);
    const float noise_med = s_fft_im[nb / 2] > 1e-9f ? s_fft_im[nb / 2] : 1e-9f;
    r.snr_db = 10.0f * log10f(s_power[kpk] / noise_med);

    const float a = sqrtf(s_power[kpk - 1]);
    const float b = sqrtf(s_power[kpk]);
    const float c = sqrtf(s_power[kpk + 1]);
    const float denom = a - 2.0f * b + c;
    const float delta = (fabsf(denom) > 1e-12f) ? 0.5f * (a - c) / denom : 0.0f;
    r.peak_hz = (static_cast<double>(kpk) + delta) * bin_hz;
    r.amp_pp_counts =
        8.0f * sqrtf(s_power[kpk] / static_cast<float>(FFT_AVERAGE_COUNT)) /
        static_cast<float>(FFT_N);

    return r.snr_db >= MIN_SNR_DB;
}

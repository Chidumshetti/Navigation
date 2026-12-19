#pragma once

#include <cstdint>

struct OpticalResult {
    double peak_hz = 0.0;
    float amp_pp_counts = 0;
    float snr_db = 0;
    int32_t raw_avg = 0;
    int32_t time_pp = 0;
};

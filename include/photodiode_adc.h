#pragma once

#include <cstddef>
#include "optical_result.h"

void init_photodiode_adc();
void init_fft_tables();
bool measure_optical_frequency(OpticalResult &result);
void log_light_level(const OpticalResult &result);
void photodiode_adc_stop();
void photodiode_adc_start();
bool photodiode_adc_is_running();

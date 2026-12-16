#ifndef FFT_CALC_H
#define FFT_CALC_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    float fundamental_freq;
    float thd_percent;
} power_quality_t;

// Acepta float para el sample_rate en lugar de int
power_quality_t fft_analyze(uint16_t *data, size_t length, float sample_rate, float calibration_factor);

#endif
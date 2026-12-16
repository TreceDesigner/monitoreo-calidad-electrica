#include "fft_calc.h"
#include <math.h>
#include <stdlib.h>
#include <stdbool.h>

#define PI 3.14159265358979323846f

// Reservado estático (Justificado por ejecución secuencial en una sola tarea de FreeRTOS)
static float vReal[4096];
static float vImag[4096];

// Tabla precalculada para ahorrar 4096 cálculos de cosf() por ciclo
static float hann_window[4096];
static bool window_init = false;

// --- FUNCIÓN FFT_COMPUTE INTEGRADA Y OPTIMIZADA ---
void fft_compute(float *vR, float *vI, size_t n) {
    size_t j = 0;
    for (size_t i = 0; i < (n - 1); i++) {
        if (i < j) {
            float tempReal = vR[j];
            float tempImag = vI[j];
            vR[j] = vR[i];
            vI[j] = vI[i];
            vR[i] = tempReal;
            vI[i] = tempImag;
        }
        size_t k = n >> 1;
        while (k <= j) {
            j -= k;
            k >>= 1;
        }
        j += k;
    }

    for (size_t step = 1; step < n; step <<= 1) {
        size_t jump = step << 1;
        float step_d = (float)step;
        float theta = -PI / step_d;
        
        // Uso de sinf() y cosf() para forzar precisión simple y ahorrar CPU
        float wtemp = sinf(0.5f * theta);
        float wpr = -2.0f * wtemp * wtemp; 
        float wpi = sinf(theta);
        float wr = 1.0f;
        float wi = 0.0f;

        for (size_t m = 0; m < step; m++) {
            for (size_t i = m; i < n; i += jump) {
                j = i + step;
                float tReal = wr * vR[j] - wi * vI[j];
                float tImag = wr * vI[j] + wi * vR[j];
                vR[j] = vR[i] - tReal;
                vI[j] = vI[i] - tImag;
                vR[i] += tReal;
                vI[i] += tImag;
            }
            wtemp = wr;
            wr = wr * wpr - wi * wpi + wr;
            wi = wi * wpr + wtemp * wpi + wi;
        }
    }
}


power_quality_t fft_analyze(uint16_t *data, size_t length, float sample_rate, float calibration_factor) {
    // Supresión del warning de variable sin usar (se anula en la relación THD)
    (void)calibration_factor; 
    
    power_quality_t result = {0};
    if (length != 4096) return result; 
    float resolution = sample_rate / (float)length;

    // Inicialización de la ventana de Hann solo la primera vez que se ejecuta
    if (!window_init) {
        for (size_t i = 0; i < 4096; i++) {
            hann_window[i] = 0.5f * (1.0f - cosf(2.0f * PI * (float)i / 4095.0f));
        }
        window_init = true;
    }

    float mean = 0.0f;
    for (size_t i = 0; i < length; i++) {
        mean += (float)data[i];
    }
    mean /= (float)length;

    // Aplicación de Ventana usando la tabla precalculada (Mejora de rendimiento)
    for (size_t i = 0; i < length; i++) {
        vReal[i] = ((float)data[i] - mean) * hann_window[i]; 
        vImag[i] = 0.0f;
    }

    fft_compute(vReal, vImag, length); 

    for (size_t i = 0; i < length / 2; i++) {
        vReal[i] = sqrtf(vReal[i] * vReal[i] + vImag[i] * vImag[i]); 
    }

    size_t min_bin = (size_t)(40.0f / resolution);
    size_t max_bin = (size_t)(80.0f / resolution);
    
    float max_magnitude = 0.0f;
    size_t fundamental_index = min_bin;

    for (size_t i = min_bin; i <= max_bin; i++) {
        if (vReal[i] > max_magnitude) {
            max_magnitude = vReal[i];
            fundamental_index = i;
        }
    }

    // Interpolación Parabólica para Frecuencia y Magnitud Real
    if (fundamental_index > 0 && fundamental_index < (length / 2) - 1) {
        float y1 = vReal[fundamental_index - 1];
        float y2 = vReal[fundamental_index];
        float y3 = vReal[fundamental_index + 1];
        
        float den = y1 - 2.0f * y2 + y3;
        float p = (den != 0.0f) ? 0.5f * (y1 - y3) / den : 0.0f;
        
        if (p > 0.5f) p = 0.5f;
        if (p < -0.5f) p = -0.5f;
        
        result.fundamental_freq = ((float)fundamental_index + p) * resolution;
        
        // Corrección de Magnitud: Se calcula el valor exacto del vértice de la parábola
        max_magnitude = y2 - 0.25f * (y1 - y3) * p; 
    } else {
        result.fundamental_freq = (float)fundamental_index * resolution;
    }

    float sum_harmonics_sq = 0.0f;
    for (int h = 2; h <= 15; h++) {
        float expected_bin = (float)h * result.fundamental_freq / resolution;
        int center_bin = (int)roundf(expected_bin); 
        
        float max_harm_mag = 0.0f;
        for (int j = center_bin - 2; j <= center_bin + 2; j++) {
            // Corrección warning: comparador typecast explícito
            if (j > 0 && (size_t)j < length / 2) { 
                if (vReal[j] > max_harm_mag) {
                    max_harm_mag = vReal[j];
                }
            }
        }
        sum_harmonics_sq += (max_harm_mag * max_harm_mag);
    }

    float min_signal_threshold = 20.0f * (float)length / 4.0f; 
    if (max_magnitude > min_signal_threshold) {
        result.thd_percent = (sqrtf(sum_harmonics_sq) / max_magnitude) * 100.0f;
    } else {
        result.thd_percent = 0.0f;
    }

    return result;
}
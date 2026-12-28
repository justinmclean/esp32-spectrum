// Power spectrum of a snapshot, with ESP-SDR's Q15 FFT, DC removal and power maths.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SPECTRUM_BINS     512u
#define SPECTRUM_MAX_BINS 2048u

// Power of one windowed FFT of SPECTRUM_BINS samples, lowest frequency first (the tuned
// frequency is bin SPECTRUM_BINS / 2). Set restart after a retune: it resets the DC tracker.
void spectrum_power(const uint32_t *samples, bool restart, uint32_t power[SPECTRUM_BINS]);

// The same with n samples and bins: 512, 1024 or 2048. Changing n also resets the DC tracker.
void spectrum_power_n(const uint32_t *samples, unsigned n, bool restart, uint32_t *power);

// Mean power to dB relative to a full-scale tone.
float spectrum_dbfs(float power);

#ifdef __cplusplus
}
#endif

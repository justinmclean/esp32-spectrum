#include "spectrum.h"
#include <math.h>
#include "receiver.h"
#include "spectrum_dc.h"
#include "spectrum_fft.h"
#include "spectrum_math.h"

#define N SPECTRUM_MAX_BINS

unsigned spectrum_dc_mode = 1;   // the slow DC tracker, ESP-SDR's default

static int16_t data[2 * N], window[N], twiddles[N];
static unsigned size, half_bits;   // the FFT size the tables are for, and log2(size / 2)

static unsigned reverse(unsigned v, unsigned bits) {
    unsigned r = 0;
    while (bits--) {
        r = r << 1 | (v & 1);
        v >>= 1;
    }
    return r;
}

static void setup(unsigned n) {
    size = n;
    for (half_bits = 0; 2u << half_bits < n; half_bits++) {}
    for (unsigned j = 0; j < n; j++) window[j] = lrintf(16383.5f * (1 - cosf(2 * (float)M_PI * j / n)));
    // Bit-reversed, the order ESP-DSP's table has and spectrum_fft_poll() expects.
    for (unsigned j = 0; j < n / 2; j++) {
        float a = 2 * (float)M_PI * reverse(j, half_bits) / n;
        twiddles[2 * j] = lrintf(32767 * cosf(a));
        twiddles[2 * j + 1] = lrintf(32767 * sinf(a));
    }
}

static void no_poll(void *context) { (void)context; }

void spectrum_power_n(const uint32_t *samples, unsigned n, bool restart, uint32_t *power) {
    static spectrum_dc_t dc;
    if (n != 512 && n != 1024 && n != 2048) return;
    if (n != size) {
        setup(n);
        restart = true;
    }
    if (restart) dc.ready = false;
    for (unsigned j = 0; j < n; j++) {
        data[2 * j] = spectrum_sat16((receiver_i(samples[j]) * window[j]) >> 9);
        data[2 * j + 1] = spectrum_sat16((receiver_q(samples[j]) * window[j]) >> 9);
    }
    spectrum_fft_poll(data, n, twiddles, no_poll, 0);
    spectrum_dc_apply(&dc, data, n);
    for (unsigned j = 0; j < n; j++) {
        unsigned bin = reverse(j, half_bits + 1);
        power[bin ^ (n / 2)] = spectrum_complex_power(data[2 * j], data[2 * j + 1]);
    }
}

void spectrum_power(const uint32_t *samples, bool restart, uint32_t power[SPECTRUM_BINS]) {
    spectrum_power_n(samples, SPECTRUM_BINS, restart, power);
}

float spectrum_dbfs(float power) {
    // A full-scale tone comes out of the Hann window at half amplitude.
    return 10 * log10f(power > 0.1f ? power : 0.1f) - 20 * log10f(16383.5f);
}

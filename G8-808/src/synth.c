// synth source


#include "../synth.h"

#define FREQ_TO_INC(hz)     ((uint32_t)(hz) * (uint32_t)(4294967296.0 / SAMPLE_RATE_HZ))

#define AMP_NORMAL          42000
#define AMP_ACCENT          65535
#define AMP_OFF             256
#define CLAP_GAP            160

static const int16_t sineTable[256] = {
    0,    50,   100,   151,   201,   251,   300,   350,   399,   449,   497,   546,   594,   642,   690,   737,
      783,   830,   875,   920,   965,  1009,  1052,  1095,  1137,  1179,  1219,  1259,  1299,  1337,  1375,  1411,
     1447,  1483,  1517,  1550,  1582,  1614,  1644,  1674,  1702,  1729,  1756,  1781,  1805,  1828,  1850,  1871,
     1891,  1910,  1927,  1944,  1959,  1973,  1986,  1997,  2008,  2017,  2025,  2032,  2037,  2041,  2045,  2046,
     2047,  2046,  2045,  2041,  2037,  2032,  2025,  2017,  2008,  1997,  1986,  1973,  1959,  1944,  1927,  1910,
     1891,  1871,  1850,  1828,  1805,  1781,  1756,  1729,  1702,  1674,  1644,  1614,  1582,  1550,  1517,  1483,
     1447,  1411,  1375,  1337,  1299,  1259,  1219,  1179,  1137,  1095,  1052,  1009,   965,   920,   875,   830,
      783,   737,   690,   642,   594,   546,   497,   449,   399,   350,   300,   251,   201,   151,   100,    50,
        0,   -50,  -100,  -151,  -201,  -251,  -300,  -350,  -399,  -449,  -497,  -546,  -594,  -642,  -690,  -737,
     -783,  -830,  -875,  -920,  -965, -1009, -1052, -1095, -1137, -1179, -1219, -1259, -1299, -1337, -1375, -1411,
    -1447, -1483, -1517, -1550, -1582, -1614, -1644, -1674, -1702, -1729, -1756, -1781, -1805, -1828, -1850, -1871,
    -1891, -1910, -1927, -1944, -1959, -1973, -1986, -1997, -2008, -2017, -2025, -2032, -2037, -2041, -2045, -2046,
    -2047, -2046, -2045, -2041, -2037, -2032, -2025, -2017, -2008, -1997, -1986, -1973, -1959, -1944, -1927, -1910,
    -1891, -1871, -1850, -1828, -1805, -1781, -1756, -1729, -1702, -1674, -1644, -1614, -1582, -1550, -1517, -1483,
    -1447, -1411, -1375, -1337, -1299, -1259, -1219, -1179, -1137, -1095, -1052, -1009,  -965,  -920,  -875,  -830,
     -783,  -737,  -690,  -642,  -594,  -546,  -497,  -449,  -399,  -350,  -300,  -251,  -201,  -151,  -100,   -50
};

static Voice voices[NUM_TRACKS];
static uint32_t noise = 0x12345678;

static int32_t Noise(void) {
    uint32_t x = noise;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    noise = x;
    return (int32_t)(x >> 20) - 2048;
}

void Synth_Init(void) {
    for (uint8_t i = 0; i < NUM_TRACKS; i++) voices[i].active = false;
}

void Synth_Trigger(uint8_t track, bool accent) {
    if (track >= NUM_TRACKS) return;
    Voice *v = &voices[track];

    v->phase = 0;
    v->phaseBase = 0;
    v->phaseSweep = 0;
    v->pitchShift = 9;
    v->amp = 0;
    v->ampShift = 10;
    v->noiseAmp = 0;
    v->noiseShift = 10;
    v->highPass = false;
    v->lowState = 0;
    v->burstsLeft = 0;
    v->burstTimer = 0;

    switch (track) {
        case TRACK_KICK:
            // sine wave starting at 170 Hz and falls to 50 Hz
            v->phaseBase = FREQ_TO_INC(30);
            v->phaseSweep = FREQ_TO_INC(120);
            v->pitchShift = 9;
            v->amp = 65600;
            v->ampShift = 12;
            break;

        // add other drum sounds here
        case TRACK_SNARE:       // short 180 Hz body + longer noise "rattle"
            v->phaseBase = FREQ_TO_INC(180);
            v->phaseSweep = FREQ_TO_INC(60);
            v->pitchShift = 8;
            v->amp = 20000;
            v->ampShift = 9;
            v->noiseAmp = 20000;
            v->noiseShift = 10;
            break;

        case TRACK_CHAT:
            v->noiseAmp = 18000;
            v->noiseShift = 8;
            v->highPass = true;
            voices[TRACK_OHAT].active = false;
            break;

        case TRACK_OHAT:
            v->noiseAmp = 16000;
            v->noiseShift = 11;
            v->highPass = true;
            break;

        case TRACK_CLAP:
            v->noiseAmp = 26000;
            v->noiseShift = 7;
            v->highPass = true;
            v->burstsLeft = 2;
            v->burstTimer = CLAP_GAP;
            break;

        case TRACK_TOM: 
            v->phaseBase = FREQ_TO_INC(110);
            v->phaseSweep = FREQ_TO_INC(80);
            v->pitchShift = 9;
            v->amp = 36000;
            v->ampShift = 10;
            break;

        default:
            return;
    }

    v->amp = accent ? AMP_ACCENT : AMP_NORMAL;
    v->active = true;
}

static int32_t Voice_Next(Voice *v) {
    int32_t out = 0;

    if (v->amp >= AMP_OFF) {
        v->phase      += v->phaseBase + v->phaseSweep;
        v->phaseSweep -= v->phaseSweep >> v->pitchShift;
        v->amp        -= (v->amp >> v->ampShift) + 1;
        out += ((int32_t)sineTable[v->phase >> 24] * (int32_t)(v->amp >> 4)) >> 12;
    }

    if (v->burstsLeft && --v->burstTimer == 0) {
        v->noiseAmp = 26000;
        v->burstTimer = CLAP_GAP;
        if (--v->burstsLeft == 0) v->noiseShift = 10;
    }

    if (v->noiseAmp >= AMP_OFF) {
        int32_t n = Noise();
        if (v->highPass) {                
            v->lowState += (n - v->lowState) >> 2;
            n -= v->lowState;
        }
        v->noiseAmp -= (v->noiseAmp >> v->noiseShift) + 1;
        out += (n * (int32_t)(v->noiseAmp >> 4)) >> 12;
    }

    if (v->amp < AMP_OFF && v->noiseAmp < AMP_OFF && v->burstsLeft == 0) {
        v->active = false;
    }

    return out;
}

int32_t Synth_Next(void) {
    int32_t mix = 0;
    for (int i = 0; i < NUM_TRACKS; i++) if (voices[i].active) mix += Voice_Next(&voices[i]);
    return mix;
}

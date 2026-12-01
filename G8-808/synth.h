// G8-808 drum synthesis sounds using integer math

#ifndef SYNTH_H_
#define SYNTH_H_

#include <stdint.h>
#include <stdbool.h>

#define NUM_TRACKS      6
#define SAMPLE_RATE_HZ      16000


enum {
    TRACK_KICK = 0,
    TRACK_SNARE,        // Milestone 2
    TRACK_CHAT,         // closed hi-hat (Milestone 2)
    TRACK_OHAT,         // open hi-hat   (Milestone 2)
    TRACK_CLAP,         // Milestone 2
    TRACK_TOM           // Milestone 2
};

// Voice: control parameters used to synthesize a 'drum' sound from sine wave
typedef struct {
    bool active;
    uint8_t track;

    // tone
    uint32_t phase;         // position in sine table
    uint32_t phaseBase;     // phase step per sample for the final pitch
    uint32_t phaseSweep;    // extra pitch that dies away quickly
    uint8_t pitchShift;     // how fast the pitch falls
    uint32_t amp;           // tone loudness
    uint8_t ampShift;       // how fast the tone fades away

    //noise 
    uint32_t noiseAmp;      // noise loudness
    uint8_t noiseShift;     // how fast the noise fades
    bool highPass;          // used for hats and claps
    int32_t lowState;       // low-pass state subtracted to make high-pass

    // used for clap 
    uint8_t burstsLeft;
    uint16_t burstTimer;
} Voice;

void Synth_Init(void);
void Synth_Trigger(uint8_t track, bool accent);
int32_t Synth_Next(void);

#endif

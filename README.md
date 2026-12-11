README
 · MD
# G8-808: Real-Time Drum Machine
 
A 16-step, 6-track drum machine inspired by the Roland TR-808. It runs on a TM4C123 LaunchPad with the Multimod board, on **G8RTOS**, a small preemptive real-time OS I wrote during EEL 4745C (Microprocessor Applications II) at the University of Florida.
 
You build a beat on the LCD grid with the joystick and buttons while it keeps looping. Every drum sound is synthesized sample by sample at 16 kHz, with no recorded samples. Tilting the board sweeps a low-pass filter across the whole mix.
 
[![G8-808 overview and demo](https://img.youtube.com/vi/Hf51OQS8z0M/maxresdefault.jpg)](https://youtu.be/Hf51OQS8z0M)
 
▶ **[Watch the overview and demo on YouTube](https://youtu.be/Hf51OQS8z0M)**
 
## Features
 
- **16-step × 6-track sequencer:** kick, snare, closed hi-hat, open hi-hat, clap and tom
- **Real-time synthesis:** sine oscillators with pitch sweeps, xorshift noise, high-pass filtering and exponential decay envelopes, all in fixed-point integer math
- **Live editing:** move the cursor, toggle steps and add accents while the pattern is playing
- **Per-step accents:** accented hits play louder
- **Tempo:** adjustable from 60 to 250 BPM
- **Tilt filter:** the BMI160 accelerometer drives a 2-pole low-pass filter on the master output
- **Deadline monitoring:** an underrun (XRUN) counter on screen shows whether the audio deadline was ever missed
 
## Hardware
 
| Part | Interface | Role |
|---|---|---|
| TM4C123GH6PM LaunchPad | — | 80 MHz Cortex-M4F |
| Multimod 12-bit DAC + amplifier | SSI2 | Audio output (3.5 mm jack) |
| Timer1A | interrupt | 16 kHz sample clock |
| ST7789 240×320 LCD | SPI | Step grid, playhead and status |
| Joystick | ADC0 | Cursor movement and tempo |
| PCA9555 buttons SW1–SW4 | I2C + GPIOE interrupt | Editing and transport |
| BMI160 IMU | I2C | Tilt → filter cutoff |
 
> Note: some earbuds with TRRS plugs stay silent on the audio jack. If you hear nothing, try a speaker or regular headphones.
 
## Controls
 
| Input | Action |
|---|---|
| Joystick | Move the cursor across the grid (hold to repeat) |
| SW1 | Toggle a step on or off (previews the drum while stopped) |
| SW2 | Toggle an accent on the step |
| SW3 | Play / stop |
| SW4 held + joystick up/down | Raise or lower the tempo by 5 BPM |
| SW4 tap | Cycle the built-in demo kick patterns |
| Tilt the board | Close the low-pass filter (level = fully open) |
 
## Architecture
 
Audio is the only hard deadline, so it is isolated. A small timer ISR plays samples out of a ping-pong buffer. The highest-priority thread refills that buffer, and everything slower (LCD drawing, I2C reads, input handling) runs below it and communicates through FIFOs.
 
```mermaid
flowchart LR
    BISR[Button ISR] -- sem_Buttons --> RB[Read_Buttons]
    JOY[Update_Cursor<br/>periodic 20 ms] -- JOYSTICK_FIFO --> CT[Cursor_Thread]
    RB -- EDIT_FIFO --> ED[Edit_Thread<br/>owns pattern / BPM]
    CT -- EDIT_FIFO --> ED
    TILT[Tilt_Thread] -- filterTarget --> MIX
    ED -- pattern --> MIX[Mix_Thread<br/>prio 1]
    MIX --> BUF[(audioBuf 2×64)]
    BUF --> ISR[Sample_Handler<br/>Timer1A 16 kHz] --> DAC[DAC]
    ISR -- sem_Mix --> MIX
    MIX -- UI_FIFO --> UI[UI_Thread]
    ED -- UI_FIFO --> UI
    CT -- UI_FIFO --> UI
    UI --> LCD[ST7789 LCD]
```
 
### Threads and events
 
| Name | Type · priority | Job |
|---|---|---|
| `Sample_Handler` | Timer1A ISR · 1 | Writes one sample to the DAC; signals `sem_Mix` when a buffer half empties |
| `Mix_Thread` | thread · 1 | Advances the step clock, triggers voices, mixes and filters 64-sample blocks |
| `UI_Thread` | thread · 3 | Redraws only the cells, playhead and status that changed |
| `Button_Handler` | GPIOE ISR · 4 | Signals `sem_Buttons` (no I2C inside the ISR) |
| `Read_Buttons` | thread · 5 | Reads SW1–SW4 over I2C and posts edits |
| `Cursor_Thread` | thread · 5 | Turns joystick samples into cursor moves, or tempo changes while SW4 is held |
| `Edit_Thread` | thread · 5 | Applies every edit to the pattern and previews drums |
| `Tilt_Thread` | thread · 6 | Reads the BMI160 and sets the filter cutoff target |
| `Update_Cursor` | periodic · 20 ms | Samples the joystick into `JOYSTICK_FIFO` |
| `Idle_Thread` | thread · 255 | Always runnable |
 
Lower numbers mean higher priority.
 
### Semaphores and FIFOs
 
| Name | Purpose |
|---|---|
| `sem_Mix` | Counting semaphore, one signal per free buffer half |
| `sem_Buttons` | Button interrupt wakes `Read_Buttons` |
| `sem_I2CA` | Buttons and the BMI160 share I2C bus A |
| `sem_SPIA` | LCD bus access |
| `sem_UART` | Debug output |
| `JOYSTICK_FIFO` | Packed X/Y joystick samples → `Cursor_Thread` |
| `EDIT_FIFO` | `type << 16 \| value` edit messages → `Edit_Thread` |
| `UI_FIFO` | `type << 8 \| value` redraw messages → `UI_Thread` |
 
Each piece of shared state has exactly one writer. Only `Edit_Thread` changes the pattern, and only `Tilt_Thread` sets the filter target, so no locks are needed around them.
 
### Data structures
 
```c
uint16_t audioBuf[2][64];          // ping-pong buffer: ISR plays one half, Mix_Thread fills the other
 
typedef struct {
    uint16_t steps[NUM_TRACKS];    // bit n = step n is on
    uint16_t accent[NUM_TRACKS];   // bit n = step n is accented
} Pattern;                         // a whole beat in 24 bytes
 
typedef struct {
    volatile bool playing;
    volatile uint16_t bpm;
    uint32_t sampleCount;          // step clock counts samples, not ms
    uint8_t step;
} Sequencer;
 
typedef struct {                   // live state of one drum (one per track)
    bool active;
    uint32_t phase, phaseBase, phaseSweep;   // sine oscillator + pitch drop
    uint32_t amp, noiseAmp;                  // tone and noise levels
    uint8_t ampShift, noiseShift;            // decay rates
    bool highPass; int32_t lowState;         // high-passed noise for hats/clap
    uint8_t burstsLeft; uint16_t burstTimer; // clap bursts
    /* ... */
} Voice;
```
 
### Timing
 
- **Sample rate:** 16 kHz, one sample every 62.5 µs
- **Buffering:** 64-sample halves give `Mix_Thread` 4 ms to render each block
- **Step length:** each step lasts `16000 × 15 / BPM` samples, so the tempo is locked to the audio clock and cannot drift with scheduling
 
### Synthesis
 
| Drum | Recipe |
|---|---|
| Kick | Sine with a fast pitch drop and a long decay |
| Snare | Short tone plus a noise burst |
| Closed / open hi-hat | High-passed noise with a short or long decay (closed chokes open) |
| Clap | Several quick noise bursts, then a tail |
| Tom | Sine with a gentler pitch drop |
 
Each envelope decays with `x -= (x >> shift) + 1`. The tilt filter is a cascade of two one-pole low-passes, `lp += ((x - lp) * coef) >> 16`, whose coefficient glides toward the target to avoid clicks.
 
## Project layout
 
```
Final_project/
├── main.c                 # init, semaphores, FIFOs, threads and events
├── threads.c / threads.h  # all threads, ISRs, message formats, Pattern/Sequencer
├── G8-808/
│   ├── synth.h, src/synth.c   # drum voices and mixer
│   └── ui.h,    src/ui.c      # LCD grid, playhead, status
├── G8RTOS/                # scheduler, semaphores, FIFOs, periodic/aperiodic events
├── MultimodDrivers/       # DAC, LCD, I2C/SPI, joystick, buttons, BMI160, ...
└── tm4c123gh6pm_startup_ccs.c
```
 
## Building
 
1. Install **Code Composer Studio** (v12) and **TivaWare** for the TM4C123.
2. Import the project into CCS and make sure the include and library paths point to your TivaWare install (`driverlib`).
3. Build and flash to the LaunchPad with the Multimod board attached.
4. Plug a speaker or headphones into the Multimod audio jack.
 
## Milestones
 
- [x] **M1:** 16 kHz audio engine, ping-pong buffer, sample-counted sequencer, LCD grid and playhead
- [x] **M2:** joystick cursor, button editing through `Edit_Thread`, accents, tempo control, all six drums
- [x] **M3:** tilt-controlled low-pass filter
 
The LED matrix and the BeagleBone USB-MIDI link from the original proposal were dropped. Neither made the sequencer more useful to play, so the time went into the filter instead.
 
## Ideas for later
 
Per-track volume and decay, saving patterns to EEPROM, pattern chaining, swing, tap tempo, and a bit crusher on the second tilt axis.
 
---
 
Built for EEL 4745C at the University of Florida, Fall 2026.
 
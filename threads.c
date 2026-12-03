// threads.c
// Date Created: 2026-11-16
// Defines for thread functions.

/************************************Includes***************************************/

#include "./threads.h"

#include "./MultimodDrivers/multimod.h"
#include "./G8-808/ui.h"

#include "inc/hw_memmap.h"
#include "driverlib/timer.h"
#include "driverlib/adc.h"


/*********************************Global Variables**********************************/
extern uint32_t SystemTime;
Pattern pattern;
Sequencer seq;
volatile uint32_t underruns = 0;    // DAC ready to output block that isn't ready

// Ping Pong buffer
static uint16_t audioBuf[2][BLOCK_SIZE];
static volatile uint8_t playHalf = 0;
static volatile uint8_t playIndex = 0;
static volatile bool blockReady = true;


// demo patterns to play before cursor implementation
static const uint16_t demoKick[] = {0x1111, 0x0509, 0x5191, 0x9249};
static const uint16_t demoAccent[] = {0x0001, 0x0101, 0x0101, 0x0001};
#define NUM_DEMOS (sizeof(demoKick) / sizeof(demoKick[0]))

// Cursor position
static volatile uint8_t cursorTrack = 0;
static volatile uint8_t cursorStep = 0;

static volatile uint8_t buttonsHeld = 0;

static volatile uint16_t filterTarget = 0xFFFF;
/*********************************Global Variables**********************************/

/********************************Public Functions***********************************/
void seq_init(void) {
    for (int i = 0; i < BLOCK_SIZE; i++) {
		audioBuf[0][i] = DAC_MID;
		audioBuf[1][i] = DAC_MID;
	}

	for (int i = 0; i < NUM_TRACKS; i++) {
        pattern.steps[i] = 0;
        pattern.accent[i] = 0;
    }
    pattern.steps[TRACK_KICK]  = demoKick[0];
    pattern.accent[TRACK_KICK] = demoAccent[0];

    seq.playing = true;
    seq.bpm = BPM_DEFAULT;
    seq.sampleCount = 0;
    seq.step = 0;
}

/*************************************Threads***************************************/

void Idle_Thread(void) {
    while(1);
}

void Mix_Thread(void) {
    uint32_t filterCoef = 0xFFFF;
    int32_t lp1 = 0, lp2 = 0;

    bool wasPlaying = false;
    uint8_t i, j;

    Synth_Init();
    TimerEnable(TIMER1_BASE, TIMER_A);

    while (1) {
        G8RTOS_WaitSemaphore(&sem_Mix);     // a half of the buffer just finished playing

        uint16_t *out = audioBuf[playHalf ^ 1];     // half that is not playing
        uint32_t samplesPerStep = (SAMPLE_RATE_HZ * 15) / seq.bpm;
        bool playing = seq.playing;

        if (playing && !wasPlaying) {
            seq.step = 0;
            seq.sampleCount = 0;
        }
        wasPlaying = playing;

        for (i = 0; i < BLOCK_SIZE; i++) {
            if (playing) {
                if (seq.sampleCount == 0) {
                    uint16_t bit = (uint16_t)(1u << seq.step);
                    for (j = 0; j < NUM_TRACKS; j++) {
                        if (pattern.steps[j] & bit) Synth_Trigger(j, (pattern.accent[j] & bit) != 0);
                    }
                    G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_STEP, seq.step));
                }
                if (++seq.sampleCount >= samplesPerStep) {
                    seq.sampleCount = 0;
                    seq.step = (seq.step + 1) & 15;
                }
            }
            // mix voices and apply low pass filter
            int32_t x = ((Synth_Next() * MASTER_VOLUME) >> 8);
            filterCoef += ((int32_t)filterTarget - (int32_t)filterCoef) >> 8;
            lp1 += ((x - lp1) * (int32_t)filterCoef) >> 16;
            lp2 += ((lp1 - lp2) * (int32_t)filterCoef) >> 16;

            int32_t sample = DAC_MID + lp2;
            if (sample < 0) sample = 0;
            if (sample > 4095) sample = 4095;
            out[i] = (uint16_t)sample;
        }
        blockReady = true;
    }
}

void UI_Thread(void) {
    uint32_t msg;
    uint32_t shownUnderruns = 0;
    uint8_t t;

    // initial screen draw
    G8RTOS_WaitSemaphore(&sem_SPIA);
    UI_DrawScreen();
    for (t = 0; t < NUM_TRACKS; t++) UI_DrawTrack(t, pattern.steps[t], pattern.accent[t]);
    UI_DrawStatus(seq.playing, seq.bpm, underruns);
    UI_DrawCursor(cursorTrack, cursorStep, true);
    G8RTOS_SignalSemaphore(&sem_SPIA);

    uint8_t shownCursor = CELL(cursorTrack, cursorStep);

    while(1) {
        msg = (uint32_t)G8RTOS_ReadFIFO(UI_FIFO);

        G8RTOS_WaitSemaphore(&sem_SPIA);
        // draw based on message type
        switch (UI_MSG_TYPE(msg)) {
            case UI_STEP:
                UI_DrawPlayhead((int8_t)UI_MSG_VALUE(msg));
                break;
            case UI_STATUS:
                UI_DrawStatus(seq.playing, seq.bpm, underruns);
                if (!seq.playing) UI_DrawPlayhead(-1);
                break;
            case UI_PATTERN:
                for (t = 0; t < NUM_TRACKS; t++) UI_DrawTrack(t, pattern.steps[t], pattern.accent[t]); 
                break;
            case UI_CELL:
                uint8_t v = UI_MSG_VALUE(msg), ct = CELL_TRACK(v), cs = CELL_STEP(v);
                UI_DrawCell(ct, cs, (pattern.steps[ct] >> cs) & 1, (pattern.accent[ct] >> cs) & 1);
                break;
            case UI_CURSOR:
                // erase old cursor and draw new
                UI_DrawCursor(CELL_TRACK(shownCursor), CELL_STEP(shownCursor), false);
                shownCursor = UI_MSG_VALUE(msg);
                UI_DrawCursor(CELL_TRACK(shownCursor), CELL_STEP(shownCursor), true);
                break;
        }

        if (underruns != shownUnderruns) {
            shownUnderruns = underruns;
            UI_DrawStatus(seq.playing, seq.bpm, shownUnderruns);
        }
        G8RTOS_SignalSemaphore(&sem_SPIA);
    }
}

void Read_Buttons(void) {
    uint8_t buttons;
    uint8_t prev_buttons = 0;
    uint8_t pressed;
    uint8_t demo = 0;

    while(1) {

        // wait for button semaphore and debounce
        G8RTOS_WaitSemaphore(&sem_Buttons);
        sleep(15);

        G8RTOS_WaitSemaphore(&sem_I2CA);
        buttons = MultimodButtons_Get();
        G8RTOS_SignalSemaphore(&sem_I2CA);

        pressed = buttons & (uint8_t)~prev_buttons;
        prev_buttons = buttons;
        buttonsHeld = buttons;
        uint8_t curr = CELL(cursorTrack, cursorStep);

        // map buttons to their functions
        if (pressed & BTN_SW1) G8RTOS_WriteFIFO(EDIT_FIFO, EDIT_MSG(EDIT_TOGGLE, curr));    // Toggle step
        if (pressed & BTN_SW2) G8RTOS_WriteFIFO(EDIT_FIFO, EDIT_MSG(EDIT_ACCENT, curr));    // Toggle accent
        if (pressed & BTN_SW3) G8RTOS_WriteFIFO(EDIT_FIFO, EDIT_MSG(EDIT_PLAY, 0));         // Play/stop
        // switch 4 handled in joystick thread

        if (pressed & BTN_SW4){
            demo = (demo + 1) % NUM_DEMOS;
            pattern.steps[TRACK_KICK] = demoKick[demo];
            pattern.accent[TRACK_KICK] = demoAccent[demo];
            G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_PATTERN, 0));
        }

        GPIOIntClear(GPIO_PORTE_BASE, GPIO_INT_PIN_4);
        GPIOIntEnable(GPIO_PORTE_BASE, GPIO_INT_PIN_4); 
    }
}

void Edit_Thread(void) {
    while(1) {
        uint32_t msg = (uint32_t)G8RTOS_ReadFIFO(EDIT_FIFO);
        uint16_t val = EDIT_MSG_VALUE(msg);
        uint8_t t = CELL_TRACK(val);
        uint8_t s = CELL_STEP(val);
        uint16_t bit = (uint16_t)(1u << s);

        switch (EDIT_MSG_TYPE(msg)) {
            case EDIT_TOGGLE:
                if (t >= NUM_TRACKS) break;
                pattern.steps[t] ^= bit;
                if (!(pattern.steps[t] & bit)) pattern.accent[t] &= (uint16_t)~bit;
                else if (!seq.playing) Synth_Trigger(t, false);
                G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_CELL, val));
                break;
            case EDIT_ACCENT:
                if (t >= NUM_TRACKS) break;
                pattern.accent[t] ^= bit;
                if (pattern.accent[t] & bit) pattern.steps[t] |= bit;
                else if (!seq.playing) Synth_Trigger(t, (pattern.accent[t] & bit) != 0);
                G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_CELL, val));
                break;            
            case EDIT_PLAY:
                seq.playing = !seq.playing;
                G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_STATUS, 0));
                break;
            case EDIT_BPM:
                int32_t bpm = (int32_t)seq.bpm + (int16_t)val;
                if (bpm < BPM_MIN) bpm = BPM_MIN;
                if (bpm > BPM_MAX) bpm = BPM_MAX;
                seq.bpm = (uint16_t)bpm;
                G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_STATUS, 0));
                break;
        }
    }
}

void Cursor_Thread(void) {
    int8_t lastDx = 0;
    int8_t lastDy = 0;
    uint32_t nextRepeat = 0;
    uint32_t nextBpmRepeat = 0;

    while(1) {
        uint32_t xy = (uint32_t)G8RTOS_ReadFIFO(JOYSTICK_FIFO);
        int32_t x = (int32_t)((xy >> 16) & 0xFFF) - JOYSTICK_CENTER;
        int32_t y = (int32_t)(xy & 0xFFF) - JOYSTICK_CENTER;

        int8_t dx = 0, dy = 0;
        if (x > JOY_THRESHOLD || x < -JOY_THRESHOLD || y > JOY_THRESHOLD || y < -JOY_THRESHOLD) {
            if ((x < 0 ? -x : x) > (y < 0 ? -y : y)) dx = (x > 0) ? -1 : 1;
            else                                     dy = (y > 0) ? 1 : -1;
        }


        bool move = false;
        if (dx != lastDx || dy != lastDy) {
            move = (dx || dy);
            nextRepeat = SystemTime + REPEAT_DELAY;
        } else if ((dx || dy) && (int32_t)(SystemTime - nextRepeat) >= 0) {
            move = true;
            nextRepeat = SystemTime + REPEAT_RATE;
        }

        lastDx = dx;
        lastDy = dy;

        if (!move) continue;

        if (buttonsHeld & BTN_SW4) { 
            if (dy) G8RTOS_WriteFIFO(EDIT_FIFO, EDIT_MSG(EDIT_BPM, (dy * 5)));
            continue;
        }

        int8_t t = (int8_t)cursorTrack - dy;
        int8_t s = (int8_t)cursorStep + dx;
        if (t < 0) t = 0;
        if (t >= NUM_TRACKS) t = NUM_TRACKS - 1;
        s &= 15;

        cursorTrack = (uint8_t)t;
        cursorStep = (uint8_t)s;
        G8RTOS_WriteFIFO(UI_FIFO, UI_MSG(UI_CURSOR, CELL(t,s)));
    }
}

void Tilt_Thread(void) {
    int32_t smooth = 0;

    while(1) {
        G8RTOS_WaitSemaphore(&sem_I2CA);
        int16_t raw = BMI160_AccelXGetResult();
        G8RTOS_SignalSemaphore(&sem_I2CA);

        smooth += ((int32_t)raw - smooth) >> 3;

        // how far tilted, 0 (level) .. 1024 (fully tilted), either direction
        int32_t mag = (smooth < 0) ? -smooth : smooth;
        int32_t t = (mag - TILT_DEADZONE) * 1024 / (TILT_FULL - TILT_DEADZONE);
        if (t < 0) t = 0;
        if (t > 1024) t = 1024;

        // squared curve feels more even to the ear than a straight line
        int32_t amount = (t * t) >> 10;                 // 0..1024
        filterTarget = (uint16_t)(65535 - ((65535 - FILTER_MIN) * amount >> 10));

        sleep(20);
    }
}


/********************************Periodic Threads***********************************/
void Update_Cursor(void) {

    // read joystick values
    uint32_t joystick_xy = (uint32_t)JOYSTICK_GETXY();

    // push joystick value to fifo
    G8RTOS_WriteFIFO(JOYSTICK_FIFO, joystick_xy);
    return;
}

/*******************************Aperiodic Threads***********************************/

void Button_Handler() {
    GPIOIntDisable(GPIO_PORTE_BASE, GPIO_INT_PIN_4);
    GPIOIntClear(GPIO_PORTE_BASE, GPIO_INT_PIN_4);
    G8RTOS_SignalSemaphore(&sem_Buttons);
}

void Sample_Handler() {
    TimerIntClear(TIMER1_BASE, TIMER_TIMA_TIMEOUT);

    MultimodDAC_Write(DAC_OUT_REG, audioBuf[playHalf][playIndex]);

    if (++playIndex >= BLOCK_SIZE) {
        playIndex = 0;
        playHalf ^= 1;
        if (!blockReady) underruns++;
        blockReady = false;
        G8RTOS_SignalSemaphore(&sem_Mix);
    }
}

// threads.h

#ifndef THREADS_H_
#define THREADS_H_

/************************************Includes***************************************/

#include "./G8RTOS/G8RTOS.h"
#include "./G8-808/synth.h"
#include <inc/hw_memmap.h>
#include <driverlib/sysctl.h>
#include <driverlib/gpio.h>
#include <driverlib/pin_map.h>
#include <driverlib/uart.h>

/************************************Includes***************************************/

/*************************************Defines***************************************/

// FIFOs
#define EDIT_FIFO           0
#define JOYSTICK_FIFO       1
#define UI_FIFO             2
#define ACCEL_FIFO          3

// Audio
#define BLOCK_SIZE          64
#define BPM_MIN             60
#define BPM_MAX             250
#define BPM_DEFAULT         120
#define DAC_MID             2048
#define MASTER_VOLUME       256

// UI message macros, used to send formatted data through UI_FIFO
#define UI_MSG(type, value) (((uint32_t)(type) << 8) | (uint16_t)(value))
#define UI_MSG_VALUE(msg)   ((uint8_t)(msg))
#define UI_MSG_TYPE(msg)    ((uint8_t)((msg) >> 8))     // gives message types seen below
#define UI_STEP             1
#define UI_STATUS           2
#define UI_PATTERN          3
#define UI_CELL             4
#define UI_CURSOR           5

// EDIT message macros, used to send formatted data through EDIT_FIFO
#define EDIT_MSG(type, value) (((uint32_t)(type) << 16) | ((uint32_t)(value) & 0xFFFF))
#define EDIT_MSG_VALUE(msg)   ((uint16_t)(msg))
#define EDIT_MSG_TYPE(msg)    ((uint8_t)((msg) >> 16))     // gives message types seen below
#define EDIT_TOGGLE         1       // value = CELL(track, step): step on/off
#define EDIT_ACCENT         2       // value = CELL(track, step): accent on/off
#define EDIT_PLAY           3       // play / stop
#define EDIT_BPM            4 


// Grid position, track in top 4 bits and step in bottom 4
#define CELL(track, step)   ((uint8_t)(((track) << 4) | ((step) & 0x0F)))
#define CELL_TRACK(v)       ((uint8_t)((v) >> 4))
#define CELL_STEP(v)        ((uint8_t)((v) & 0x0F))

// Edit FIFO messages

// Joystick
#define JOY_THRESHOLD       1000    // how far the stick moves before cursor does
#define REPEAT_DELAY        350     // time in ms before a hold repeats move
#define REPEAT_RATE         110     // repeat move in ms after holding

// Buttons
#define BTN_SW1              0x02
#define BTN_SW2              0x04
#define BTN_SW3              0x08
#define BTN_SW4              0x10

// Tilt filter
#define TILT_DEADZONE       1500
#define TILT_FULL           10000
#define FILTER_MIN          4000

/*************************************Defines***************************************/

/***********************************Semaphores**************************************/

semaphore_t sem_I2CA;
semaphore_t sem_SPIA;
semaphore_t sem_Buttons;
semaphore_t sem_UART;
semaphore_t sem_Mix;
semaphore_t sem_Joystick;

/***********************************Semaphores**************************************/

/***********************************Structures**************************************/
// Pattern: one 16 bit number per track, bit n = step n
typedef struct {
    uint16_t steps[NUM_TRACKS];
    uint16_t accent[NUM_TRACKS];
} Pattern;

// Sequencer clock: counts samples, no jitter 
typedef struct {
    volatile bool playing;
    volatile uint16_t bpm;
    uint32_t sampleCount;
    uint8_t step;
} Sequencer;

/***********************************Structures**************************************/


/*******************************Background Threads**********************************/

void Idle_Thread(void);
void Mix_Thread(void);
void UI_Thread(void);
void Read_Buttons(void);
void Cursor_Thread(void);
void Edit_Thread(void);
void Tilt_Thread(void);
void seq_init(void);

/*******************************Background Threads**********************************/

/********************************Periodic Threads***********************************/

/********************************Periodic Threads***********************************/
void Update_Cursor(void);

/*******************************Aperiodic Threads***********************************/

void Button_Handler(void);
void Sample_Handler(void);

/*******************************Aperiodic Threads***********************************/


#endif /* THREADS_H_ */


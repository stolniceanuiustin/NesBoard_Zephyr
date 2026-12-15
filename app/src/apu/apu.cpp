#include "apu.h"
#include <string.h>

Pulse pulse[2];
static const uint8_t duty_table[4] = {0b01000000, 0b01100000, 0b01111000, 0b10011111};

// https://www.nesdev.org/wiki/APU_Length_Counter
// Indexed by the 5 bits LLLLL of $4003/$4007.
static const uint8_t length_table[32] = {
    10, 254, 20,  2, 40,  4, 80,  6, 160,  8, 60, 10, 14, 12, 26, 14,
    12,  16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};

static bool is_apu_clock = false;

static uint32_t cycle_counter = 0;
static uint8_t mode = 4;

static const uint32_t quarter_frame_clock_cnt = 7457;
static const uint32_t half_frame_clock_cnt = 14913;
static const uint32_t third_quarter_clock_cnt = 22371;
static const uint32_t frame_clock_cnt = 29829;
static const uint32_t five_step_clock_cnt = 37281;

static bool irq_inhibit = false;
static bool frame_irq = false;       // frame interrupt flag, read/cleared via $4015 bit 6

// A $4017 write takes effect a few CPU cycles later (see apu_frame_counter_write).
static uint8_t reset_delay = 0;      // CPU cycles left until the pending reset, 0 = none
static uint8_t pending_mode = 4;

void apu_init()
{
    memset(pulse, 0, sizeof(pulse));
    pulse[0].is_pulse1 = true;
    is_apu_clock = false;

    cycle_counter = 0;
    mode = 4;
    irq_inhibit = false;
    frame_irq = false;
    reset_delay = 0;
    pending_mode = 4;
}

// Steps the APU one clock cycle. The APU clock is 2 times slower than the CPU clock;
// Gets called every CPU clock cycle.

void apu_clock(){
    apu_frame_counter_clock();
    if(is_apu_clock){
        pulse_clock_timer(pulse[0]);
        pulse_clock_timer(pulse[1]);
    }
    is_apu_clock = !is_apu_clock;
}

void pulse_write(Pulse &p, uint8_t reg, uint8_t value)
{   
    
    // reg 0 at address $4000
    switch(reg & 3){
        case 0:
            p.duty     = (value & 0b11000000) >> 6;
            p.halt_loop = value & 0b00100000;
            p.constant  = value & 0b00010000;
            p.volume    = value & 0b00001111;
            break;
        case 1:
            p.sweep_enabled = value & 0b10000000;
            p.sweep_period = (value & 0b01110000) >> 4;
            p.sweep_negate  = value & 0b00001000;
            p.sweep_shift   = value & 0b111;
            p.sweep_reload  = true;
            break;
        case 2:
            p.timer_period = (p.timer_period & 0xFF00) + value;
            break;
        case 3:
            p.timer_period = ((value & 0b111) << 8) + (p.timer_period & 0x00FF);
            // LLLLL is an index into length_table. A disabled channel
            // (via $4015) ignores the load and keeps its length at 0.
            if (p.enabled) {
                p.length = length_table[value >> 3];
            }
            p.env_start = true;
            p.seq_pos = 0;
    }
}

void pulse_clock_timer(Pulse &p){
    if(p.timer == 0){
        p.timer = p.timer_period;
        p.seq_pos = ((p.seq_pos + 1) & 0b111); //quick modulo 8 trick
    }
    else {
        p.timer = p.timer - 1;
    }
}

// Clocked by the frame counter on every half frame (step 3). Counts the note
// down to 0, at which point pulse_output() goes silent. halt_loop (bit 5 of
// $4000) freezes it, so the note plays until the game stops it.
void pulse_clock_length(Pulse &p){
    if(p.length > 0 && !p.halt_loop){
        p.length--;
    }
}

void pulse_clock_envelope(Pulse &p){
    if(p.env_start){
        p.env_start = false;
        p.env_decay = 15;
        p.env_divider = p.volume;
    }
    else{
        if(p.env_divider == 0){
            p.env_divider = p.volume;
            if(p.env_decay > 0)    
                p.env_decay--;
            else if(p.halt_loop){
                p.env_decay = 15;
            }
        }
        else {
                p.env_divider--;
        }
    }
}

// Returns a 4 bit value that is going to be sent to an internal DAC
uint8_t pulse_output(const Pulse &p){
    if( !(duty_table[p.duty] & (1 << (7 - p.seq_pos))) || p.timer_period < 8 || p.length == 0 || pulse_sweep_target(p) > 0x7FF){
        return 0;
    }
    else{
        return p.constant ? p.volume : p.env_decay;
    }
}

// $4015 write: ---D NT21. One enable bit per channel, and every write updates
// every channel: a 0 bit disables the channel and cuts the note off at once
// by forcing its length counter to 0.
void apu_status_write(uint8_t value){
    pulse[0].enabled = value & 0b01;
    pulse[1].enabled = value & 0b10;

    if (!pulse[0].enabled) {
        pulse[0].length = 0;
    }
    if (!pulse[1].enabled) {
        pulse[1].length = 0;
    }
}

uint16_t pulse_sweep_target(const Pulse& p){
    uint16_t target_period = 0;
    if(!p.sweep_negate){
       target_period = p.timer_period + (p.timer_period >> p.sweep_shift);   
    }
    else{
        int16_t change_ammount = p.timer_period >> p.sweep_shift;
        if(p.is_pulse1)
        {
            if(p.timer_period - change_ammount - 1 >= 0)
            {
                target_period = p.timer_period - change_ammount - 1;
            }
            else target_period = 0;
        }
        else{
            if(p.timer_period - change_ammount >= 0)
            {
                target_period = p.timer_period - change_ammount;
            }
            else target_period = 0;
        }
    }
    return target_period;
}
// $4015 read: each bit reports "length counter > 0", NOT "enabled".
// Games poll this to find out when a note has ended.
uint8_t apu_status_read(){
    uint8_t value = 0;
    if (pulse[0].length > 0) {
        value |= 0b01;
    }
    if (pulse[1].length > 0) {
        value |= 0b10;
    }
    if (frame_irq) {
        value |= 0b01000000;
    }
    frame_irq = false;      // reading $4015 acknowledges the frame IRQ
    return value;
}

// Quarter frame (~240 Hz): envelopes
void apu_clock_quarter_frame(){
    pulse_clock_envelope(pulse[0]);
    pulse_clock_envelope(pulse[1]);
}

// Half frame (~120 Hz): length counters (sweep later).
void apu_clock_half_frame(){
    pulse_clock_length(pulse[0]);
    pulse_clock_length(pulse[1]);  
    pulse_clock_sweep(pulse[0]);
    pulse_clock_sweep(pulse[1]);
}


// Called every CPU cycle
void apu_frame_counter_clock(){
    if(reset_delay > 0 && --reset_delay == 0){
        mode = pending_mode;
        cycle_counter = 0;
        if(mode == 5){
            apu_clock_quarter_frame();
            apu_clock_half_frame();
        }
        return;
    }
    cycle_counter += 1;
    // 4-step mode raises the frame IRQ on three consecutive cycles.
    if(mode == 4 && !irq_inhibit &&
       cycle_counter >= frame_clock_cnt - 1 && cycle_counter <= frame_clock_cnt + 1){
        frame_irq = true;
    }
    switch(cycle_counter){
        case quarter_frame_clock_cnt:       // 7457
            apu_clock_quarter_frame();
            break;
        case half_frame_clock_cnt:          // 14913
            apu_clock_quarter_frame();
            apu_clock_half_frame();
            break;
        case third_quarter_clock_cnt:       // 22371
            apu_clock_quarter_frame();
            break;
        case frame_clock_cnt:               // 29829
            if(mode == 4){
                apu_clock_quarter_frame();
                apu_clock_half_frame();
            }                               // 5-step: nothing here
            break;
        case frame_clock_cnt + 1:           // 29830: wrap (4-step)
            if(mode == 4){
                cycle_counter = 0;
            }
            break;
        case five_step_clock_cnt:           // 37281 (5-step only)
            apu_clock_quarter_frame();
            apu_clock_half_frame();
            break;
        case five_step_clock_cnt + 1:       // 37282: wrap (5-step)
            cycle_counter = 0;
            break;
    }
}

void pulse_clock_sweep(Pulse &p){
    uint16_t target = pulse_sweep_target(p);
    if(p.sweep_divider == 0 && p.sweep_enabled && p.sweep_shift != 0 && p.timer_period >= 8 && target <= 0x7FF){
        p.timer_period = target;
    }
    if(p.sweep_divider == 0 || p.sweep_reload){
        p.sweep_divider = p.sweep_period;
        p.sweep_reload = false;
    }
    else{
        p.sweep_divider--;
    }
}
// $4017 write: MI-- ----. M = mode (0: 4-step, 1: 5-step), I = IRQ inhibit.
// The inhibit bit acts at once (setting it clears the frame IRQ flag). The
// sequence restart, and in 5-step mode the immediate quarter+half tick, happen
// 3 CPU cycles later if the write lands on an APU cycle, 4 if between them.
void apu_frame_counter_write(uint8_t value){
    irq_inhibit = value & 0b01000000;
    if(irq_inhibit){
        frame_irq = false;
    }
    pending_mode = (value & 0b10000000) ? 5 : 4;
    reset_delay = is_apu_clock ? 3 : 4;
}

// True while the frame IRQ line is asserted. The CPU ORs this into its IRQ check.
bool apu_irq_pending(){
    return frame_irq;
}

// True between a $4017 write and the delayed restart it triggers.
bool apu_frame_reset_pending(){
    return reset_delay > 0;
}

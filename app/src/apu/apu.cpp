#include "apu.h"
#include <string.h>

Pulse pulse[2];
static const uint8_t duty_table[4] = {0b01000000, 0b01100000, 0b01111000, 0b10011111};

static bool is_apu_clock = true;

void apu_init()
{
    memset(pulse, 0, sizeof(pulse));
    pulse[0].is_pulse1 = true;
    is_apu_clock = false;
}

// Steps the APU one clock cycle. The APU clock is 2 times slower than the CPU clock;
// Gets called every CPU clock cycle.

void apu_clock(){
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
        //    p.length = (value & 0b11111000) >> 3;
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

// Returns a 4 bit value that is going to be sent to an internal DAC 
uint8_t pulse_output(const Pulse &p){
    if( !(duty_table[p.duty] & (1 << (7 - p.seq_pos))) || p.timer_period < 8){
        return 0;
    }
    else{
        return p.volume;
    }
}

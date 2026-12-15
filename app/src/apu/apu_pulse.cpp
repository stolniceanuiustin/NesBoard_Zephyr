#include "apu.h"

// Pulse channels ($4000-$4007). See apu.h for the Pulse struct.

Pulse pulse[2];
static const uint8_t duty_table[4] = {0b01000000, 0b01100000, 0b01111000, 0b10011111};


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

#include "apu.h"

// Triangle channel ($4008-$400B). See apu.h for the Triangle struct.

Triangle triangle;

// The 32-step sequence: 15 down to 0, then 0 up to 15.
static const uint8_t tri_table[32] = {
    15, 14, 13, 12, 11, 10,  9,  8,  7,  6,  5,  4,  3,  2,  1,  0,
     0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15};

// Clocked every CPU cycle (the pulse timers run at half that rate).
// When the timer reaches 0 it reloads, and the sequencer steps only if both
// the linear counter and the length counter are non-zero. Otherwise it stays
// where it is, so the output holds its last value instead of dropping to 0.
void triangle_clock_timer(Triangle &t){
    if(t.timer == 0){
        t.timer = t.timer_period;
        if(t.length > 0 && t.linear_counter > 0){
            t.seq_pos = (t.seq_pos + 1) & 31;
        }
    }
    else {
        t.timer = t.timer - 1;
    }
}

// Clocked by the frame counter on every quarter frame.
// If the reload flag is set, load the counter from the stored reload value;
// otherwise count down to 0. The reload flag only clears when the control flag
// is clear, so with control set the counter keeps reloading and the note never ends.
void triangle_clock_linear(Triangle &t){
    if(t.linear_reload){
        t.linear_counter = t.linear_reload_value;
    }
    else if(t.linear_counter > 0){
        t.linear_counter--;
    }
    if(!t.control){
        t.linear_reload = false;
    }
}

// Clocked by the frame counter on every half frame. Same as the pulse length
// counter, and halted by the same control flag (bit 7 of $4008).
void triangle_clock_length(Triangle &t){
    if(t.length > 0 && !t.control){
        t.length--;
    }
}

// reg = 0..3 is the register within the channel (address & 3).
void triangle_write(Triangle &t, uint8_t reg, uint8_t value)
{
    switch(reg & 3){
        case 0: // $4008: CRRR RRRR
            t.control = (value & 0x80) >> 7;
            t.linear_reload_value = value & 0x7F;
            break;

        case 2: // $400A: timer low 8 bits
            t.timer_period = (t.timer_period & 0xFF00) | value;
            break;

        case 3: // $400B: LLLL LTTT
            t.timer_period = ((value & 0b111) << 8) | (t.timer_period & 0x00FF);
            // A disabled channel (via $4015) ignores the length load.
            if (t.enabled) {
                t.length = length_table[value >> 3];
            }
            t.linear_reload = true;
            break;
    }
}

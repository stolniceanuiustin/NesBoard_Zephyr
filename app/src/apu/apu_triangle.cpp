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

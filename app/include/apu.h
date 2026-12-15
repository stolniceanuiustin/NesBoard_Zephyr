#ifndef APU_HEADERGUARD
#define APU_HEADERGUARD
#include <stdint.h>

// NES APU, pulse channels only for now.
// References: https://www.nesdev.org/wiki/APU_Pulse

// State of one pulse channel. There are two of them (pulse 1 at $4000-$4003,
// pulse 2 at $4004-$4007). They are identical except for the sweep unit's
// negate behaviour, see is_pulse1 - this is a hardware quirk

struct Pulse
{
    bool is_pulse1;      // sweep: pulse 1 negates with one's complement (-c-1),
                         // pulse 2 with two's complement (-c)

    bool enabled;        // channel enable bit from $4015

    // $4000 / $4004: DDLC VVVV --- REG 0
    uint8_t duty;        // DD: which of the 4 duty sequences (0..3)
    bool halt_loop;      // L
    bool constant;       // C: constant volume flag
    uint8_t volume;      // VVVV: the envelope period

    // $4001 / $4005: EPPP NSSS (sweep)  --- REG 1
    bool sweep_enabled;  // E
    uint8_t sweep_period;// PPP
    bool sweep_negate;   // N
    uint8_t sweep_shift; // SSS
    bool sweep_reload;   // set by any write to this register

    // $4002 / $4006 + $4003 / $4007 low 3 bits -- REG 2 & 3
    uint16_t timer_period; // t, 11 bits. Low 8 from reg 2, high 3 from reg 3

    // $4003 / $4007: LLLL LTTT 
    uint8_t length;      // length counter, loaded from a table by LLLLL

    // running state, not set directly by registers
    uint16_t timer;      // timer down-counter (step: timer + sequencer)
    uint8_t seq_pos;     // position in the 8-step duty sequence (0..7)
    bool env_start;      // envelope restart flag, set by a write to reg 3
    uint8_t env_divider; // envelope
    uint8_t env_decay;   // envelope decay level 0..15
    uint8_t sweep_divider; // sweep
};

extern Pulse pulse[2];

struct Triangle {
    bool control;
    uint8_t linear_reload_value;

    uint16_t timer_period;
    uint8_t length; //loaded from a length_table indexed by the top 5 bits of 400B

    bool enabled;

    uint16_t timer;
    uint8_t seq_pos; //indexes the tri_table[]
    uint8_t linear_counter;
    bool linear_reload; //set by a write to 400B
};

extern Triangle triangle;

// 5-bit index -> length counter load value (defined in apu.cpp).
extern const uint8_t length_table[32];

void apu_init();

// Decode a write to one of the four pulse registers.
// reg = 0..3 is the register within the channel (address & 3).
// ========== PULSE ==================
void pulse_write(Pulse &p, uint8_t reg, uint8_t value);
void pulse_clock_timer(Pulse &p);
void pulse_clock_length(Pulse &p);
void pulse_clock_envelope(Pulse &p);
void apu_clock();
uint8_t pulse_output(const Pulse &p);

// =========== TRIANGLE ==========
void triangle_write(Triangle &t, uint8_t reg, uint8_t value);
void triangle_clock_timer(Triangle &t);
void triangle_clock_linear(Triangle &t);
void triangle_clock_length(Triangle &t);

void apu_status_write(uint8_t value);
uint8_t apu_status_read();
void apu_clock_quarter_frame();
void apu_clock_half_frame();
void apu_frame_counter_write(uint8_t value);
void apu_frame_counter_clock();
bool apu_irq_pending();
bool apu_frame_reset_pending();
uint16_t pulse_sweep_target(const Pulse& p);
void pulse_clock_sweep(Pulse &p);
#endif

// Host tests for the pulse channel. See STATE.md. Build/run: make run
#include "apu.h"
#include <stdio.h>
#include <stdint.h>

static int failures = 0, checks = 0;
#define CHECK_EQ(actual, expected)                                              \
    do {                                                                        \
        long a_ = (long)(actual), e_ = (long)(expected);                        \
        checks++;                                                               \
        if (a_ != e_) {                                                         \
            failures++;                                                         \
            printf("  FAIL %s:%d: %s = %ld, expected %ld\n", __FILE__, __LINE__, \
                   #actual, a_, e_);                                            \
        }                                                                       \
    } while (0)

#define TEST(name) static void name()
#define RUN(name) do { printf("%s\n", #name); name(); } while (0)

static void cpu_cycles(int n) { while (n-- > 0) apu_clock(); }

// $4017 write, then run the 3-4 cycle restart delay so the counter sits at 0.
static void write_4017(uint8_t v) {
    apu_frame_counter_write(v);
    while (apu_frame_reset_pending()) apu_clock();
}

// Fresh APU, both pulse channels enabled.
static void fresh() {
    apu_init();
    apu_status_write(0b11);
}

// ---- registers --------------------------------------------------------

TEST(init_state) {
    apu_init();
    CHECK_EQ(pulse[0].is_pulse1, 1);
    CHECK_EQ(pulse[1].is_pulse1, 0);
    CHECK_EQ(pulse[0].length, 0);
}

TEST(reg0_decode) {
    fresh();
    pulse_write(pulse[0], 0, 0b10110101);
    CHECK_EQ(pulse[0].duty, 2);
    CHECK_EQ(pulse[0].halt_loop, 1);
    CHECK_EQ(pulse[0].constant, 1);
    CHECK_EQ(pulse[0].volume, 5);
}

TEST(reg1_decode) {
    fresh();
    pulse_write(pulse[1], 1, 0b11011011);
    CHECK_EQ(pulse[1].sweep_enabled, 1);
    CHECK_EQ(pulse[1].sweep_period, 5);
    CHECK_EQ(pulse[1].sweep_negate, 1);
    CHECK_EQ(pulse[1].sweep_shift, 3);
    CHECK_EQ(pulse[1].sweep_reload, 1);
}

TEST(timer_period_regs) {
    fresh();
    pulse_write(pulse[0], 2, 0xAB);
    pulse_write(pulse[0], 3, 0b00000101);   // length index 0, high bits 101
    CHECK_EQ(pulse[0].timer_period, 0x5AB);
    pulse_write(pulse[0], 2, 0x12);          // low byte only
    CHECK_EQ(pulse[0].timer_period, 0x512);
}

TEST(reg3_effects) {
    fresh();
    pulse[0].seq_pos = 5;
    pulse_write(pulse[0], 3, 0b00001000);    // length index 1 -> 254
    CHECK_EQ(pulse[0].length, 254);
    CHECK_EQ(pulse[0].env_start, 1);
    CHECK_EQ(pulse[0].seq_pos, 0);
}

TEST(length_table_spot_checks) {
    fresh();
    pulse_write(pulse[0], 3, 0 << 3);  CHECK_EQ(pulse[0].length, 10);
    pulse_write(pulse[0], 3, 2 << 3);  CHECK_EQ(pulse[0].length, 20);
    pulse_write(pulse[0], 3, 15 << 3); CHECK_EQ(pulse[0].length, 14);
    pulse_write(pulse[0], 3, 16 << 3); CHECK_EQ(pulse[0].length, 12);
    pulse_write(pulse[0], 3, 24 << 3); CHECK_EQ(pulse[0].length, 192);
    pulse_write(pulse[0], 3, 31 << 3); CHECK_EQ(pulse[0].length, 30);
}

// ---- $4015 ------------------------------------------------------------

TEST(status_disabled_channel_ignores_length_load) {
    apu_init();                               // channels disabled
    pulse_write(pulse[0], 3, 0);
    CHECK_EQ(pulse[0].length, 0);
    CHECK_EQ(apu_status_read(), 0);
}

TEST(status_read_reflects_length) {
    fresh();
    pulse_write(pulse[0], 3, 0);
    CHECK_EQ(apu_status_read(), 0b01);
    pulse_write(pulse[1], 3, 0);
    CHECK_EQ(apu_status_read(), 0b11);
}

TEST(status_write_zero_clears_length) {
    fresh();
    pulse_write(pulse[0], 3, 0);
    pulse_write(pulse[1], 3, 0);
    apu_status_write(0b10);                   // disable pulse 1 only
    CHECK_EQ(pulse[0].length, 0);
    CHECK_EQ(pulse[1].length > 0, 1);
    CHECK_EQ(apu_status_read(), 0b10);
}

// ---- timer / sequencer / output --------------------------------------

TEST(sequencer_step_period) {
    fresh();
    pulse_write(pulse[0], 2, 3);              // timer period 3
    pulse_write(pulse[0], 3, 0);
    // The sequencer advances every (period+1) APU cycles = 2*(period+1) CPU cycles.
    int last_change = -1, gap = -1;
    uint8_t prev = pulse[0].seq_pos;
    for (int i = 0; i < 100; i++) {
        cpu_cycles(1);
        if (pulse[0].seq_pos != prev) {
            if (last_change >= 0) gap = i - last_change;
            last_change = i;
            prev = pulse[0].seq_pos;
        }
    }
    CHECK_EQ(gap, 8);
}

TEST(sequencer_wraps_at_8) {
    fresh();
    pulse_write(pulse[0], 2, 0);
    pulse_write(pulse[0], 3, 0);
    for (int i = 0; i < 1000; i++) {
        cpu_cycles(1);
        CHECK_EQ(pulse[0].seq_pos < 8, 1);
    }
}

TEST(output_duty_patterns) {
    // duty 0..3, constant volume 15, at each of the 8 sequencer positions.
    const uint8_t expect[4][8] = {
        {0,1,0,0,0,0,0,0},   // 12.5%  01000000
        {0,1,1,0,0,0,0,0},   // 25%    01100000
        {0,1,1,1,1,0,0,0},   // 50%    01111000
        {1,0,0,1,1,1,1,1},   // 75%    10011111
    };
    for (int d = 0; d < 4; d++) {
        fresh();
        pulse_write(pulse[0], 0, (d << 6) | 0x10 | 15);
        pulse_write(pulse[0], 2, 0x40);
        pulse_write(pulse[0], 3, 0);
        for (int s = 0; s < 8; s++) {
            pulse[0].seq_pos = s;
            CHECK_EQ(pulse_output(pulse[0]), expect[d][s] ? 15 : 0);
        }
    }
}

TEST(output_muted_period_below_8) {
    fresh();
    pulse_write(pulse[0], 0, (3 << 6) | 0x10 | 15);
    pulse_write(pulse[0], 2, 7);
    pulse_write(pulse[0], 3, 0);              // seq_pos 0 is high for duty 3
    CHECK_EQ(pulse_output(pulse[0]), 0);
    pulse_write(pulse[0], 2, 8);
    CHECK_EQ(pulse_output(pulse[0]), 15);
}

TEST(output_muted_length_zero) {
    fresh();
    pulse_write(pulse[0], 0, (3 << 6) | 0x10 | 15);
    pulse_write(pulse[0], 2, 0x40);
    pulse_write(pulse[0], 3, 0);
    CHECK_EQ(pulse_output(pulse[0]), 15);
    apu_status_write(0);
    CHECK_EQ(pulse_output(pulse[0]), 0);
}

// ---- length counter ---------------------------------------------------

TEST(length_counts_down_and_stops_at_0) {
    fresh();
    pulse_write(pulse[0], 3, 3 << 3);         // index 3 -> 2
    pulse_clock_length(pulse[0]);
    CHECK_EQ(pulse[0].length, 1);
    pulse_clock_length(pulse[0]);
    CHECK_EQ(pulse[0].length, 0);
    pulse_clock_length(pulse[0]);
    CHECK_EQ(pulse[0].length, 0);
}

TEST(length_halt_freezes) {
    fresh();
    pulse_write(pulse[0], 0, 0x20);           // halt/loop bit
    pulse_write(pulse[0], 3, 0);
    pulse_clock_length(pulse[0]);
    CHECK_EQ(pulse[0].length, 10);
}

// ---- envelope ---------------------------------------------------------

TEST(envelope_start_sets_full_volume) {
    fresh();
    pulse_write(pulse[0], 0, 0x03);           // not constant, period 3
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_start, 0);
    CHECK_EQ(pulse[0].env_decay, 15);
    CHECK_EQ(pulse[0].env_divider, 3);
}

TEST(envelope_decay_speed) {
    fresh();
    pulse_write(pulse[0], 0, 0x02);           // period 2: one step per 3 ticks
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);           // start tick
    for (int i = 0; i < 9; i++) pulse_clock_envelope(pulse[0]);
    // After start + 9 ticks: 3 full periods -> 15 - 3
    CHECK_EQ(pulse[0].env_decay, 12);
}

TEST(envelope_period_zero_steps_every_tick) {
    fresh();
    pulse_write(pulse[0], 0, 0x00);
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 15);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 14);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 13);
}

TEST(envelope_no_loop_stays_at_0) {
    fresh();
    pulse_write(pulse[0], 0, 0x00);
    pulse_write(pulse[0], 3, 0);
    for (int i = 0; i < 40; i++) pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 0);
}

TEST(envelope_loop_restarts_at_15) {
    fresh();
    pulse_write(pulse[0], 0, 0x20);           // loop, period 0
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);           // 15
    for (int i = 0; i < 15; i++) pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 0);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 15);
}

TEST(envelope_output_vs_constant) {
    fresh();
    pulse_write(pulse[0], 0, (3 << 6) | 0x00 | 5);   // envelope mode, period 5
    pulse_write(pulse[0], 2, 0x40);
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse_output(pulse[0]), 15);            // decay level, not volume
    pulse_write(pulse[0], 0, (3 << 6) | 0x10 | 5);   // constant volume
    CHECK_EQ(pulse_output(pulse[0]), 5);
}

TEST(envelope_restart_on_reg3_write) {
    fresh();
    pulse_write(pulse[0], 0, 0x00);
    pulse_write(pulse[0], 3, 0);
    for (int i = 0; i < 6; i++) pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay < 15, 1);
    pulse_write(pulse[0], 3, 0);
    pulse_clock_envelope(pulse[0]);
    CHECK_EQ(pulse[0].env_decay, 15);
}

// ---- sweep ------------------------------------------------------------

static void set_period(Pulse &p, uint16_t period) {
    pulse_write(p, 2, period & 0xFF);
    pulse_write(p, 3, (period >> 8) & 7);
}

TEST(sweep_target_add) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x80 | 2);       // shift 2, no negate
    CHECK_EQ(pulse_sweep_target(pulse[1]), 500);
}

TEST(sweep_target_negate_pulse2) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x80 | 0x08 | 2);
    CHECK_EQ(pulse_sweep_target(pulse[1]), 300);
}

TEST(sweep_target_negate_pulse1_minus_one) {
    fresh();
    set_period(pulse[0], 400);
    pulse_write(pulse[0], 1, 0x80 | 0x08 | 2);
    CHECK_EQ(pulse_sweep_target(pulse[0]), 299);
}

TEST(sweep_target_clamps_at_0) {
    fresh();
    set_period(pulse[0], 0);
    pulse_write(pulse[0], 1, 0x80 | 0x08 | 0);    // shift 0: 0 - 0 - 1
    CHECK_EQ(pulse_sweep_target(pulse[0]), 0);
    set_period(pulse[1], 5);
    pulse_write(pulse[1], 1, 0x80 | 0x08 | 0);    // 5 - 5
    CHECK_EQ(pulse_sweep_target(pulse[1]), 0);
}

TEST(sweep_overflow_mutes_even_if_disabled) {
    fresh();
    pulse_write(pulse[1], 0, (3 << 6) | 0x10 | 15);
    set_period(pulse[1], 0x400);
    pulse_write(pulse[1], 1, 0x00);               // disabled, shift 0 -> target 0x800
    CHECK_EQ(pulse_sweep_target(pulse[1]), 0x800);
    CHECK_EQ(pulse_output(pulse[1]), 0);
    set_period(pulse[1], 0x3FF);                  // target 0x7FE: audible
    CHECK_EQ(pulse_output(pulse[1]), 15);
}

TEST(sweep_tick_updates_period) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x80 | 2);           // enabled, period 0, shift 2
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 500);
    CHECK_EQ(pulse[1].sweep_reload, 0);
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 625);
}

TEST(sweep_divider_slows_updates) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x80 | (2 << 4) | 2);   // sweep period 2: every 3rd tick
    pulse_clock_sweep(pulse[1]);                      // divider 0 -> update, reload to 2
    CHECK_EQ(pulse[1].timer_period, 500);
    pulse_clock_sweep(pulse[1]);
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 500);
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 625);
}

TEST(sweep_disabled_or_shift0_no_update) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x00 | 2);           // disabled
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 400);
    pulse_write(pulse[1], 1, 0x80 | 0);           // enabled but shift 0
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 400);
}

TEST(sweep_no_update_when_period_below_8_or_overflow) {
    fresh();
    set_period(pulse[1], 4);
    pulse_write(pulse[1], 1, 0x80 | 1);
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 4);
    set_period(pulse[1], 0x600);
    pulse_write(pulse[1], 1, 0x80 | 1);           // target 0x900 > 0x7FF
    pulse_clock_sweep(pulse[1]);
    CHECK_EQ(pulse[1].timer_period, 0x600);
}

// ---- frame counter ----------------------------------------------------

// Length tick events are visible through pulse[0].length (halt off).
static void setup_length_watch() {
    fresh();
    pulse_write(pulse[0], 0, 0x00);
    pulse_write(pulse[0], 3, 1 << 3);             // length 254, plenty
}

TEST(frame_4step_length_ticks) {
    setup_length_watch();
    cpu_cycles(14912); CHECK_EQ(pulse[0].length, 254);
    cpu_cycles(1);     CHECK_EQ(pulse[0].length, 253);   // 14913
    cpu_cycles(14915); CHECK_EQ(pulse[0].length, 253);   // 29828
    cpu_cycles(1);     CHECK_EQ(pulse[0].length, 252);   // 29829
}

TEST(frame_4step_wraps_after_29830) {
    setup_length_watch();
    cpu_cycles(29830);                                    // one full frame
    CHECK_EQ(pulse[0].length, 252);
    cpu_cycles(14912); CHECK_EQ(pulse[0].length, 252);
    cpu_cycles(1);     CHECK_EQ(pulse[0].length, 251);    // 14913 of frame 2
    cpu_cycles(14916); CHECK_EQ(pulse[0].length, 250);    // 29829 of frame 2
}

TEST(frame_4step_quarter_ticks_envelope) {
    fresh();
    pulse_write(pulse[0], 0, 0x00);                       // envelope, period 0
    pulse_write(pulse[0], 3, 1 << 3);
    cpu_cycles(7456);  CHECK_EQ(pulse[0].env_start, 1);
    cpu_cycles(1);     CHECK_EQ(pulse[0].env_decay, 15);  // 7457: start tick
    cpu_cycles(7455);  CHECK_EQ(pulse[0].env_decay, 15);
    cpu_cycles(1);     CHECK_EQ(pulse[0].env_decay, 14);  // 14913
    cpu_cycles(7458);  CHECK_EQ(pulse[0].env_decay, 13);  // 22371
    cpu_cycles(7458);  CHECK_EQ(pulse[0].env_decay, 12);  // 29829
}

TEST(frame_sweep_ticks_on_half_frames) {
    fresh();
    set_period(pulse[1], 400);
    pulse_write(pulse[1], 1, 0x80 | (1 << 4) | 2);        // sweep period 1
    cpu_cycles(14913);
    CHECK_EQ(pulse[1].timer_period, 500);                 // first half frame updates
}

TEST(frame_apu_timer_runs_at_half_cpu_rate) {
    fresh();
    pulse_write(pulse[0], 2, 0x7F);
    pulse_write(pulse[0], 3, 0);
    // timer starts at 0: first APU tick reloads it. Count 10 APU ticks = 20 CPU cycles.
    cpu_cycles(20);
    CHECK_EQ(pulse[0].timer_period - pulse[0].timer, 9);
}

// ---- $4017 ------------------------------------------------------------

TEST(frame_write_4017_resets_counter) {
    setup_length_watch();
    cpu_cycles(10000);
    write_4017(0x00);                        // 4-step, restart
    cpu_cycles(14912); CHECK_EQ(pulse[0].length, 254);
    cpu_cycles(1);     CHECK_EQ(pulse[0].length, 253);
}

TEST(frame_5step_immediate_tick) {
    setup_length_watch();
    apu_frame_counter_write(0x80);
    CHECK_EQ(pulse[0].length, 254);                       // not yet: restart is delayed
    while (apu_frame_reset_pending()) apu_clock();
    CHECK_EQ(pulse[0].length, 253);                       // half frame fired at once
    CHECK_EQ(pulse[0].env_start, 0);                      // quarter frame fired at once
}

TEST(frame_5step_sequence) {
    setup_length_watch();
    write_4017(0x80);                        // length 253
    cpu_cycles(14913); CHECK_EQ(pulse[0].length, 252);
    cpu_cycles(14916); CHECK_EQ(pulse[0].length, 252);    // 29829: nothing in 5-step
    cpu_cycles(1);     CHECK_EQ(pulse[0].length, 252);    // 29830: no wrap
    cpu_cycles(37281 - 29830); CHECK_EQ(pulse[0].length, 251);   // 37281
    cpu_cycles(1);                                        // 37282: wrap
    cpu_cycles(14913); CHECK_EQ(pulse[0].length, 250);
}

TEST(frame_5step_back_to_4step) {
    setup_length_watch();
    write_4017(0x80);                        // 253
    write_4017(0x00);
    cpu_cycles(14913); CHECK_EQ(pulse[0].length, 252);
    cpu_cycles(14916); CHECK_EQ(pulse[0].length, 251);    // 29829 ticks again
}

TEST(frame_write_delay_3_or_4_cycles) {
    fresh();
    apu_frame_counter_write(0x00);
    int n = 0;
    while (apu_frame_reset_pending()) { apu_clock(); n++; }
    CHECK_EQ(n, 4);                                       // after init: between APU cycles
    apu_clock();                                          // flip the APU/CPU cycle parity
    apu_frame_counter_write(0x00);
    n = 0;
    while (apu_frame_reset_pending()) { apu_clock(); n++; }
    CHECK_EQ(n, 3);                                       // now on an APU cycle
}

TEST(frame_irq_4step) {
    fresh();
    write_4017(0x00);
    cpu_cycles(29827); CHECK_EQ(apu_irq_pending(), 0);
    cpu_cycles(1);     CHECK_EQ(apu_irq_pending(), 1);    // 29828
    CHECK_EQ(apu_status_read() & 0x40, 0x40);             // bit 6 set...
    CHECK_EQ(apu_irq_pending(), 0);                       // ...and the read cleared it
    cpu_cycles(1);     CHECK_EQ(apu_irq_pending(), 1);    // 29829 sets it again
    cpu_cycles(1);     CHECK_EQ(apu_irq_pending(), 1);    // 29830
    apu_status_read();
    cpu_cycles(100);   CHECK_EQ(apu_irq_pending(), 0);    // not raised after the wrap
}

TEST(frame_irq_inhibit) {
    fresh();
    write_4017(0x40);
    cpu_cycles(30000); CHECK_EQ(apu_irq_pending(), 0);
    write_4017(0x00);
    cpu_cycles(29830); CHECK_EQ(apu_irq_pending(), 1);
    apu_frame_counter_write(0x40);                        // inhibit clears the flag at once
    CHECK_EQ(apu_irq_pending(), 0);
}

TEST(frame_irq_not_in_5step) {
    fresh();
    write_4017(0x80);
    cpu_cycles(40000); CHECK_EQ(apu_irq_pending(), 0);
}

int main() {
    RUN(init_state);
    RUN(reg0_decode);
    RUN(reg1_decode);
    RUN(timer_period_regs);
    RUN(reg3_effects);
    RUN(length_table_spot_checks);
    RUN(status_disabled_channel_ignores_length_load);
    RUN(status_read_reflects_length);
    RUN(status_write_zero_clears_length);
    RUN(sequencer_step_period);
    RUN(sequencer_wraps_at_8);
    RUN(output_duty_patterns);
    RUN(output_muted_period_below_8);
    RUN(output_muted_length_zero);
    RUN(length_counts_down_and_stops_at_0);
    RUN(length_halt_freezes);
    RUN(envelope_start_sets_full_volume);
    RUN(envelope_decay_speed);
    RUN(envelope_period_zero_steps_every_tick);
    RUN(envelope_no_loop_stays_at_0);
    RUN(envelope_loop_restarts_at_15);
    RUN(envelope_output_vs_constant);
    RUN(envelope_restart_on_reg3_write);
    RUN(sweep_target_add);
    RUN(sweep_target_negate_pulse2);
    RUN(sweep_target_negate_pulse1_minus_one);
    RUN(sweep_target_clamps_at_0);
    RUN(sweep_overflow_mutes_even_if_disabled);
    RUN(sweep_tick_updates_period);
    RUN(sweep_divider_slows_updates);
    RUN(sweep_disabled_or_shift0_no_update);
    RUN(sweep_no_update_when_period_below_8_or_overflow);
    RUN(frame_4step_length_ticks);
    RUN(frame_4step_wraps_after_29830);
    RUN(frame_4step_quarter_ticks_envelope);
    RUN(frame_sweep_ticks_on_half_frames);
    RUN(frame_apu_timer_runs_at_half_cpu_rate);
    RUN(frame_write_4017_resets_counter);
    RUN(frame_5step_immediate_tick);
    RUN(frame_5step_sequence);
    RUN(frame_5step_back_to_4step);
    RUN(frame_write_delay_3_or_4_cycles);
    RUN(frame_irq_4step);
    RUN(frame_irq_inhibit);
    RUN(frame_irq_not_in_5step);
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

#ifndef AW_FRAME_CLOCK_H
#define AW_FRAME_CLOCK_H
#include <stdint.h>

#define AW_LOGIC_TICK_NS INT64_C(16666667)
#define AW_MAX_CATCHUP_TICKS 3
typedef struct AwFrameClock {
    int64_t next_tick;
    unsigned render_fps;
    unsigned render_phase;
    unsigned ticks_since_draw;
} AwFrameClock;

static inline int aw_frame_clock_step(AwFrameClock *clock, int64_t now) {
    /* Preserve ordinary debt, but limit recovery after a long stall. */
    if (now - clock->next_tick > INT64_C(250000000))
        clock->next_tick = now - (AW_MAX_CATCHUP_TICKS-1)*AW_LOGIC_TICK_NS;
    if (clock->render_phase < 60)
        clock->render_phase += clock->render_fps;
    ++clock->ticks_since_draw;
    int draw = clock->render_phase >= 60 &&
               (now - clock->next_tick < AW_LOGIC_TICK_NS ||
                clock->ticks_since_draw >= AW_MAX_CATCHUP_TICKS);
    if (draw) {
        clock->render_phase -= 60;
        clock->ticks_since_draw = 0;
    }
    clock->next_tick += AW_LOGIC_TICK_NS;
    return draw;
}
#endif

#include "frame_clock.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

static void capped(unsigned fps) {
    AwFrameClock clock = {0, fps, 60-fps, 0};
    unsigned draws = 0;
    for (int64_t tick=0; tick<600; ++tick)
        draws += aw_frame_clock_step(&clock, tick*AW_LOGIC_TICK_NS);
    assert(draws == fps*10);
}
static void slow_render(int64_t render_ns, unsigned minimum_draws, unsigned maximum_draws) {
    AwFrameClock clock = {0,60,0,0};
    int64_t now=0;
    unsigned draws=0;
    for (unsigned tick=0; tick<600; ++tick) {
        int draw = aw_frame_clock_step(&clock,now);
        draws += draw;
        now += INT64_C(1000000) + (draw ? render_ns : 0);
        if (now < clock.next_tick) now=clock.next_tick;
    }
    assert(draws>=minimum_draws && draws<=maximum_draws);
    assert(now>=600*AW_LOGIC_TICK_NS && now<600*AW_LOGIC_TICK_NS+render_ns+INT64_C(1000000));
}
int main(void) {
    capped(30); capped(45); capped(60);
    slow_render(INT64_C(19000000),490,510);
    slow_render(INT64_C(29000000),320,340);
    slow_render(INT64_C(39000000),230,250);
    AwFrameClock clock={0,60,0,0};
    assert(aw_frame_clock_step(&clock,0));
    assert(!aw_frame_clock_step(&clock,INT64_C(10000000000)));
    assert(!aw_frame_clock_step(&clock,INT64_C(10000000000)));
    assert(aw_frame_clock_step(&clock,INT64_C(10000000000)));
    assert(clock.next_tick == INT64_C(10000000000)+AW_LOGIC_TICK_NS);
    clock = (AwFrameClock){0,60,0,0};
    unsigned draws=0;
    for (int64_t tick=0; tick<9; ++tick)
        draws += aw_frame_clock_step(&clock,INT64_C(100000000)+tick*AW_LOGIC_TICK_NS);
    assert(draws==3);
    puts("PASS render caps, 60 Hz logic under rendering load, bounded catch-up and long-stall recovery");
}

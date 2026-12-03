#pragma once
#include <stddef.h>
struct CPU;
#ifdef __cplusplus
extern "C" {
#endif
int aw_renderer_init(const char *prepared_cache);
void aw_renderer_shutdown(void);
void aw_renderer_set_draw_frame(int enabled);
int aw_renderer_draw_frame(void);
void aw_renderer_dimensions(unsigned *width, unsigned *height);
/* The dispatcher owns Win64 return-stack adjustment. */
int aw_render_call(struct CPU *cpu, size_t full_context_offset);
void aw_renderer_handheld_room(int active);
void aw_renderer_intro_scene(int active);
void aw_renderer_compact_active(int active);
#ifdef __cplusplus
}
#endif

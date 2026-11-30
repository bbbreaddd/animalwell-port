#pragma once

#ifdef __cplusplus
namespace aw {
enum class HandheldProfile { canonical, handheld };
HandheldProfile handheld_profile();
bool readable_profile_active();
bool graphics_quality_is_maximum();
void load_graphics_quality(const char *save_directory);
}
#endif

#ifdef __cplusplus
extern "C" {
#endif
int aw_graphics_quality(void);
void aw_set_graphics_quality(unsigned quality);
#ifdef __cplusplus
}
#endif

#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Win64 varargs occupy consecutive eight-byte slots; wide units are UTF-16. */
int aw_win64_format(uint64_t options, char *destination, size_t capacity,
                    const char *format, const uint64_t *arguments);
int aw_win64_wformat(uint64_t options, uint16_t *destination, size_t capacity,
                     const uint16_t *format, const uint64_t *arguments);
#ifdef __cplusplus
}
#endif

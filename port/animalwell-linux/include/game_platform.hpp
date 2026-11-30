#pragma once
#include <stddef.h>
struct CPU;
#ifdef __cplusplus
extern "C" {
#endif
int aw_platform_init(const char *save_directory);
int aw_platform_poll(void);
void aw_platform_shutdown(void);
/* Register/memory effects only; the dispatcher adjusts the guest return stack.
 */
int aw_platform_call(struct CPU *cpu, size_t full_context_offset);
#ifdef __cplusplus
}
#endif

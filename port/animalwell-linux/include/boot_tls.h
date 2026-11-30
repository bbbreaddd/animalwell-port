#pragma once
#include <stdint.h>
struct CPU;
#ifdef __cplusplus
extern "C" {
#endif
/* Requires the validated PE image to be mapped at its original base. */
void *aw_tls_attach(struct CPU *cpu, uint64_t stack_lo, uint64_t stack_hi);
void aw_tls_detach(void *allocation);
void F_140114730(struct CPU *cpu);
void F_1401147a0(struct CPU *cpu);
/* No linked abort entry point has been identified in this executable. */
void aw_tls_guard_abort(struct CPU *cpu);
#ifdef __cplusplus
}
#endif

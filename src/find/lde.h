#ifndef VRR_LDE_H
#define VRR_LDE_H
#include <stddef.h>
#include <stdint.h>

/* length of the x86-64 instruction at p (at most n bytes available): 1..15, or 0 if invalid / truncated */
int lde_len(const uint8_t *p, size_t n);
/* direct branch: 1 conditional jump, 2 unconditional jump, 3 call (target filled in), 0 anything else */
int lde_branch(const uint8_t *p, int len, uint64_t at, uint64_t *target);

#endif

// For the tests of the host, which run on a Mac: what `win` needs of Windows, of host/win/core/crash.cpp and of the lines that
// tools/windows/host.pl adds. win/package.blood gives it to no build for Windows.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

uint64_t vein_ground[8];
uint64_t vein_function(uint64_t p) { return p; }
int64_t vein_add(uint64_t at, int64_t by) { return __atomic_add_fetch((int64_t *)at, by, __ATOMIC_SEQ_CST); }
void vein_fence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
static void fill(uint64_t o, int n, void *code) { (*(void ***)o)[n] = code; }
void vein_slot_0(uint64_t o, void *code) { fill(o, 0, code); }
void vein_slot_1(uint64_t o, void *code) { fill(o, 1, code); }
void vein_slot_2(uint64_t o, void *code) { fill(o, 2, code); }
// As `win.at_last`. Weak, for a test may have the one of host/load.blood too.
__attribute__((weak)) void vein_last(uint64_t o, void *code) { ((void **)(*(uint64_t **)o)[-2])[5] = code; }
void AcquireSRWLockExclusive(uint64_t lock) { while (__atomic_exchange_n((uint64_t *)lock, 1, __ATOMIC_ACQUIRE)) {} }
void ReleaseSRWLockExclusive(uint64_t lock) { __atomic_store_n((uint64_t *)lock, 0, __ATOMIC_RELEASE); }
void VeinHalt(const uint8_t *text, uint64_t n) { fprintf(stderr, "%.*s\n", (int)n, text); abort(); }

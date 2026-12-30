#include "euclid.h"
/* what the player does per audio segment for one sequence, without the note-on itself */
unsigned bench_seq(const struct euc_seq *s, int64_t t0, int64_t t1, int unit, unsigned n, unsigned d)
{
    unsigned sum = 0;
    int64_t k = euc_first(t0, unit, n, d);
    for (int g = 0; g < 64 && euc_time(k, unit, n, d) < t1; g++, k++)
        for (int i = 0; i < EUC_LANES; i++)
            sum += euc_pulse(&s->lane[i], (int32_t)k, s->k0, n, d, s->seed + (unsigned)i);
    return sum;
}
void _start(void) {}

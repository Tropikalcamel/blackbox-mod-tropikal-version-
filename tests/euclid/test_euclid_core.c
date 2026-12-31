#include "euclid.h"
#include <stdio.h>
#include <string.h>
static int fails, checks;
#define CK(c, ...) do { checks++; if (!(c)) { if (fails++ < 20) { printf("FAIL " __VA_ARGS__); puts(""); } } } while (0)
/* Bjorklund as published (group merging), the reference */
static void bjork(int P, int H, char *out)
{
    static char g[100][101]; int a = H, b = P - H;
    for (int i = 0; i < P; i++) strcpy(g[i], i < H ? "x" : ".");
    while (b > 1 && a) { int m = a < b ? a : b;
        for (int i = 0; i < m; i++) strcat(g[i], g[a + b - 1 - i]);
        int r = a + b - m; b = r - m; a = m; }
    out[0] = 0; for (int i = 0; i < a + b; i++) strcat(out, g[i]);
}
int main(void)
{
    for (int P = 1; P <= 100; P++) for (int H = 0; H <= P; H++) {
        struct euc_lane l = {P, H, 0, 0, 100, 100, 0, 0};
        char s[201] = "", r[101]; int c = 0;
        for (int k = 0; k < P; k++) { int j = euc_hit(&l, k); s[k] = j ? 'x' : '.'; if (j) { c++; CK(j == c, "index P%d H%d k%d", P, H, k); } }
        CK(c == H, "count P%d H%d = %d", P, H, c);
        CK(!H || s[0] == 'x', "no hit on pulse 0, P%d H%d", P, H);
        if (H) { memcpy(s + P, s, P); s[2 * P] = 0; bjork(P, H, r); CK(strstr(s, r) != 0, "not Bjorklund P%d H%d", P, H); }
        for (int rot = 0; rot < P; rot += 1 + P / 7) { l.rot = rot;
            for (int k = -P; k < P; k++) CK(!!euc_hit(&l, k) == (H && s[(k + P + rot) % P] == 'x'), "rot P%d H%d r%d k%d", P, H, rot, k); }
        l.rot = 0; l.prob = 100; l.level = 100;
        for (int A = 1; A <= H; A++) { int st = 0;
            for (int k = 0; k < P; k++) { int j = euc_hit(&l, k); if (j && (j - 1) * A % H < A) st++; }
            CK(st == A, "accents P%d H%d A%d = %d", P, H, A, st); }
    }
    /* windows cut anywhere: every pulse once, in order, at the rounded time */
    int nd[][2] = {{1,1},{3,2},{7,4},{5,4},{2,3},{16,1},{1,16},{32,1},{13,7}};
    unsigned rnd = 1;
    for (int i = 0; i < 9; i++) for (int u = 0; u < 4; u++) { int unit = (int[]){60, 80, 240, 3840}[u], n = nd[i][0], d = nd[i][1];
        int64_t t = -5000, want = euc_first(t, unit, n, d); 
        while (t < 200000) { rnd = rnd * 1103515245u + 12345u; int64_t e = t + 1 + (rnd >> 16) % 37, k = euc_first(t, unit, n, d);
            while (euc_time(k, unit, n, d) < e) { CK(k == want, "window %d:%d u%d t%lld k%lld", n, d, unit, (long long)t, (long long)k); want++; k++; }
            t = e; }
        for (int64_t k = 0; k < 500; k++) { double x = (double)k * unit * d / n; int64_t g = euc_time(k, unit, n, d); CK(g - x <= .5 && x - g <= .5, "round"); } }
    for (int64_t k = 8940000; k < 9000000; k++) for (int n = 1; n < 17; n += 5)      /* across the 32-bit edge */
        { int64_t a = euc_time(k, 240, n, 3); CK(a == (2 * k * 240 * 3 + n) / (2 * n) && euc_first(a, 240, n, 3) == k, "edge %lld", (long long)k); }
    CK(euc_time(4, 240, 3, 2) == 640, "3:2");
    /* chance: 0 never, 100 always, 50 about half, and repeatable */
    struct euc_lane l = {16, 16, 0, 16, 50, 100, 0, 0}; int c = 0;
    for (int k = 0; k < 100000; k++) { unsigned v = euc_pulse(&l, k, 0, 1, 1, 77); c += !!v; CK(v == euc_pulse(&l, k, 0, 1, 1, 77), "repeat"); }
    CK(c > 49000 && c < 51000, "prob 50 = %d", c);
    l.prob = 0; for (int k = 0; k < 1000; k++) CK(!euc_pulse(&l, k, 0, 1, 1, 5), "prob 0");
    /* velocity: strong = level, weak - 25, floor 60, a level below 60 is not raised */
    l = (struct euc_lane){16, 16, 0, 16, 100, 100, 0, 0};
    for (int k = 0; k < 32; k++) CK(euc_pulse(&l, k, 0, 1, 1, 0) == 100, "all strong");
    l.accent = 0; CK(euc_pulse(&l, 0,0,1,1,0) == 100 && euc_pulse(&l, 4,0,1,1,0) == 94 && euc_pulse(&l, 2,0,1,1,0) == 85 && euc_pulse(&l, 1,0,1,1,0) == 75, "grid");
    l.level = 70; CK(euc_pulse(&l, 1,0,1,1,0) == 60, "floor"); l.level = 40; CK(euc_pulse(&l, 1,0,1,1,0) == 40, "low");
    l.level = 100; CK(euc_pulse(&l, 6,0,3,2,0) == 94 && euc_pulse(&l, 4,0,3,2,0) == 75, "3:2 beat is pulse 6");
    /* Reset: the circle starts over at k0 */
    l = (struct euc_lane){7, 3, 0, 0, 100, 100, 0, 0};
    for (int k = 0; k < 50; k++) CK(!!euc_pulse(&l, k + 1003, 1003, 1, 1, 0) == !!euc_hit(&l, k), "reset");
    /* Direction: each circle over its own length, from k0; before k0 too (the transport went back) */
    for (int P = 1; P <= 100; P++) { l = (struct euc_lane){P, P, 0, 0, 100, 100, 0, 0}; int seen[100] = {0}, per = P > 1 ? 2 * P - 2 : 1;
        for (int k = -3 * P; k < 3 * P; k++) { int c = ((k % P) + P) % P, w = ((k % per) + per) % per;
            CK(euc_pos(&l, k + 77, 77, EUC_FWD, 9) == k, "fwd");
            CK((euc_pos(&l, k + 77, 77, EUC_REV, 9) % P + P) % P == (P - c) % P, "rev P%d k%d", P, k);
            CK((euc_pos(&l, k + 77, 77, EUC_PING, 9) % P + P) % P == (P < 2 ? 0 : w < P ? w : per - w), "ping P%d k%d", P, k); }
        for (int k = 0; k < 400 * P; k++) { int r = (euc_pos(&l, k, 0, EUC_RAND, 9) % P + P) % P; seen[r]++; }
        for (int i = 0; i < P; i++) CK(seen[i] > 250 && seen[i] < 550, "rand P%d pulse %d: %d of 400", P, i, seen[i]); }
    /* Random and PROB roll apart: at PROB 50, H of P still give half of H/P */
    l = (struct euc_lane){16, 4, 0, 0, 50, 100, 0, 0}; c = 0;
    for (int k = 0; k < 100000; k++) c += !!euc_pulse(&l, k, k - euc_pos(&l, k, 0, EUC_RAND, 77), 1, 1, 77);
    CK(c > 12000 && c < 13000, "rand x prob = %d", c);
    { const uint8_t mj[7] = {0, 2, 4, 5, 7, 9, 11}; CK(euc_pitch(mj, 7, 0, 0, 0) == 60 && euc_pitch(mj, 7, 2, 9, -1) == 66 && euc_pitch(mj, 7, 0, -1, 0) == 59 && euc_pitch(mj, 7, 11, 11, 3) < 128 && euc_pitch(mj, 0, 5, 3, 0) == 65, "pitch"); }
    printf("%d checks, %d failed\n", checks, fails); return !!fails;
}

/* ARM (Cortex-M7) twin of pitch_check.c for the PC, which has no host C compiler.
 * run_pitch_arm.py writes one vector's 36 numbers into g_in, calls pc_run(stepped), and reads g_out (one text line,
 * same format as pitch_check.c prints). Built with bank 2's flags so the code under test is what the unit runs. */
#include "gen_pitch.h"

int  g_in[36];
char g_out[16384];
static char *w;

static void ch(char c) { *w++ = c; }
static void num(int v) { char t[12]; int n = 0; unsigned u; if (v < 0) { ch('-'); u = (unsigned)(-(v + 1)) + 1u; } else u = (unsigned)v;
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u); while (n) ch(t[--n]); }
static void sep(int i, int n) { ch(i + 1 < n ? ',' : ' '); }
static void pu(const uint8_t *a, int n) { for (int i = 0; i < n; i++) { num(a[i]); sep(i, n); } }
static void ps(const int8_t *a, int n) { for (int i = 0; i < n; i++) { num(a[i] == GEN_DEG_NONE ? -128 : a[i]); sep(i, n); } }
static void pm(const int8_t *sc, const int16_t *t, int n) { for (int i = 0; i < n; i++) { if (sc[i] < 0) ch('n'); else { num(sc[i]); ch(':'); num(t[i]); } sep(i, n); } }
static void fl(const uint8_t *f, int bit, int yes, int n) { for (int s = 0; s < n; s++) { num((f[s] & bit) ? yes : 0); sep(s, n); } }

static struct gen_out o; static struct gen_pitch_out po; static struct gen_evo_state es;

int pc_run(int stepped) {
    const int *a = g_in; struct gen_params p; struct gen_pitch_params q;
    /* g_in order = pitch_check.c's scanf order */
    p.dum.density=a[0]; p.dum.spread=a[1]; p.dum.rotation=a[2]; p.dum.perf=a[3]; p.dum.seed=(uint32_t)a[4];
    p.tak.density=a[5]; p.tak.spread=a[6]; p.tak.rotation=a[7]; p.tak.perf=a[8]; p.tak.seed=(uint32_t)a[9];
    p.grid=a[10]; p.clap_macro=a[11]; p.coupling=a[12]; p.dyn=a[13]; p.meter=a[14]; p.grouping=a[15]; p.length=a[16];
    uint32_t bar = (uint32_t)a[17];
    q.stab=a[18]; q.evolve=a[19]; q.range=a[20]; q.grav=a[21]; q.wire=a[22]; q.orn=a[23]; q.intiqal=a[24];
    q.scale=a[25]; q.root=a[26]; q.motif=a[27]; q.phrase=a[28]; q.follow=a[29]; q.rangemode=a[30]; q.gravdir=a[31];
    q.evomode=a[32]; q.chord_on=a[33]; q.lock=a[34]; q.seed=(uint32_t)a[35]; q.fit=0;   /* every Intiqal move, as the emulator */
    int L = p.length;
    if (stepped) { es.valid = 0; for (uint32_t b = 0; b <= bar; b++) { gen_eval(&p, b, &o); gen_pitch_eval(&q, &p, b, &o, &po, &es); } }
    else { gen_eval(&p, bar, &o); gen_pitch_eval(&q, &p, bar, &o, &po, 0); }
    w = g_out;
    pu(o.dum.hits,L); pu(o.dum.prob,L); pu(o.dum.ratchet,L); pu(o.tak.hits,L); pu(o.tak.prob,L); pu(o.tak.ratchet,L); pu(o.tak.orn,L);
    pu(o.clap,L); pu(po.clap_prob,L); ps(po.tak,L); ps(po.dum,L); ps(po.clap,L);
    num(po.span); ch(' '); num(po.lo); ch(' '); num(po.hi); ch(' '); num(po.per); ch(' '); num(po.nphr); ch(' ');
    if (po.nphr) pu(po.ends, po.nphr); else { ch('-'); ch(' '); }
    pm(po.tm_sc, po.tm_t, L); pm(po.cm_sc, po.cm_t, L);
    fl(po.tfl, GEN_TF_DESC, 1, L); fl(po.cfl, GEN_CF_DESC, 1, L);
    pu(po.dgate,L); pu(po.tgate,L); pu(po.cgate,L);
    fl(po.tfl, GEN_TF_SLIDE, -150, L); fl(po.dfl, GEN_DF_SLIDE, -700, L);
    fl(po.tfl, GEN_TF_TRILL, 1, L); fl(po.tfl, GEN_TF_OCT, 1, L);
    for (int s = 0; s < L; s++) { num(po.gdeg[s]); sep(s, L); }
    ch('x'); ch(' '); ch('x'); ch(' '); ch('x'); ch(' ');   /* step A: no cents */
    num(po.nmod); ch(' '); num(po.wired[0]); ch(','); num(po.wired[1]); ch(','); num(po.wired[2]); ch(' ');
    for (int i = 0; i < 5; i++) { num(po.orncnt[i]); ch(i < 4 ? ',' : ' '); }
    num(po.nseg); ch(' '); num(po.chord_n);
    for (int i = 0; i < po.nseg; i++) { ch(' '); num(po.prog[i]); ch(po.prog_dim[i] ? 'd' : 'n'); }
    ch(0);
    return (int)(w - g_out) - 1;   /* length without the NUL */
}

/* entry for the harness: sp is set by the harness, returns to a BKPT-filled address */

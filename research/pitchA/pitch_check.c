/* reads one param line per vector from stdin, prints rhythm + pitch outputs (for golden_check_v51.js) */
#include <stdio.h>
#include "gen_pitch.h"
static void pu(const uint8_t *a, int n) { for (int i = 0; i < n; i++) printf("%d%c", a[i], i+1<n?',':' '); }
static void ps(const int8_t *a, int n) { for (int i = 0; i < n; i++) printf("%d%c", a[i] == GEN_DEG_NONE ? -128 : a[i], i+1<n?',':' '); }
static void pc(const int16_t *a, int n) { for (int i = 0; i < n; i++) { if (a[i] == GEN_CENTS_NONE) printf("n"); else printf("%d", a[i]); printf("%c", i+1<n?',':' '); } }
static void pm(const int8_t *sc, const int16_t *t, int n) { for (int i = 0; i < n; i++) { if (sc[i] < 0) printf("n"); else printf("%d:%d", sc[i], t[i]); printf("%c", i+1<n?',':' '); } }
int main(int argc, char **argv) {
    int stepped = argc > 1 && argv[1][0] == 's';   /* s = v52: run bars 0..bar in order with one evo state */
    int a[40]; unsigned ds, ts, ps_, bar;
    /* dumD dumS dumR dumDrive dumSeed | takD takS takR takLife takSeed | grid clap coupling dyn meter grouping len bar
       stab evolve range grav wire orn intiqal scale root motif phrase follow rangemode gravdir evomode chordOn lock seed */
    while (scanf("%d %d %d %d %u %d %d %d %d %u %d %d %d %d %d %d %d %u %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %u",
        &a[0],&a[1],&a[2],&a[3],&ds,&a[4],&a[5],&a[6],&a[7],&ts,&a[8],&a[9],&a[10],&a[11],&a[12],&a[13],&a[14],&bar,
        &a[15],&a[16],&a[17],&a[18],&a[19],&a[20],&a[21],&a[22],&a[23],&a[24],&a[25],&a[26],&a[27],&a[28],&a[29],&a[30],&a[31],&ps_) == 36) {
        struct gen_params p; struct gen_pitch_params q;
        p.dum = (struct gen_lane_p){a[0],a[1],a[2],a[3],ds}; p.tak = (struct gen_lane_p){a[4],a[5],a[6],a[7],ts};
        p.grid=a[8]; p.clap_macro=a[9]; p.coupling=a[10]; p.dyn=a[11]; p.meter=a[12]; p.grouping=a[13]; p.length=a[14];
        q.stab=a[15]; q.evolve=a[16]; q.range=a[17]; q.grav=a[18]; q.wire=a[19]; q.orn=a[20]; q.intiqal=a[21];
        q.scale=a[22]; q.root=a[23]; q.motif=a[24]; q.phrase=a[25]; q.follow=a[26]; q.rangemode=a[27]; q.gravdir=a[28];
        q.evomode=a[29]; q.chord_on=a[30]; q.lock=a[31]; q.seed=ps_;
        struct gen_out o; struct gen_pitch_out po; int L = p.length;
        if (stepped) { struct gen_evo_state es; es.valid = 0;
            for (unsigned b = 0; b <= bar; b++) { gen_eval(&p, b, &o); gen_pitch_eval(&q, &p, b, &o, &po, &es); } }
        else { gen_eval(&p, bar, &o); gen_pitch_eval(&q, &p, bar, &o, &po, 0); }
        pu(o.dum.hits,L); pu(o.dum.prob,L); pu(o.dum.ratchet,L); pu(o.tak.hits,L); pu(o.tak.prob,L); pu(o.tak.ratchet,L); pu(o.tak.orn,L);
        pu(o.clap,L); pu(po.clap_prob,L); ps(po.tak,L); ps(po.dum,L); ps(po.clap,L);
        printf("%d %d %d %d %d ", po.span, po.lo, po.hi, po.per, po.nphr);
        if (po.nphr) pu(po.ends, po.nphr); else printf("- ");
        pm(po.tm_sc, po.tm_t, L); pm(po.cm_sc, po.cm_t, L);
        for (int s = 0; s < L; s++) printf("%d%c", !!(po.tfl[s]&GEN_TF_DESC), s+1<L?',':' ');
        for (int s = 0; s < L; s++) printf("%d%c", !!(po.cfl[s]&GEN_CF_DESC), s+1<L?',':' ');
        pu(po.dgate,L); pu(po.tgate,L); pu(po.cgate,L);
        for (int s = 0; s < L; s++) printf("%d%c", (po.tfl[s]&GEN_TF_SLIDE)?-150:0, s+1<L?',':' ');
        for (int s = 0; s < L; s++) printf("%d%c", (po.dfl[s]&GEN_DF_SLIDE)?-700:0, s+1<L?',':' ');
        for (int s = 0; s < L; s++) printf("%d%c", !!(po.tfl[s]&GEN_TF_TRILL), s+1<L?',':' ');
        for (int s = 0; s < L; s++) printf("%d%c", !!(po.tfl[s]&GEN_TF_OCT), s+1<L?',':' ');
        for (int s = 0; s < L; s++) printf("%d%c", po.gdeg[s], s+1<L?',':' ');
#if GEN_PITCH_CENTS
        if (po.has_cents) { pc(po.takc,L); pc(po.dumc,L); pc(po.clapc,L); } else printf("- - - ");
#else
        (void)pc; printf("x x x ");   /* step A: cents not produced */
#endif
        printf("%d %d,%d,%d %d,%d,%d,%d,%d %d %d", po.nmod, po.wired[0],po.wired[1],po.wired[2], po.orncnt[0],po.orncnt[1],po.orncnt[2],po.orncnt[3],po.orncnt[4], po.nseg, po.chord_n);
        for (int i = 0; i < po.nseg; i++) printf(" %d%c", po.prog[i], po.prog_dim[i] ? 'd' : 'n');
        printf("\n");
    }
    return 0;
}

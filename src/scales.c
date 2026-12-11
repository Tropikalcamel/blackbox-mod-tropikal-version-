/*
 * Stage 2a, bank 1 half: the lookups stock's rewritten table searches call (scales.h). Small on purpose: the copy is
 * built by scales2.c in bank 2.
 */
#include "scales.h"
#include "tune.h"

uint8_t *master_block(void);                      /* master.c */

const uint8_t *scale_table(int *slots)
{
    uint8_t *m = master_block();
    const struct scales *s = m ? (const struct scales *)(m + SCALES_OFFSET) : 0;
    if (s && s->magic == SCALES_MAGIC) {
        *slots = SCALE_SLOTS;
        return s->e[0];
    }
    *slots = SCALE_STOCK_SLOTS;
    return SCALE_STOCK;
}

const uint8_t *scale_find(unsigned id)
{
    int n;
    const uint8_t *t = scale_table(&n);
    for (int i = 0; i < n; i++, t += SCALE_BYTES)
        if (t[0] == id)
            return t;
    return 0;
}

const uint8_t *scale_entry(unsigned id)
{
    const uint8_t *e = scale_find(id);
    int n;
    return e ? e : scale_table(&n);
}

/* The User scale's notes as a global setting (settings.tml "userscale"), registered with the others in comp.c's
   registration hook. No row shows it: the Keys page's User editor sets it. Stock 3.1.9 skips the key on load. */
typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
#define fw_register_num  ((register_num_fn)(0x0808c12cu | 1u))
#define fw_register_list ((register_list_fn)(0x0808c0d8u | 1u))
#define fw_store_add    ((store_add_fn)(0x08093ef6u | 1u))
#define TYPE_PLAIN      1                         /* a whole number; never shown */

void scales_register(void *table)
{
    fw_register_num(table, P_USERSCALE, TYPE_PLAIN, "User Scale:", 0, 0xfff, "userscale");
}

void scales_defaults(void *store)
{
    fw_store_add(store, P_USERSCALE, USERSCALE_MAJOR);
}

/* Tuning row (SCL 2c step 2). BANK 1 on purpose: comp.c calls these at boot, during settings registration, when
   bank 2 is not live (calling bank 2 there = black screen on the unit, 2TUN.2). */
static const char *const tune_names[] = {"Off", "Allami"};

void tune_register(void *table)
{
    fw_register_list(table, P_TUNING, "Tuning:", tune_names, 2, "tuning");
}

void tune_defaults(void *store)
{
    fw_store_add(store, P_TUNING, 0);
}

/*
 * SCL 2c step 2: the tuning ratio hook (tune.h). Called from the two patched ratio sites
 * (0x0805864c, 0x0805892a) on the audio task. r0 = note - root (signed semitones).
 *
 * When tuning is off or no data loaded: returns the stock ratio (2^(semitones/12)).
 * When active: calls stock for the base ratio, then multiplies by a small correction
 * that shifts each key to its Allami cents value. delta = adj[nk] - (nk-rk)*100 is
 * each note's deviation from its stock 12-TET pitch; for Allami |delta| < 55 cents.
 * The 3rd-order Taylor approximation of e^x is accurate to < 0.001% in that range.
 */
#define TUNE_OFFSET (0x56800u + 0x4a810u)

typedef float (*ratio_fn)(int semitones);
#define fw_stock_ratio ((ratio_fn)(0x0805f6b8u | 1u))

float tune_ratio(int r0)
{
    uint8_t *m = master_block();
    if (!m)
        return fw_stock_ratio(r0);

    const volatile struct tune *t = (const volatile struct tune *)(m + TUNE_OFFSET);
    if (t->magic != TUNE_MAGIC || !t->tuning_on || !t->active)
        return fw_stock_ratio(r0);

    int rk = (int)t->root_key;
    int nk = (r0 + rk) % 12;
    if (nk < 0)
        nk += 12;

    float base = fw_stock_ratio(r0);

    int diff = nk - rk;
    float delta = (float)((int)t->cents[nk] - diff * 100);

    float x = delta * 5.776226505e-04f;   /* ln(2) / 1200 */
    float corr = 1.0f + x * (1.0f + x * (0.5f + x * 0.16666667f));

    return base * corr;
}

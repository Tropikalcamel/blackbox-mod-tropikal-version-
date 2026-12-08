/*
 * Stage 2a, bank 1 half: the lookups stock's rewritten table searches call (scales.h). Small on purpose: the copy is
 * built by scales2.c in bank 2.
 */
#include "scales.h"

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
#define fw_register_num ((register_num_fn)(0x0808c12cu | 1u))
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

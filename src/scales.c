/*
 * Stage 2a, bank 1 half: the lookups stock's rewritten table searches call (scales.h). Small on purpose: the copy is
 * built by scales2.c in bank 2.
 */
#include "b2.h"
#include "scales.h"
#include "tune.h"

uint8_t *master_block(void);                      /* master.c */
int b2_live(void);                                /* cpu.c */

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

typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
#define fw_register_num  ((register_num_fn)(0x0808c12cu | 1u))
#define fw_register_list ((register_list_fn)(0x0808c0d8u | 1u))
#define fw_store_add    ((store_add_fn)(0x08093ef6u | 1u))
#define TYPE_PLAIN      1

void scales_register(void *table)
{
    fw_register_num(table, P_USERSCALE, TYPE_PLAIN, "User Scale:", 0, 0xfff, "userscale");
}

void scales_defaults(void *store)
{
    fw_store_add(store, P_USERSCALE, USERSCALE_MAJOR);
}

static const char *const tune_names[] = {"Off", "Allami", "Load SCL"};

void tune_register(void *table)
{
    fw_register_list(table, P_TUNING, "Tuning:", tune_names, TUNE_MODES, "tuning");
}

void tune_defaults(void *store)
{
    fw_store_add(store, P_TUNING, 0);
}

/*
 * SCL 2c step 3: thin bank-1 stand-ins for tuning (ratio + pcmStreamer disk poll).
 * All logic lives in bank 2 (tune2.c), guarded by b2_live().
 */
typedef float (*ratio_fn)(int semitones);
typedef void (*fb_audition_fn)(uint8_t *app, const char *path, int flag);
typedef void (*fb_load_fn)(uint8_t *app, const char *path, void *cell_ref, int load_all);
#define fw_stock_ratio  ((ratio_fn)(0x0805f6b8u | 1u))
#define fw_fb_audition  ((fb_audition_fn)(0x080a1560u | 1u))
#define fw_fb_load      ((fb_load_fn)(0x080a0ac8u | 1u))
#define TUNE_CARD_FOUND (*(const volatile uint8_t *)(0x240021a4u + 0x15u))

float tune_ratio(int r0, const uint8_t *engine, int r2, int note)
{
    uint8_t *m = master_block();
    if (m && b2_live())
        return tune2_ratio(m, r0, note, engine);
    (void)r2;
    return fw_stock_ratio(r0);
}

void tune_disk_step(void)
{
    uint8_t *m = master_block();
    if (m && (b2_state() & B2_LOOKED) && b2_live() && TUNE_CARD_FOUND == 1u)
        tune_disk_poll(m);
}

void tune_open_browser(uint8_t *app)
{
    uint8_t *m = master_block();
    if (m && b2_live())
        tune2_open_browser(m, app);
}

void tune_fb_audition(uint8_t *app, const char *path, int flag)
{
    uint8_t *m = master_block();
    if (m && b2_live() && ((const volatile struct tune *)(m + TUNE_OFFSET))->browsing)
        return;
    fw_fb_audition(app, path, flag);
}

void tune_fb_load(uint8_t *app, const char *path, void *cell_ref, int load_all)
{
    uint8_t *m = master_block();
    if (m && b2_live() && ((const volatile struct tune *)(m + TUNE_OFFSET))->browsing) {
        tune2_fb_load(m, app, path);
        return;
    }
    fw_fb_load(app, path, cell_ref, load_all);
}

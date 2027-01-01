/*
 * One insert effect per pad (Bank 1 hooks + stand-ins; DSP and tick/process body in Bank 2 insert_dsp.c).
 * Original 1010music Blackbox, firmware 3.1.9.
 */
#include "insert.h"
#include "dyn.h"
#include "macro.h"
#include "lxr_engine.h"

#define FN(addr) ((addr) | 1u)
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
#define fw_register_list ((register_list_fn)FN(0x0808c0d8))
#define fw_register_num  ((register_num_fn)FN(0x0808c12c))
#define fw_store_add     ((store_add_fn)FN(0x08093ef6))

#define TYPE_PCT     8
#define TYPE_BIPOLAR 9
#define TYPE_DB      7
#define P_INS        0x1b6
#define P_INS_PH     0x1b7
#define P_INS_FL     0x1b8
#define P_INS_RATE   0x1b9
#define P_INS_GATE   0x1c2
#define P_INS_IN     0x1c7
#define P_INS_TR     0x170

static const char *const type_names[INS_TYPES] = {"Off", "Phaser", "Flanger", "Gate", "Transnt", "LXR Drv", "RingMod"};
static const char *const type_names_none[INS_TYPES] = {"Off", "---", "---", "---", "---", "---", "---"};
int b2_present(void);
static const char *const in_names[IN_SOURCES] = {"Off", "In 1", "In 2", "In 1+2"};
static const char *const ph_names[PH_MODELS] = {"Pebble", "Ninety", "Vibe", "Deep", "Steps"};
static const char *const fl_names[FL_MODELS] = {"Electra", "Jet", "Tape", "Metal"};

void insert_register(void *table)
{
    static const char *const label[6] = {"Rate:", "Depth:", "Manual:", "Feedback:", "Spread:", "Mix:"};
    static const char *const xml[6] = {"insrate", "insdepth", "insmanual", "insfeedback", "insspread", "insmix"};
    fw_register_list(table, P_INS, "Insert:", b2_present() ? type_names : type_names_none, INS_TYPES, "insfx");
    fw_register_list(table, P_INS_IN, "Input:", in_names, IN_SOURCES, "insinput");
    fw_register_list(table, P_INS_PH, "Model:", ph_names, PH_MODELS, "insphaser");
    fw_register_list(table, P_INS_FL, "Model:", fl_names, FL_MODELS, "insflanger");
    for (int i = 0; i < 6; i++)
        fw_register_num(table, P_INS_RATE + i, TYPE_PCT, label[i], 0, 1000, xml[i]);
    static const char *const g_label[5] = {"Thresh:", "Attack:", "Hold:", "Release:", "Floor:"};
    static const char *const g_xml[5] = {"insthresh", "insattack", "inshold", "insrelease", "insfloor"};
    for (int i = 0; i < 5; i++)
        fw_register_num(table, P_INS_GATE + i, TYPE_PCT, g_label[i], 0, 1000, g_xml[i]);
    static const char *const tr_models[TS_MODELS] = {"Differ", "Punch", "Smooth"};
    fw_register_list(table, P_INS_TR, "Model:", tr_models, TS_MODELS, "instrmodel");
    fw_register_num(table, P_INS_TR + 1, TYPE_BIPOLAR, "Attack:", -1000, 1000, "instrattack");
    fw_register_num(table, P_INS_TR + 2, TYPE_BIPOLAR, "Sustain:", -1000, 1000, "instrsustain");
    fw_register_num(table, P_INS_TR + 3, TYPE_PCT, "Speed:", 0, 1000, "instrspeed");
    fw_register_num(table, P_INS_TR + 4, TYPE_PCT, "Length:", 0, 1000, "instrlength");
    fw_register_num(table, P_INS_TR + 5, TYPE_DB, "Output:", -12000, 12000, "instroutput");
    fw_register_num(table, P_INS_TR + 6, TYPE_PCT, "Mix:", 0, 1000, "instrmix");
    if (b2_present()) {
        lxr_register(table);
        lxr_fx_register_b2(table);
    }
}

void insert_defaults(void *store)
{
    static const uint16_t first[9] = {INS_OFF, PH_PEBBLE, FL_ELECTRA, 330, 750, 500, 350, 250, 500};
    for (int i = 0; i < 9; i++)
        fw_store_add(store, P_INS + i, first[i]);
    static const uint16_t gate_first[5] = {800, 0, 0, 200, 0};
    for (int i = 0; i < 5; i++)
        fw_store_add(store, P_INS_GATE + i, gate_first[i]);
    fw_store_add(store, P_INS_IN, IN_OFF);
    static const int16_t tr_first[7] = {TS_DIFFER, 400, 0, 500, 500, 0, 1000};
    for (int i = 0; i < 7; i++)
        fw_store_add(store, P_INS_TR + i, tr_first[i]);
    if (b2_present())
        lxr_fx_defaults_b2(store);
}

#define INS_MAGIC 0x494e5333u
_Static_assert(sizeof(struct ins_bank) <= DYN_INSERT_BYTES, "dynmem.c takes DYN_INSERT_BYTES for the bank");

static struct ins_bank *bank(void)
{
    struct ins_bank *b = (struct ins_bank *)dyn_block(DYN_INSERT);
    if (!b)
        return 0;
    if (b->magic != INS_MAGIC) {
        for (int i = 0; i < 16; i++) {
            b->set[i].type = INS_OFF;
            b->set[i].input = IN_OFF;
            b->st[i].type = INS_OFF;
        }
        b->scan = 0;
        b->magic = INS_MAGIC;
    }
    return b;
}

static unsigned pad_index(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    return ((id >> 8) & 3u) * 4u + (id & 3u);
}

static int lxr_pad_live(unsigned q)
{
    const struct lxr_head *h = (const struct lxr_head *)dyn_block(DYN_LXR);
    return h && h->magic == LXR_MAGIC && ((h->active_mask >> q) & 1u);
}

uint8_t *master_block(void);
void meter_tick(void);

void insert_tick(void)
{
    meter_tick();
    struct ins_bank *b = bank();
    struct lxr_state *lst = (struct lxr_state *)dyn_block(DYN_LXR);
    if ((b || lst) && b2_live())
        insert_tick_b2(b, master_block(), lst);
}

void insert_cmd_hook(const uint8_t *pad, uint8_t *cmd)
{
    if (b2_live() && lxr_pad_live(pad_index(pad)))
        insert_cmd_b2(master_block(), (struct lxr_state *)dyn_block(DYN_LXR), pad, cmd);
}

int meter_alive(void);
int mix_buffer(const uint8_t *pad);

int insert_on(const uint8_t *pad)
{
    if (meter_alive() || mix_buffer(pad))
        return 1;
    unsigned q = pad_index(pad);
    if (lxr_pad_live(q))
        return 1;
    uint8_t *mb = master_block();
    if (mb) {
        const struct macro_matrix *mm = (const struct macro_matrix *)(mb + MACRO_MAT_OFFSET);
        if (mm->magic == MACRO_MAT_MAGIC && (((mm->fx_active_mask | mm->fx_dirty_mask) >> q) & 1u))
            return 1;
    }
    struct ins_bank *b = bank();
    if (!b)
        return 0;
    const struct ins_set *p = &b->set[q];
    return p->type != INS_OFF || p->input != IN_OFF;
}

int insert_live(const uint8_t *pad)
{
    unsigned q = pad_index(pad);
    if (lxr_pad_live(q))
        return 1;
    struct ins_bank *b = bank();
    return b && b->set[q].input != IN_OFF;
}

void insert_process(uint8_t *pad, void *buf, int cls)
{
    if (b2_live())
        insert_process_b2(bank(), master_block(), (struct lxr_state *)dyn_block(DYN_LXR), pad, buf, cls);
}

/* Screen 4 (Load and Record) vtable stand-ins + empty-pad / tile hooks for LXR synth pads */
void lxr_load_tick(uint8_t *view)
{
    ((void (*)(void *))FN(0x080bf890))(view);
    if (b2_live())
        lxr_load_tick_b2(master_block(), view);
}

int lxr_load_msg(uint8_t *view, const uint16_t *msg)
{
    if (b2_live() && lxr_load_msg_b2(master_block(), view, msg))
        return 0;
    return ((int (*)(void *, const void *))FN(0x080beeb8))(view, msg);
}

/* Replaces fw_empty(pad + 0x18) at 0x080a3006 (INFO on Pads screen) and 0x0809fa0c (the pad picker): LXR pad is not empty -> Waveform */
int lxr_pad_empty(const uint8_t *str)
{
    int emp = ((int (*)(const void *))FN(0x08046070))(str);
    if (!emp)
        return 0;
    uint32_t base = 0x24020088u + 0x1840u + 0x18u;
    uint32_t off = (uint32_t)str - base;
    if (off < 4u * 0xf0u) {
        unsigned row = off / 0xf0u, rem = off % 0xf0u;
        if (rem % 0x30u == 0u && rem / 0x30u < 4u) {
            uint8_t *mb = master_block();
            if (mb && DYN_LXR_VOICE(mb)[row * 4u + rem / 0x30u] != 0u)
                return 0;
        }
    }
    return 1;
}

/* Replaces fw_pad_info at Pads grid / Waveform / PadView / Mixer: shows LXR model name & loaded state */
int lxr_pad_tile(void *app, const void *ref, uint8_t *out)
{
    int r = ((int (*)(void *, const void *, uint8_t *))FN(0x0809ad74))(app, ref, out);
    if (b2_live() && lxr_pad_tile_b2(master_block(), ref, out))
        return 1;
    return r;
}

/*
 * Macros, bank 1 half: the registration and the defaults (Roi 2026-12-09, option A). Bank 1 on purpose: registration runs at
 * boot while the app is built, before bank 2 is checked (b2_live), so bank 2 code may not run there; registered
 * here, a project keeps its macro values when it is loaded and saved on a unit without the bank 2 payload, as the
 * effect lists keep their places. What a macro moves (the engine) goes to bank 2.
 *
 * Per project (Roi 2026-12-09): the values belong in the song cell's store (the project file's <cell type="song">).
 * Their defaults: macro_defaults, from SEQ 0o's mix_cell_defaults on stock's last song cell default (FUN_08093f20,
 * cell type 31 only, bl store_add @0x08094500; Roi's OK 2026-12-09 to chain there). That store holds 64 entries;
 * stock adds 7, the mixer 1, we 16 (a value and its A / B snapshots per macro). A project saved before the macros loads with them at 0.
 */
#include <stdint.h>

#include "macro.h"

typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
#define fw_register_num ((register_num_fn)(0x0808c12cu | 1u))
typedef void (*store_add_fn)(void *store, int param, int value);
#define fw_store_add    ((store_add_fn)(0x08093ef6u | 1u))
#define TYPE_PCT        8                         /* 0 .. 1000 shown as 0 .. 100.0 %, as Depth / Clip in comp.c */

static const uint16_t macro_id[MACROS] = {P_MACRO1, P_MACRO2, P_MACRO3, P_MACRO4,
                                          P_MACRO5, P_MACRO6, P_MACRO7, P_MACRO8};
static const uint16_t ab_id[MACROS] = {MACRO_AB_IDS};
static const char macro_label[MACROS][9] = {"Macro 1:", "Macro 2:", "Macro 3:", "Macro 4:",
                                            "Macro 5:", "Macro 6:", "Macro 7:", "Macro 8:"};
static const char macro_xml[MACROS][7] = {"macro1", "macro2", "macro3", "macro4",
                                          "macro5", "macro6", "macro7", "macro8"};

static const char ab_xml[MACROS][9] = {"macroab1", "macroab2", "macroab3", "macroab4",
                                       "macroab5", "macroab6", "macroab7", "macroab8"};

void macro_register(void *table)                  /* from comp_register, with the other registrations */
{
    for (int i = 0; i < MACROS; i++) {
        fw_register_num(table, macro_id[i], TYPE_PCT, macro_label[i], MACRO_MIN, MACRO_MAX, macro_xml[i]);
        fw_register_num(table, ab_id[i], TYPE_PCT, macro_label[i], 0, MACRO_AB_MAX, ab_xml[i]);   /* on no screen */
    }
}

/* The song cell's defaults (stock FUN_08093f20, cell type 31), after SEQ 0o's Out 4 mask: comp.c's mix_cell_defaults,
   the one hook @0x08094500, calls this. 7 stock + 1 Out 4 + 8 + 8 = 24 of the store's 64 entries. */
void macro_defaults(void *store)
{
    for (int i = 0; i < MACROS; i++) {
        fw_store_add(store, macro_id[i], MACRO_DEF);
        fw_store_add(store, ab_id[i], 0);
    }
}

typedef const void *(*xml_child_fn)(const void *node, const char *name);
#define fw_first_child ((xml_child_fn)(0x08049ea4u | 1u))
int b2_live(void);
uint8_t *master_block(void);

/* Hook at 0x08097028 (FUN_08096ad8: FirstChildElement(doc_el, "session") after all <cell>s).
   Runs only on Load Preset (cmd 0x22) or direct test calls (cmd 0), never on Pack (0x23) / Clean (0x24). */
const void *macro_xml_load_hook(const void *doc_el, const char *name)
{
    const void *session = fw_first_child(doc_el, name);
    uint8_t cmd = *(const volatile uint8_t *)(0x2401f508u + 0x14u);
    if (session && (cmd == 0u || cmd == 0x22u) && b2_live())
        macro_load_xml_b2(session, master_block());
    return session;
}

/*
 * Song screen bottom strip & Section INFO params — Bank 1 half.
 * Thin stand-ins guarded by b2_live(); all UI and math live in songstrip2.c (Bank 2).
 */
#include "songstrip.h"

#define FN(a) ((a) | 1u)

typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
typedef void (*tick_fn)(uint8_t *view, void *arg);
typedef int  (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef void (*touch_fn)(uint8_t *row, const void *pt, int a, int b);
typedef int  (*setting_fn)(void *cell, int param);
typedef void (*store_set_fn)(void *store, int param, int value);
typedef void (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);
typedef void (*sec_ticks_fn)(int64_t *out, uint8_t *app, int sec_idx);

#define fw_register_num  ((register_num_fn)FN(0x0808c12cu))
#define fw_register_list ((register_list_fn)FN(0x0808c0d8u))
#define fw_store_add     ((store_add_fn)FN(0x08093ef6u))
#define fw_store_set     ((store_set_fn)FN(0x08093eccu))
#define fw_setting       ((setting_fn)FN(0x08093e9cu))
#define fw_send          ((send_fn)FN(0x0804c59cu))
#define fw_sec_ticks     ((sec_ticks_fn)FN(0x0809b980u))
#define fw_song_tick     ((tick_fn)FN(0x080c26fcu))
#define fw_song_msg      ((msg_fn)FN(0x080c3540u))
#define fw_song_note     ((msg_fn)FN(0x080c3860u))
#define fw_row_down      ((touch_fn)FN(0x080c21b0u))
#define GUI_PTR          (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_SONG_OFF     0x59008u
#define TYPE_INT         1
#define APP_SEC_OFF      0x29c0u
#define APP_SEC_STRIDE   0x30u

uint8_t *master_block(void);
int b2_live(void);

static const char *const glide_names[SEC_GLIDE_MODES] = {
    "Off", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars"
};

void song_register(void *table)
{
    fw_register_num(table, P_SEC_DUR, TYPE_INT, "Duration:", 0, 256, "secdur");
    fw_register_num(table, P_SEC_BPM, TYPE_INT, "BPM:", 0, 300, "secbpm");
    fw_register_list(table, P_SEC_GLIDE, "BPM Glide:", glide_names, SEC_GLIDE_MODES, "secglide");
}

/* Replaces stock's single default for cell type 78 ("section") at 0x0809450c */
void song_sec_defaults(void *store, int param, int value)
{
    fw_store_add(store, param, value);           /* stock: 0xc3 (Play Count) = 1 */
    fw_store_add(store, P_SEC_D, 1);
    fw_store_add(store, P_SEC_N, 1);
    fw_store_add(store, P_SEC_DUR, 0);
    fw_store_add(store, P_SEC_BPM, 0);
    fw_store_add(store, P_SEC_GLIDE, 0);
}

void song_tick(uint8_t *view, void *arg)
{
    fw_song_tick(view, arg);
    uint8_t *mem = b2_live() ? master_block() : 0;
    if (mem)
        song2_tick(mem, view);
}

int song_msg(uint8_t *view, const uint16_t *msg)
{
    uint8_t *mem = b2_live() ? master_block() : 0;
    if (mem) {
        int r = song2_msg(mem, view, msg);
        if (r != SONG_STOCK)
            return r;
    }
    int r = fw_song_msg(view, msg);
    if (mem)
        song2_sync_vis(mem, view);
    return r;
}

int song_note(uint8_t *view, const uint16_t *msg)
{
    uint8_t *mem = b2_live() ? master_block() : 0;
    if (mem) {
        int r = song2_note(mem, view, msg);
        if (r != SONG_STOCK)
            return r;
    }
    int r = fw_song_note(view, msg);
    if (mem)
        song2_note_after(mem, view, msg);
    return r;
}

int song_key(unsigned key)
{
    uint8_t *mem = b2_live() ? master_block() : 0;
    return mem ? song2_key(mem, key) : 0;
}

void song_row_down(uint8_t *row, const void *pt, int a, int b)
{
    uint8_t *mem = b2_live() ? master_block() : 0;
    if (mem)
        song2_row_down(mem, row, pt);
    fw_row_down(row, pt, a, b);
}

/* Replaces stock bl 0x0809b980 at 0x0809c3f4 and 0x0809bb72.
   When section Duration > 0, returns polyrhythm ticks on the N:D grid; otherwise stock. */
void song_sec_ticks(int64_t *out, uint8_t *app, int sec_idx)
{
    if (b2_live() && sec_idx >= 0 && sec_idx < 32) {
        void *cell = app + APP_SEC_OFF + (uint32_t)sec_idx * APP_SEC_STRIDE;
        int dur = fw_setting(cell, P_SEC_DUR);
        if (dur > 0) {
            int d = fw_setting(cell, P_SEC_D);
            int n = fw_setting(cell, P_SEC_N);
            *out = song2_sec_ticks(d, n, dur, 1);
            return;
        }
    }
    fw_sec_ticks(out, app, sec_idx);
}

/* Replaces stock bl 0x08093ecc at 0x0809fde8 in the section setting-set handler. */
void song_sec_set(void *store, int param, int value)
{
    if (b2_live()) {
        song2_sec_set(store, param, value);
        return;
    }
    fw_store_set(store, param, value);
}

/* Replaces stock bl 0x0804c59c at 0x0809fdfa: do not forward Ratio D/N to 0x00020303 so seqcore
   does not double-scale or stall the Song sequence player. */
void song_sec_send(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer)
{
    if (param == P_SEC_D || param == P_SEC_N)
        return;
    fw_send(engine, cell, param, value, zero, layer);
}

void song_rows_fix(void *model, void *buf)
{
    if (b2_live())
        song2_rows_fix(model, buf);
}

void song_title_fix(void *model, uint8_t *info)
{
    uint8_t *mem = master_block();
    if (mem && b2_live()) {
        uint8_t *gui = GUI_PTR;
        song2_title_fix(mem, model, info, gui ? gui + GUI_SONG_OFF : 0);
    }
}

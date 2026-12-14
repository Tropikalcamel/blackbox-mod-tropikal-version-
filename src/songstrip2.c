/*
 * Song screen bottom strip, double-tap name Rename, Section INFO polyrhythm snapping & ticker,
 * and GUI-task per-scene BPM / BPM Glide — Bank 2.
 * Calls only stock firmware and strip2.c (STRIP_B2); never calls into Bank 1 (test_bank2.py).
 */
#define STRIP_B2
#include "songstrip.h"

#define FN(a) ((a) | 1u)

typedef int         (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef void        (*view_fn)(uint8_t *view);
typedef int64_t     (*ldiv_fn)(int64_t num, int64_t den);
typedef int         (*setting_fn)(const void *store, int param);
typedef void        (*store_set_fn)(void *store, int param, int value);
typedef void        (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);
typedef void        (*app_fn)(uint8_t *app);
typedef int         (*app_bool_fn)(uint8_t *app);
typedef void        (*ticks_get_fn)(int64_t *out, uint8_t *engine);
typedef const char *(*cell_name_fn)(const void *cell);

#define fw_song_msg     ((msg_fn)FN(0x080c3540u))
#define fw_song_layout  ((view_fn)FN(0x080c2654u))
#define fw_ldiv         ((ldiv_fn)FN(0x080c8494u))
#define fw_setting      ((setting_fn)FN(0x08093e9cu))
#define fw_store_set    ((store_set_fn)FN(0x08093eccu))
#define fw_send         ((send_fn)FN(0x0804c59cu))
#define fw_song_rebuild ((app_fn)FN(0x0809c2c8u))
#define fw_is_song_mode ((app_bool_fn)FN(0x0809b798u))
#define fw_is_playing   ((app_bool_fn)FN(0x0804ca98u))
#define fw_get_ticks    ((ticks_get_fn)FN(0x0804ca68u))

#define APP             ((uint8_t *)0x24020088u)
#define ENGINE          ((uint8_t *)0x2400a9c0u)
#define APP_SCREEN      0x8ca4u
#define SCR_SONG        0x2du
#define APP_SEC_OFF     0x29c0u
#define APP_SEC_STRIDE  0x30u
#define APP_CLOCK_STORE 0x3038u
#define APP_ACTIVE_SEC  0x20u
#define APP_SEC_START   0xeab0u
#define P_GLOBAL_BPM    0x84
#define P_SEC_COUNT     0xc1
#define CELL_CLOCK      0x10400u

#define VIEW_ROW0       0x34u
#define ROW_STRIDE      0x7f8u
#define ROW_COUNT       32
#define ROW_INDEX       0x7a0u
#define VIEW_SCROLL_R   0x10680u                 /* scroll container rect {x, y, w, h} */
#define VIEW_SEL        0x12180u                 /* u32 selected section index */
#define VIEW_MODE       0x12194u                 /* u8: 0=list, 1=Edit, 2=Sequences, 3=Pads */
#define NAME_MAX_X      120                      /* left of the two 4x4 grids on SectionRow */

static struct songstrip *state(uint8_t *mem)
{
    return (struct songstrip *)(mem + SONGSTRIP_OFFSET);
}

static void ensure_init(struct songstrip *s)
{
    if (s->init_magic == SONG_BPM_MAGIC)
        return;
    s->strip_magic = 0;
    s->view = 0;
    s->copied = 0;
    s->hidden = 0;
    s->last_row_ms = 0;
    s->last_row_idx = -1;
    s->last_bpm_ms = 0;
    s->cur_bpm = 0.0f;
    s->start_bpm = 0.0f;
    s->target_bpm = 0.0f;
    s->glide_pos = 0;
    s->glide_len = 0;
    s->active_sec = -1;
    s->init_magic = SONG_BPM_MAGIC;
}

static void send_stock_action(uint8_t *view, uint16_t act_id)
{
    uint16_t m[12];
    for (int i = 0; i < 12; i++)
        m[i] = 0;
    m[0] = 2;                                    /* release click, as EDIT menu items send */
    m[6] = act_id;
    fw_song_msg(view, m);
}

static void sync_vis(struct songstrip *s, uint8_t *view)
{
    uint8_t hide = view[VIEW_MODE] != 0 ? 1u : 0u;
    if (hide != s->hidden) {
        s->hidden = hide;
        strip_hide_all(s->btn, SB_BUTTONS, hide);
    }
}

static void build(struct songstrip *s, uint8_t *view)
{
    static const char *const names[SB_BUTTONS] = {"Add", "Copy", "Clear", "Grab"};
    ensure_init(s);
    int32_t *sr = (int32_t *)(view + VIEW_SCROLL_R);
    sr[0] = 0; sr[1] = STRIP_H; sr[2] = 320; sr[3] = 180 - STRIP_H;
    for (int i = 0; i < ROW_COUNT; i++) {
        uint8_t *row = view + VIEW_ROW0 + (uint32_t)i * ROW_STRIDE;
        static const uint32_t offs[3] = {0x7a8u, 0x3d4u, 0x788u};
        for (int k = 0; k < 3; k++) {
            int32_t *cr = (int32_t *)(row + offs[k]);
            cr[0] = 0; cr[1] = STRIP_H; cr[2] = 320; cr[3] = 180 - STRIP_H;
        }
    }
    fw_song_layout(view);

    strip_buttons(view, s->btn, SB_BUTTONS, SB_ID_FIRST, names);
    strip_place(s->btn, SB_BUTTONS, 0, 0);
    for (int i = 0; i < SB_BUTTONS; i++)
        strip_front(view, s->btn[i]);
    for (int i = 0; i < SB_BUTTONS; i++) {
        s->tap[i].down = 0;
        s->tap[i].last = 0;
    }
    s->copied = 0;
    s->hidden = 0;
    s->last_row_ms = 0;
    s->last_row_idx = -1;
    s->view = view;
    s->strip_magic = SONGSTRIP_MAGIC;
    sync_vis(s, view);
}

void song2_tick(uint8_t *mem, uint8_t *view)
{
    struct songstrip *s = state(mem);
    ensure_init(s);
    if (s->strip_magic != SONGSTRIP_MAGIC || s->view != view)
        build(s, view);
    else
        sync_vis(s, view);
}

void song2_sync_vis(uint8_t *mem, uint8_t *view)
{
    struct songstrip *s = state(mem);
    if (s->init_magic == SONG_BPM_MAGIC && s->strip_magic == SONGSTRIP_MAGIC && s->view == view)
        sync_vis(s, view);
}

int song2_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct songstrip *s = state(mem);
    if (s->init_magic != SONG_BPM_MAGIC || s->strip_magic != SONGSTRIP_MAGIC || s->view != view)
        return SONG_STOCK;
    uint16_t type = msg[0];
    if (type != 1 && type != 2)
        return SONG_STOCK;
    uint32_t id = *(const uint32_t *)(msg + 6);
    if (id < SB_ID_FIRST || id > SB_ID_LAST)
        return SONG_STOCK;

    int b = (int)(id - SB_ID_FIRST);
    uint32_t now = strip_now();
    if (type == 1) {
        strip_down(&s->tap[b], now);
        return 0;
    }

    /* Release (type 2) */
    if (b == SB_ADD) {
        send_stock_action(view, SONG_ACT_ADD);
    } else if (b == SB_COPY) {
        if (!s->copied) {
            send_stock_action(view, SONG_ACT_COPY);
            s->copied = 1;
            strip_label(s->btn[SB_COPY], "Paste");
            strip_pressed(s->btn[SB_COPY], 1);
            s->tap[SB_COPY].last = now;
        } else if (strip_double(&s->tap[SB_COPY], now)) {
            send_stock_action(view, SONG_ACT_CUT);
            s->copied = 1;
            strip_label(s->btn[SB_COPY], "Paste");
            strip_pressed(s->btn[SB_COPY], 1);
        } else {
            send_stock_action(view, SONG_ACT_PASTE);
            s->copied = 0;
            strip_label(s->btn[SB_COPY], "Copy");
            strip_pressed(s->btn[SB_COPY], 0);
        }
    } else if (b == SB_CLEAR) {
        if (strip_long(&s->tap[SB_CLEAR], now))
            send_stock_action(view, SONG_ACT_DEL);
        else
            send_stock_action(view, SONG_ACT_CLEAR);
    } else if (b == SB_GRAB) {
        send_stock_action(view, SONG_ACT_GRAB);
    }
    return 0;
}

void song2_row_down(uint8_t *mem, uint8_t *row, const void *pt)
{
    struct songstrip *s = state(mem);
    if (s->init_magic != SONG_BPM_MAGIC || s->strip_magic != SONGSTRIP_MAGIC || !s->view)
        return;
    int32_t x = ((const int32_t *)pt)[0];
    if (x >= NAME_MAX_X) {
        s->last_row_idx = -1;
        return;
    }
    int32_t idx = *(const int32_t *)(row + ROW_INDEX);
    uint32_t now = strip_now();
    if (idx == s->last_row_idx && s->last_row_ms && (uint32_t)(now - s->last_row_ms) < 400u) {
        s->last_row_idx = -1;
        s->last_row_ms = 0;
        *(int32_t *)(s->view + VIEW_SEL) = idx;
        send_stock_action(s->view, SONG_ACT_RENAME);
    } else {
        s->last_row_idx = idx;
        s->last_row_ms = now;
    }
}

static unsigned ratio_unit(unsigned d, unsigned n)
{
    if (d < 1) d = 1;
    if (n < 1) n = 1;
    unsigned a = d, b = n;
    while (b) {
        unsigned t = a % b;
        a = b;
        b = t;
    }
    return a ? d / a : 1u;
}

static int snap_dur(unsigned unit, int val, int old)
{
    if (val <= 0)
        return 0;                                /* 0 = Auto */
    if (unit <= 1)
        return val > 256 ? 256 : val;
    int u = (int)unit;
    int top = (int)(256u - 256u % unit);
    if (val < old && val < u)
        return 0;                                /* stepping down below 1 unit returns to Auto */
    int c = val > old ? (val + u - 1) / u * u : val / u * u;
    return c < u ? u : c > top ? top : c;
}

void song2_sec_set(void *store, int param, int value)
{
    if (param == P_SEC_DUR) {
        int old = fw_setting(store, P_SEC_DUR);
        int d = fw_setting(store, P_SEC_D);
        int n = fw_setting(store, P_SEC_N);
        int sn = snap_dur(ratio_unit((unsigned)(d > 0 ? d : 1), (unsigned)(n > 0 ? n : 1)), value, old);
        fw_store_set(store, P_SEC_DUR, sn);
        fw_song_rebuild(APP);
        return;
    }
    if (param == P_SEC_D || param == P_SEC_N) {
        fw_store_set(store, param, value);
        int d = fw_setting(store, P_SEC_D);
        int n = fw_setting(store, P_SEC_N);
        int dur = fw_setting(store, P_SEC_DUR);
        if (dur > 0) {
            int sn = snap_dur(ratio_unit((unsigned)(d > 0 ? d : 1), (unsigned)(n > 0 ? n : 1)), dur, dur);
            if (sn != dur)
                fw_store_set(store, P_SEC_DUR, sn);
        }
        fw_song_rebuild(APP);
        return;
    }
    fw_store_set(store, param, value);
}

int64_t song2_sec_ticks(int ratio_d, int ratio_n, int duration, int repeats)
{
    if (duration <= 0)
        return 0;
    if (ratio_d < 1) ratio_d = 1;
    if (ratio_n < 1) ratio_n = 1;
    if (repeats < 1) repeats = 1;
    int64_t num = (int64_t)duration * 960 * (int64_t)ratio_n * (int64_t)repeats;
    int64_t den = (int64_t)ratio_d;
    return fw_ldiv(2 * num + den, 2 * den);
}

float song2_bpm_step(uint8_t *mem, float current_bpm, int target_bpm, int glide_mode, int n_frames)
{
    struct songstrip *s = state(mem);
    ensure_init(s);
    if (target_bpm < 20 || target_bpm > 300)
        return current_bpm;
    float tgt = (float)target_bpm;
    if (glide_mode <= 0 || glide_mode >= SEC_GLIDE_MODES) {
        s->glide_len = 0;
        s->cur_bpm = tgt;
        return tgt;
    }
    if (s->target_bpm != tgt || s->glide_len == 0) {
        static const float bars[SEC_GLIDE_MODES] = {0.0f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
        float start = current_bpm > 20.0f ? current_bpm : tgt;
        float sec_per_bar = 240.0f / start;      /* 4 beats at start BPM */
        s->start_bpm = start;
        s->target_bpm = tgt;
        s->cur_bpm = start;
        s->glide_pos = 0;
        s->glide_len = (uint32_t)(bars[glide_mode] * sec_per_bar * 48000.0f);
        if (s->glide_len < 1u)
            s->glide_len = 1u;
    }
    s->glide_pos += (uint32_t)(n_frames > 0 ? n_frames : 0);
    if (s->glide_pos >= s->glide_len) {
        s->glide_pos = s->glide_len;
        s->cur_bpm = s->target_bpm;
        return s->target_bpm;
    }
    float frac = (float)s->glide_pos / (float)s->glide_len;
    s->cur_bpm = s->start_bpm + (s->target_bpm - s->start_bpm) * frac;
    return s->cur_bpm;
}

void song2_rows_fix(void *model, void *buf)
{
    uint8_t *b = (uint8_t *)buf;
    uint32_t count = *(const uint32_t *)b;
    if (count > 32)
        count = 32;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *e = b + 4 + i * 12;
        uint16_t pid = *(const uint16_t *)e;
        if (pid == P_SEC_BPM && *(const int32_t *)(e + 8) == 0) {
            int cur = fw_setting((const uint8_t *)model + APP_CLOCK_STORE, P_GLOBAL_BPM);
            *(int32_t *)(e + 8) = (cur >= 20 && cur <= 300) ? cur : 120;
        }
    }
}

void song2_title_fix(uint8_t *mem, void *model, uint8_t *info, uint8_t *song_view)
{
    uint8_t *app = (uint8_t *)model;
    struct songstrip *s = state(mem);
    ensure_init(s);

    /* 1. Show selected scene name as title when Sequences / Pads overlay is open on Song screen
          (read cell->get_name() directly as stock 0x0809bb52 does: zero stack buffer). */
    if (song_view && app[APP_SCREEN] == SCR_SONG && song_view[VIEW_MODE] >= 2) {
        int sec = *(const int32_t *)(song_view + VIEW_SEL);
        int cnt = fw_setting(app + APP_CLOCK_STORE, P_SEC_COUNT);
        if (sec >= 0 && sec < 32 && sec < cnt) {
            const void *cell = app + APP_SEC_OFF + (uint32_t)sec * APP_SEC_STRIDE;
            const uint32_t *vt = *(const uint32_t *const *)cell;
            const char *nm = vt ? ((cell_name_fn)vt[2])(cell) : 0;
            if (nm && nm[0]) {
                int i = 0;
                for (; i < 23 && nm[i]; i++)
                    info[8 + i] = (uint8_t)nm[i];
                info[8 + i] = 0;
            }
        }
    }

    /* 2. Drive per-scene BPM / BPM Glide (stock 0x10400/0x84) & update N:D bar:beat ticker while Song plays */
    uint32_t now_ms = strip_now();
    uint32_t dt_ms = s->last_bpm_ms ? (uint32_t)(now_ms - s->last_bpm_ms) : 0u;
    if (dt_ms > 500u)
        dt_ms = 500u;
    s->last_bpm_ms = now_ms;

    if (fw_is_song_mode(app) && fw_is_playing(ENGINE)) {
        int sec = *(const int32_t *)(app + APP_ACTIVE_SEC);
        if (sec >= 0 && sec < 32) {
            const void *cell = app + APP_SEC_OFF + (uint32_t)sec * APP_SEC_STRIDE;
            int bpm = fw_setting(cell, P_SEC_BPM);
            int glide = fw_setting(cell, P_SEC_GLIDE);
            if (sec != s->active_sec) {
                s->active_sec = sec;
                s->glide_len = 0;
            }
            if (bpm >= 20 && bpm <= 300) {
                int cur_i = fw_setting(app + APP_CLOCK_STORE, P_GLOBAL_BPM);
                float cur_f = s->cur_bpm >= 20.0f && s->glide_len ? s->cur_bpm : (float)(cur_i >= 20 && cur_i <= 300 ? cur_i : 120);
                float next = song2_bpm_step(mem, cur_f, bpm, glide, (int)(dt_ms * 48u));
                int ibpm = (int)(next + 0.5f);
                if (ibpm < 20) ibpm = 20;
                if (ibpm > 300) ibpm = 300;
                if (ibpm != cur_i) {
                    fw_store_set(app + APP_CLOCK_STORE, P_GLOBAL_BPM, ibpm);
                    fw_send(ENGINE, CELL_CLOCK, P_GLOBAL_BPM, ibpm, 0, 0);
                }
            } else {
                s->glide_len = 0;
            }

            int d = fw_setting(cell, P_SEC_D);
            int n = fw_setting(cell, P_SEC_N);
            int dur = fw_setting(cell, P_SEC_DUR);
            if (d >= 1 && n >= 1 && (d != n || dur > 0)) {
                int64_t now = 0;
                fw_get_ticks(&now, ENGINE);
                int64_t start = *(const int64_t *)(app + APP_SEC_START);
                int64_t rel = now - start;
                if (rel < 0)
                    rel = 0;
                int64_t beats = fw_ldiv(rel * (int64_t)d, 960 * (int64_t)n);
                int64_t bar = fw_ldiv(beats, (int64_t)d);
                int64_t beat = beats - bar * (int64_t)d;
                *(int32_t *)(info + 0) = (int32_t)bar;
                *(int32_t *)(info + 4) = (int32_t)beat;
            }
            return;
        }
    }
    s->active_sec = -1;
    s->glide_len = 0;
}

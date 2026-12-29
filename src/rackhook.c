/*
 * Bank 1 stand-ins of the drum rack (rack.h). Each one asks bank 2 first and else makes the stock call it replaced.
 */
#include "rack.h"

#define FN(addr) ((addr) | 1u)
int b2_live(void);
uint8_t *master_block(void);

/* The note's sample (BL 0x08055054 @0x080588ca), through rack_zone in rack_thunk.S: out = &voice[0xc], pad = the pad */
int rack_zone_c(const uint32_t *table, uint32_t pad_id, int note, int vel, uint8_t *pad, void **out)
{
    int mine = 0;
    void *e = b2_live() ? rack_zone_b2(master_block(), table, pad_id, note, pad, (uint8_t *)out - 0xc, &mine) : 0;
    if (!mine)
        return ((int (*)(const uint32_t *, uint32_t, int, int, void **))FN(0x08055054))(table, pad_id, note, vel, out);
    if (e)
        *out = e;
    return e != 0;
}

/* The browser gives the pad a sample (0x080a0ac8; multi = 1: Load All, path = its folder) */
void rack_load(uint8_t *app, const char *path, const void *ref, int multi)
{
    if (!b2_live() || !rack_load_b2(master_block(), app, path, ref, multi))
        ((void (*)(uint8_t *, const char *, const void *, int))FN(0x080a0ac8))(app, path, ref, multi);
}

/* Load All, one file or (path 0) the end (0x0809b3d8) */
int rack_all(uint8_t *app, const char *path, const void *ref, int i)
{
    if (b2_live() && rack_all_b2(master_block(), ref))
        return 1;
    return ((int (*)(uint8_t *, const char *, const void *, int))FN(0x0809b3d8))(app, path, ref, i);
}

/* The browser's preview is about to empty this pad (rack_preview in rack_thunk.S): 1 = it is the rack, leave it */
int rack_keep(uint32_t pad_id)
{
    return b2_live() && rack_keep_b2(master_block(), pad_id);
}

/* The KEYS button (0x080a3286) opens the piano (0x2b) first, the grid (0x31) when pressed again: the rack has only its grid of slots */
void rack_keys_page(uint8_t *app, int screen, int a, int b)
{
    if (screen == 0x2b && b2_live() && rack_keys_b2(master_block(), app))
        screen = 0x31;
    if (screen == 0x31 && app[0x8ca4] == 0x31)
        return;                             /* there already */
    ((void (*)(uint8_t *, int, int, int))FN(0x0809eaec))(app, screen, a, b);
}

/* The Waveform screen's message handler (vtable word 0x080f0034) */
int rack_wave_msg(uint8_t *view, const uint16_t *msg)
{
    if (b2_live() && rack_wave_msg_b2(master_block(), view, msg))
        return 0;
    return ((int (*)(uint8_t *, const uint16_t *))FN(0x080a66dc))(view, msg);
}

/* A sequence note moved to the nearest note of the Keys scale (0x0806e960), when it is recorded (0x0805c82a, its end 0x0805c986) and
   when it plays (0x0805d2a4), through rack_snap_* in rack_thunk.S. The rack's notes name slots: they stay, or the note lands on
   a key without a slot and is silent. */
int rack_snap_c(const void *scale, int note, unsigned chan)
{
    if (note > 0 && (chan & 0x100u) && b2_live() && rack_event_b2(master_block(), chan))
        return note;
    return ((int (*)(const void *, int))FN(0x0806e960))(scale, note);
}

/*
 * Instrument files, \INSTRUMENTS\<name>.ins (Roi, LXR 1j): one pad with everything that is set on it, or one slot of a kit.
 *
 *   BBINS 1
 *   type 3                          the pad's kind as stock counts it: 3 = with a sample, 76 = without (an LXR pad made on an empty one)
 *   file \KIT\KICK.wav              where the sample lies (it is not copied); a multisample: its folder's name
 *   set gaindb -3000                a setting, by the name it has in preset.xml; LXR model and knobs too
 *   mod pitch lfo1 0 250            a modulation slot: target, source (or #code), slot, amount
 *   slice 0 4800 9600               slice starts, up to eight a line
 *   goat tune 260                   a GOAT pad's drum, one number a line; a stroke's four in a row (goat.c)
 *   choke 1                         a kit slot's; a pad leaves it out
 *   asset \KIT\C2.wav               a multisample's file; the `set` lines after it are its own
 *
 * A setting this version does not know is skipped, one the file does not have keeps its default. The pad is put together in
 * stock's Copy buffer and then given to stock's Paste (a pad with a sample) or put on the pad here (LXR), so nothing changes
 * before the whole file was read and its sample found. What was copied with stock's Copy is gone afterwards.
 * The keyboard, the browser and the reading and writing are the kits' (rack.c).
 */
#ifndef INSTR_H
#define INSTR_H
#include <stdint.h>
#include "dyn.h"
#include "lxr_engine.h"
#include "goat.h"

#define IN_MAGIC     0x31534e49u     /* "INS1" */
#define IN_PAD       0xffu           /* `slot`: the whole pad */

struct in_state {
    uint32_t magic;
    uint8_t btn[2][0xa0];            /* the kits' "Save slot", "Load slot" */
    uint8_t q, slot;                 /* the pad, and its slot or IN_PAD */
    uint8_t from;                    /* the screen Load was asked on */
    uint8_t ui_one, ui_q, ui_low;    /* the Waveform page: the pad is a single one with something on it; which; the entries' row */
    uint8_t rows_clean, choke;
    uint8_t phase, voice;            /* the writer's place; the reader's LXR model (0 = none) */
    uint16_t at, sub;
    int16_t row;                     /* the reader: -1 = the pad's settings, else the sample row being filled */
    int16_t k[P_LXR_COUNT];
    uint16_t name_at;                /* the pad and slot `name` belongs to, + 1 */
    char name[32];                   /* the last one saved or loaded there: offered again */
    uint8_t ui_goat;                 /* the Waveform page shows a GOAT pad: only the Model knob */
    uint8_t goat_page, goat_stroke;  /* the GOAT tab: its page, and the stroke of its Hit and Exc pages */
    uint8_t load_on, load_say;       /* that tab's file button is built; what it says for a while (rack.c LOADED_) */
    uint32_t load_until;
    uint8_t pitch[0xa0];             /* that tab's sixth button */
    uint8_t load[0xa0];              /* the button: the stroke's pulse file, a tap opens the browser */
    uint8_t lotar_page, _lpad;       /* LOTAR tab sub-page (0..5, matching GOAT) */
    uint16_t lotar_known;            /* bitmask: pad q has a Lotar patch in goat_keep.p[q] */
    volatile uint16_t lotar_hits;    /* live probe: insert_cmd_b2 note-ons received for Lotar */
    volatile uint16_t lotar_peak;    /* live probe: last block peak * 100 from lotar_render */
};
_Static_assert(sizeof(struct in_state) <= IN_BYTES, "in_state exceeds its part of the permanent block");
#define IN(mem)      ((struct in_state *)((mem) + IN_OFFSET))

/* GUI task, bank 2 */
struct in_state *in_get(uint8_t *mem);
const struct goat_patch *in_drum(uint8_t *mem, unsigned q); /* a GOAT pad's drum, also while it waits for its block */
int in_single(uint8_t *mem, unsigned q);                    /* pad q is no kit and has a sample or an LXR sound */
void in_name(uint8_t *mem, char *out, unsigned size);       /* the name to offer for q / slot */
void in_keep(uint8_t *mem, const char *path);                /* "\INSTRUMENTS\Name.ins": the name from now on */
void in_write_start(uint8_t *mem);
unsigned in_write(uint8_t *mem, char *to, unsigned size);   /* the next line; 0 = there is none left */
void in_read_start(uint8_t *mem);
void in_read(uint8_t *mem, const char *line);               /* one line, without its end */
const char *in_wrong(uint8_t *mem);                         /* what does not fit the pad or slot, 0 = it fits */
int in_sample(uint8_t *mem, char *out, unsigned size);      /* 1 = the file to look for before it is loaded */
void in_apply_pad(uint8_t *mem);
void in_apply_slot(uint8_t *mem);                           /* the settings; a sample is loaded by rack.c */
#endif

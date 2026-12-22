/*
 * MUT: a note's alternative pitch and the chance it plays instead of the note's own (like a p-lock with a chance).
 * Original 1010music Blackbox, firmware 3.1.9.
 *
 * Kept in the note event's +0x16 halfword (silayer: stock uses it only on scene items, a note has 0 there; stock's
 * list, edit and resend paths copy the whole 0x18-byte record, read from disassembly):
 *   bits 0 .. 6   chance, 1 .. 100 %; 0 = off
 *   bits 7 .. 13  offset in semitones from the note's own pitch, signed 7 bits; 0 = off
 *   bits 14 .. 15 spare, 0
 * Saved as the note's "mut" attribute (the raw halfword, savexml.c), read back by seqmod_ratchet_load. Stock ignores
 * the attribute and plays the note's own pitch. Played by mut_pitch (mut.c, bank 2) at the note player's scale snap
 * (bl 0x0806e960 @0x0805d2a4, seqmod_mut_thunk): the alternative stays in the sequence's Keys scale.
 */
#ifndef MUT_H
#define MUT_H

#define MUT_FIELD          0x16
#define MUT_CHANCE(m)      ((unsigned)(m) & 0x7fu)
#define MUT_OFFSET(m)      ((int)(int16_t)(uint16_t)((unsigned)(m) << 2) >> 9)
#define MUT_PACK(off, ch)  ((uint16_t)(((unsigned)(ch) & 0x7fu) | ((unsigned)(off) & 0x7fu) << 7))
#define MUT_OFFSET_MAX     24        /* the box's range, +-2 octaves; the field holds -64 .. 63 */
#define MUT_VALID(m)       ((unsigned)(m) < 0x4000u && MUT_CHANCE(m) >= 1u && MUT_CHANCE(m) <= 100u \
                            && MUT_OFFSET(m) != 0)

int mut_pitch(unsigned m, int pitch);   /* mut.c, bank 2 */

#endif

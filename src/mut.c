/*
 * MUT, the roll (bank 2: seqmod_mut_pitch calls in only when b2_live()). See mut.h. Original 1010music Blackbox,
 * firmware 3.1.9.
 *
 * pitch is what stock's note player is about to snap to the scale: the note's pitch + the sequence's pitch modulation.
 * With the note's chance the offset is added. The roll is stock's rand(), as the player's own PLAY roll.
 * The result stays a MIDI note, 0 .. 127 (0 = the pad's own note is decided by the player from the event's pitch, not
 * from this, 0x0805d2a8).
 */
#include <stdint.h>
#include "mut.h"

typedef int (*rand_fn)(void);
#define fw_rand ((rand_fn)(0x080c89d4u | 1u))

int mut_pitch(unsigned m, int pitch)
{
    if (!MUT_VALID(m) || (unsigned)fw_rand() % 100u >= MUT_CHANCE(m))
        return pitch;
    int p = pitch + MUT_OFFSET(m);
    return p < 0 ? 0 : p > 127 ? 127 : p;
}

/*
 * Slice numbers on the piano roll's keys. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Stock: a Keys sequence plays its Play Pad (param 0xb9); on a Slicer pad key C2 (note 36) plays slice 1, one slice
 * per semitone (the engine: note - 36, FUN_08065908). The roll's key strip only names the C keys, so a note laid down
 * on a Slicer pad cannot be read across to its chop. Now, when the Play Pad is a Slicer (ChopShop included: it is a
 * Slicer underneath), every key that has a slice carries the slice's number where the key's label goes, and reads as
 * a white key (asked 10-28: all numbers look the same; a black key with a slice is repainted white inside the
 * row lines, so the separators between keys stay). Keys without a slice stay stock, which shows where the chops end. On a C key stock's octave label stays when the number fits beside it (C2 + "1"); otherwise the
 * number takes the label's place. Nothing below C2 or above the last slice; Pads / MIDI sequences and other pad
 * types are untouched. A key with a slice reads white at every zoom (3.5.l); the numbers come once the
 * rows average 9 px (the 8 px font fits), on every such key at that zoom (3.5.k skipped single 9 px rows: holes).
 *
 * How: the roll widget (view + 0x38, vtable 0x080f13dc, draw FUN_080bc974) ends its draw with the children draw
 * FUN_080aeaf8 (bl @0x080bd024), on both the full and the partial path. The hook runs there: on a full draw (dc[0])
 * it goes over the rows the way the key strip did (y bounds roll + 0xa944, row count + 0xa040, note FUN_080babf6,
 * which also covers Fold), then hands on to the children draw as stock did, so the notes still draw over everything.
 * The pad is the one the view itself shows in its pad picker: view + 0xb49c, set from Play Pad on every refresh
 * (msg 0x66, FUN_080c130c), with view + 0xf5e1 = MIDI (the pad is then 0) and roll + 0xae74 = Pads.
 * Text: stock's 6 x 8 font through FUN_0808f23c in colour 2 on key colour 15, as stock's white-key labels (palette
 * indices, so the themes apply); an erased label is refilled in 15.
 * Cost: none on the audio side. GUI: per full roll draw one cell lookup + per row a note lookup, and for keys with a
 * slice one snprintf + one text draw (only the rows the roll lays out).
 */
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef void (*children_fn)(uint8_t *widget, const uint8_t *dc);
#define fw_children ((children_fn)FN(0x080aeaf8))

int b2_live(void);                                      /* cpu.c */
void slice_keys_b2(uint8_t *roll, uint32_t ctx);        /* pianoslice2.c: bank 2 not live = no numbers, stock's keys */

/* Replaces the roll draw's children draw (bl @0x080bd024 in FUN_080bc974). */
void pianoslice_children(uint8_t *roll, const uint8_t *dc)
{
    if (dc[0] && b2_live())
        slice_keys_b2(roll, *(const uint32_t *)(dc + 4));
    fw_children(roll, dc);
}

/*
 * Macro 7 / 8 as modulation sources macrox / macroy (Roi 2026-12-09, M1; macro.h). Bank 1: audio task, calls nothing.
 *
 * The engine's global "mod slot set" handler (FUN_080519e0; r0 = the engine, r2 = the source code, r5 the
 * destination, r6 the slot, r7 the pad, r8 the amount) gives codes 0x0f .. 0x18 a source object out of its 4 x 5
 * table and attaches it at 0x08051a1e (r1 = the object's offset in the engine, r4 the one used when the amount is
 * 0x1000). Codes above 0x17 go to 0x08051a86: `lsls r3, r2, #16; bpl 0x08051abc` - bit 15 (MIDI CC) on to
 * 0x08051a8a, 0x18 to its object, anything else detached; macrox / macroy (0x1e / 0x1f) are dropped there.
 * That 4-byte pair becomes `b.w macro_src_thunk`: 0x1e / 0x1f take the two table entries no code uses (macro.h
 * MACRO_X_OBJ / MACRO_Y_OBJ) and join stock at 0x08051a1e; every other code runs stock's pair as it was.
 * r3 is dead on every path out (0x08051a1e and 0x08051a8a set it, 0x08051abc / ac0 do not read it); r4 is the
 * handler's own (pushed).
 */
    .syntax unified
    .thumb
    .text

    .global macro_src_thunk
    .thumb_func
    .type macro_src_thunk, %function
macro_src_thunk:
    cmp     r2, #0x1e
    beq     1f
    cmp     r2, #0x1f
    beq     2f
    lsls    r3, r2, #16              /* stock's pair */
    ldr     r3, =0x08051a8b          /* (ldr leaves the flags) */
    bmi     3f
    ldr     r3, =0x08051abd
3:  bx      r3
1:  movw    r1, #0xd678              /* MACRO_X_OBJ */
    b       4f
2:  movw    r1, #0xd6dc              /* MACRO_Y_OBJ */
4:  mov     r4, r1
    ldr     r3, =0x08051a1f
    bx      r3
    .ltorg

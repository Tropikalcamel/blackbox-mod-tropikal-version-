/*
 * Glide call sites (glide.c). Copyright notice for the mechanism: see glide.c / THIRD_PARTY.md.
 */
    .syntax unified
    .thumb
    .text

/* In place of `bl tune_ratio` (stock: bl FUN_0805f6b8, argument r0 = note - root) at the new-voice note-on (0x0805892a:
   r5 voice, r4 pad, r7 note) and the legato retune (0x0805864c: r6 voice, r4 pad, r3 note). Set the slide, then go on
   to tune_ratio with r0 as it was and r3 = the played note. */
    .global glide_start_thunk
    .thumb_func
    .type glide_start_thunk, %function
glide_start_thunk:
    push    {r0, lr}
    mov     r0, r5
    mov     r1, r4
    mov     r2, r7
    bl      glide_start
    pop     {r0, lr}
    mov     r3, r7              /* tune_ratio's 4th argument: the played note (PITCH 0f) */
    mov     r1, r4              /* ... its 2nd: the pad's engine object (PIT 3b) */
    b.w     tune_ratio

    .global glide_retune_thunk
    .thumb_func
    .type glide_retune_thunk, %function
glide_retune_thunk:
    push    {r0, r1, r3, lr}    /* r3 = the played note, kept for tune_ratio (PITCH 0f) */
    mov     r2, r3
    mov     r0, r6
    mov     r1, r4
    bl      glide_start
    pop     {r0, r1, r3, lr}
    mov     r1, r4
    b.w     tune_ratio

/* In place of `bl FUN_0805f6b8` on the second engine (Granular, MIDI single-sample, Slicer: 0x08065472, 0x080657fe): r4 = the pad's
   engine object, r3 = the played note */
    .global tune_ratio_b
    .thumb_func
    .type tune_ratio_b, %function
tune_ratio_b:
    mov     r1, r4
    b.w     tune_ratio

/* In place of bl FUN_0805f728 (2^x, x in s0) in the voice reader (0x080570b2, 0x0805743a): voice in r4. */
    .global glide_rate_thunk
    .thumb_func
    .type glide_rate_thunk, %function
glide_rate_thunk:
    mov     r0, r4
    b.w     glide_rate

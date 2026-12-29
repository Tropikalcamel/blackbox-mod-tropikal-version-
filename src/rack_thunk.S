/* In place of `bl FUN_08055054` in the voice start (0x080588ca; r4 = the pad object): its four arguments and the one on
   the stack, plus the pad, for rack_zone_c (rackhook.c). */
    .syntax unified
    .thumb
    .text
    .global rack_zone
    .thumb_func
    .type rack_zone, %function
rack_zone:
    ldr     r12, [sp]
    push    {r5, lr}
    push    {r4, r12}           /* the fifth argument: the pad; the sixth: out */
    bl      rack_zone_c
    add     sp, #8
    pop     {r5, pc}

/* In place of `bl 0x0804c3a8` (empty a pad: r0 = engine, r1 = pad) in the browser's preview, 0x080a1612 and 0x080a11d8. For the
   rack the rest of the preview on the pad is left out: back at the caller's end, 0x080a1656 (lr + 0x40) or 0x080a1214
   (lr + 0x38). Both callers keep nothing in r0 - r3 there. */
    .global rack_preview
    .thumb_func
    .type rack_preview, %function
rack_preview:
    push    {r0, r1, r4, lr}
    mov     r0, r1
    bl      rack_keep
    mov     r12, r0
    pop     {r0, r1, r4, lr}
    cmp     r12, #0
    bne     1f
    movw    r12, #0xc3a9
    movt    r12, #0x0804
    bx      r12
1:  tst     lr, #0x400                      /* 0x080a1617 has it, 0x080a11dd not */
    add     lr, lr, #0x38
    it      ne
    addne   lr, lr, #8
    bx      lr

/* In place of `bl 0x0806e960` (r0 = the pattern's scale, r1 = the note): the note's pad code goes along in r2. It lies in the
   recorder's message (0x0805c82a: r5 + 0x14; note end, 0x0805c986: r6 + 0x14) and in the player's event (0x0805d2a4: sp + 0x32).
   All three callers load r2 anew after the call. */
    .global rack_snap_on
    .thumb_func
    .type rack_snap_on, %function
rack_snap_on:
    ldrh    r2, [r5, #0x14]
    b.w     rack_snap_c
    .global rack_snap_off
    .thumb_func
    .type rack_snap_off, %function
rack_snap_off:
    ldrh    r2, [r6, #0x14]
    b.w     rack_snap_c
    .global rack_snap_play
    .thumb_func
    .type rack_snap_play, %function
rack_snap_play:
    ldrh.w  r2, [sp, #0x32]
    b.w     rack_snap_c

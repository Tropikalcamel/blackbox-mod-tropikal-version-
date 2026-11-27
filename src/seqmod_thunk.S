/*
 * Ratio N:D's two hooks into stock code (src/seqmod.c).
 */
    .syntax unified
    .thumb
    .text

/*
 * The sequence object's message loop, @0x0805ed64: `cmp r2, #0x49; bne.w 0x0805e5c8` (6 bytes) becomes
 * `b.w seqmod_msg_thunk; nop`. r2 = the param, r5 = the sequence object, the value at [sp + 0x28]. Duty Cycle (0x49)
 * goes on to stock's own handling at 0x0805ed6a, which uses r3 and r5 (r0 .. r2 are dead there); anything else goes
 * to seqmod_msg, then back to the loop's next message at 0x0805e5c8, as stock's bne did. The frame is 8-aligned
 * (push of 9 + sub 0x4c), so a C call is fine from here.
 */
    .global seqmod_msg_thunk
    .thumb_func
    .type seqmod_msg_thunk, %function
seqmod_msg_thunk:
    cmp     r2, #0x49
    bne     1f
    ldr     r1, =0x0805ed6b
    bx      r1
1:  mov     r0, r5
    mov     r1, r2
    ldr     r2, [sp, #0x28]
    bl      seqmod_msg
    ldr     r0, =0x0805e5c9
    bx      r0
    .ltorg

/*
 * The app's set handler, sequence branch, @0x0809fe48: `bl FUN_08093e9c` (r0 = the cell's layer 0 store, r1 = 0xc0)
 * reads the layer the param goes to; the caller keeps the param in r5, the value in r11 (stored and sent from there
 * right after) and the cell ref in r7. seqmod_ui_set returns the layer in r0 and the value in r1.
 */
    .global seqmod_layer_thunk
    .thumb_func
    .type seqmod_layer_thunk, %function
seqmod_layer_thunk:
    push    {r4, lr}
    mov     r1, r5
    mov     r2, r11
    mov     r3, r7
    bl      seqmod_ui_set
    mov     r11, r1
    pop     {r4, pc}

/*
 * Stage 0c, the player's step snap, @0x0805dc9c: `ldrd sl, r1, [sp, #0x50]` (the step, from seqmod_step_ticks)
 * becomes `b.w seqmod_grid_thunk`. Stock then rounds the due time ([sp + 0x20] low, [sp + 0x14] high) to the nearest
 * multiple of the step and goes on at 0x0805dd00 with the step in sl (low) and [sp + 0x2c] (high). This loads the step
 * the same way, puts the time on seqmod_snap_time's grid instead, and goes on at 0x0805dd00. r5, r6, r8, sb, sl and
 * fp are live there; r0 - r4, r7 and ip are not (0x0805dd0c calls out, r7 and r4 are set again before use).
 * The frame is 8-aligned (push of 9, vpush d8 - d9, sub 0x84), and the push here keeps it so.
 */
    .global seqmod_grid_thunk
    .thumb_func
    .type seqmod_grid_thunk, %function
seqmod_grid_thunk:
    ldrd    sl, r1, [sp, #0x50]
    str     r1, [sp, #0x2c]
    push    {r4, lr}
    mov     r0, fp
    mov     r1, sl
    ldr     r2, [sp, #0x28]
    ldr     r3, [sp, #0x1c]
    bl      seqmod_snap_time
    str     r0, [sp, #0x28]
    str     r1, [sp, #0x1c]
    pop     {r4, lr}
    ldr     ip, =0x0805dd01
    bx      ip
    .ltorg

/*
 * Stage 0d, a pattern change while the transport runs (FUN_0805e364), @0x0805e494: `ldr.w r2, [r7, #0xcb0]` (stock
 * then rounds now, [sp + 0x20] / [sp + 0x24], up to a multiple of Quant Size and goes on at 0x0805e4f6 with the start
 * in r8 / r5 and [sp + 0x18] / [sp + 0x1c]) becomes `b.w seqmod_pchange_thunk`. r7 = the sequence object; r6 is
 * live after (the clock), r0 - r4 are not (0x0805e49c reloads them). The frame is 8-aligned (push of 7, sub 0x2c).
 * seqmod_pattern_time gives the start, or INT64_MIN: stock's own rounding, from the instruction this replaced.
 */
    .global seqmod_pchange_thunk
    .thumb_func
    .type seqmod_pchange_thunk, %function
seqmod_pchange_thunk:
    push    {r4, lr}
    mov     r0, r7
    ldr     r2, [sp, #0x28]
    ldr     r3, [sp, #0x2c]
    bl      seqmod_pattern_time
    pop     {r4, lr}
    cmp     r0, #0
    bne     1f
    cmp     r1, #0x80000000
    bne     1f
    ldr.w   r2, [r7, #0xcb0]
    ldr     r0, =0x0805e499
    bx      r0
1:  mov     r8, r0
    mov     r5, r1
    strd    r0, r1, [sp, #0x18]
    ldr     r0, =0x0805e4f7
    bx      r0
    .ltorg

/*
 * Stage 0b, launch modes: a sequence launched while the transport runs (FUN_0805c6f0), @0x0805c74a:
 * `ldr.w r2, [r4, #0xcb0]` (stock then rounds now, [sp + 0x10] / [sp + 0x14], up to a multiple of Quant Size into
 * r6 / r8 and goes on at 0x0805c7a4) becomes `b.w seqmod_launch_thunk`. r4 = the sequence object; r7 (the clock) and
 * sb are live after. The frame is 8-aligned (push of 7, sub 0x2c). seqmod_launch_time gives the first step's time,
 * or INT64_MIN: stock's own rounding, from the instruction this replaced.
 */
    .global seqmod_launch_thunk
    .thumb_func
    .type seqmod_launch_thunk, %function
seqmod_launch_thunk:
    push    {r4, lr}
    mov     r0, r4
    ldr     r2, [sp, #0x18]
    ldr     r3, [sp, #0x1c]
    bl      seqmod_launch_time
    pop     {r4, lr}
    cmp     r0, #0
    bne     1f
    cmp     r1, #0x80000000
    bne     1f
    ldr.w   r2, [r4, #0xcb0]
    ldr     r0, =0x0805c74f
    bx      r0
1:  mov     r6, r0
    mov     r8, r1
    ldr     r0, =0x0805c7a5
    bx      r0
    .ltorg

/*
 * Every step, just before it plays (FUN_0805d8c4 @0x0805ddd0): `ldr r3, [sp, #0xc]; mov r2, r4` (r4 = the step's index,
 * about to go to FUN_0805cda0) becomes `b.w seqmod_enter_thunk`. seqmod_step_enter(seq = fp, index = r4, time =
 * [sp + 0x20] / [sp + 0x14], count = r7) returns the index to play, which goes back in r4; then the two replaced
 * instructions, and on at 0x0805ddd4. r5 - r11 are kept by the C call; r0 - r3 and ip are dead here (set again
 * before the call at 0x0805dddc). The frame is 8-aligned and this keeps it (push 8, sub 8).
 */
    .global seqmod_enter_thunk
    .thumb_func
    .type seqmod_enter_thunk, %function
seqmod_enter_thunk:
    push    {r3, lr}
    sub     sp, #8
    str     r7, [sp]
    mov     r0, fp
    mov     r1, r4
    ldr     r2, [sp, #0x30]
    ldr     r3, [sp, #0x24]
    bl      seqmod_step_enter
    add     sp, #8
    pop     {r3, lr}
    mov     r4, r0
    ldr     r3, [sp, #0xc]
    mov     r2, r4
    ldr     ip, =0x0805ddd5
    bx      ip
    .ltorg

/*
 * Ratchets (src/ratchet.c). The note player's entry (FUN_0805d1d8, once a block per playing sequence; r0 = seq,
 * r1 = clock, r2 / r3 = the block's offsets, the 5th argument at [sp]): `push.w {r4 - r11, lr}` becomes
 * `b.w seqmod_ratchet_tick_thunk`. seqmod_ratchet_tick(seq, clock, r2, r3, 5th) plays the hits due in this block;
 * then the arguments and lr are as they came, the push is done here and the player goes on at 0x0805d1dc.
 * 6 words pushed + 8 = 32: the frame stays 8-aligned.
 */
    .global seqmod_ratchet_tick_thunk
    .thumb_func
    .type seqmod_ratchet_tick_thunk, %function
seqmod_ratchet_tick_thunk:
    push    {r0, r1, r2, r3, ip, lr}
    ldr     ip, [sp, #24]
    sub     sp, #8
    str     ip, [sp]
    bl      seqmod_ratchet_tick
    add     sp, #8
    pop     {r0, r1, r2, r3, ip, lr}
    push.w  {r4, r5, r6, r7, r8, r9, r10, r11, lr}
    ldr     ip, =0x0805d1dd
    bx      ip
    .ltorg

/*
 * The note player, just after a note-on (@0x0805d40a): `bl 0x08069c44` (the note-on's sequencer time into
 * [sp + 0x28]) becomes `bl seqmod_ratchet_on_thunk`, which makes that call and then hands seqmod_ratchet_note the
 * sequence (r5), the voice (sb) and the player's frame (its sp = this sp + 8). r0 - r3, ip and lr are set again by
 * the player before they are read.
 */
    .global seqmod_ratchet_on_thunk
    .thumb_func
    .type seqmod_ratchet_on_thunk, %function
seqmod_ratchet_on_thunk:
    push    {r4, lr}
    ldr     ip, =0x08069c45
    blx     ip
    mov     r0, r5
    mov     r1, r9
    add     r2, sp, #8
    bl      seqmod_ratchet_note
    pop     {r4, pc}
    .ltorg

/*
 * The project loader, as it adds an event to a sequence (@0x08095cb6): `bl 0x08063b28` (r0 = the list, r1 = the
 * event, the xml element in r4) becomes `bl seqmod_ratchet_load_thunk`: the note's ratchet attribute goes into the
 * event first, then the add, with r0 - r3 as they came and lr back to the loader.
 */
    .global seqmod_ratchet_load_thunk
    .thumb_func
    .type seqmod_ratchet_load_thunk, %function
seqmod_ratchet_load_thunk:
    push    {r0, r1, r2, r3, r4, lr}
    mov     r0, r1
    mov     r1, r4
    bl      seqmod_ratchet_load
    pop     {r0, r1, r2, r3, r4, lr}
    ldr     ip, =0x08063b29
    bx      ip
    .ltorg

/*
 * Ratchet readout (src/ratchetui.c). The Event panel's bind (FUN_080ab004: r4 = the panel, r5 = the note), its VEL
 * readout: `bl 0x080b1084` @0x080ab01a becomes `bl ratchet_show_thunk`, which makes that call (r0 - r2 as given) and
 * then binds the RATCH readout. r4 / r5 are kept; r0 - r3, ip are set again before they are read.
 */
    .global ratchet_show_thunk
    .thumb_func
    .type ratchet_show_thunk, %function
ratchet_show_thunk:
    push    {r4, lr}
    ldr     ip, =0x080b1085
    blx     ip
    mov     r0, r4
    mov     r1, r5
    bl      ratchet_show
    pop     {r4, pc}
    .ltorg

/*
 * Stage 0c.2 proof (patched in only by patches/seqproof.py) (src/seqproof.c). The graph builder, just after the 16th Internal sequence node (r7) is
 * connected: `ldr.w r5, [r3, #0x7cc]` @0x080529ec becomes `b.w seqproof_thunk`. r3 = the counter object (key
 * counter +0x7cc, router count +0x8d0), sl = the node list, sb = the router table's base, the init object at the
 * builder's [sp]. seqproof_add returns the node the chain goes on from (the follower, or r7 as it was); then the
 * replaced load, and on at 0x080529f0. 2 + 2 words pushed: the builder's 8-byte alignment is kept.
 */
    .global seqproof_thunk
    .thumb_func
    .type seqproof_thunk, %function
seqproof_thunk:
    push    {r3, lr}
    sub     sp, #8
    ldr     ip, [sp, #16]
    str     ip, [sp]
    mov     r0, r3
    mov     r1, sl
    mov     r2, sb
    mov     r3, r7
    bl      seqproof_add
    add     sp, #8
    pop     {r3, lr}
    mov     r7, r0
    ldr.w   r5, [r3, #0x7cc]
    ldr     ip, =0x080529f1
    bx      ip
    .ltorg

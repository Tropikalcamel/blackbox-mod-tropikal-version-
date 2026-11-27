/* Paused 2026-11-27 with the banks (see attic/seqbank.c): the 0c.2 proof and MIDI-bank thunks, as they were. */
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

/*
 * Stage 0c.2, the MIDI bank (src/seqbank.c).
 * fw_cell (FUN_08097ce8: r0 = app, r1 = the cell ref, r2 = the pattern): `mov ip, r0; ldrh r1, [r1, #4]` becomes
 * `b.w seqbank_cell_thunk`. seqbank_cell answers an MSeq id with its store (returned at once), else 0: then the two
 * replaced instructions with r0 - r2 as they came, and on at 0x08097cec.
 */
    .global seqbank_cell_thunk
    .thumb_func
    .type seqbank_cell_thunk, %function
seqbank_cell_thunk:
    push    {r0, r1, r2, lr}
    bl      seqbank_cell
    cbz     r0, 1f
    add     sp, #12
    pop     {pc}
1:  pop     {r0, r1, r2, lr}
    mov     ip, r0
    ldrh    r1, [r1, #4]
    ldr     r3, =0x08097ced
    bx      r3
    .ltorg

/*
 * The app -> engine settings / transport queue (FUN_08051738: r0 = the queue, r1 = the message, key at +8):
 * `push {r3, r4, r5, lr}; add.w r4, r0, #0xd000` becomes `b.w seqbank_q1_thunk; nop`.
 */
    .global seqbank_q1_thunk
    .thumb_func
    .type seqbank_q1_thunk, %function
seqbank_q1_thunk:
    push    {r0, r1, r2, lr}
    mov     r0, r1
    movs    r1, #8
    bl      seqbank_rekey
    pop     {r0, r1, r2, lr}
    push    {r3, r4, r5, lr}
    add.w   r4, r0, #0xd000
    ldr     r3, =0x0805173f
    bx      r3
    .ltorg

/* The app -> engine note queue (FUN_08051788, key at +0x1c): `push.w {r4 - r8, lr}` becomes `b.w seqbank_q2_thunk`. */
    .global seqbank_q2_thunk
    .thumb_func
    .type seqbank_q2_thunk, %function
seqbank_q2_thunk:
    push    {r0, r1, r2, lr}
    mov     r0, r1
    movs    r1, #0x1c
    bl      seqbank_rekey
    pop     {r0, r1, r2, lr}
    push.w  {r4, r5, r6, r7, r8, lr}
    ldr     r3, =0x0805178d
    bx      r3
    .ltorg

/*
 * The graph builder, after Internal Seq 16 (as seqproof_thunk): seqbank_nodes chains the 16 MSeq nodes after it
 * and returns the last, which the chain goes on from.
 */
    .global seqbank_nodes_thunk
    .thumb_func
    .type seqbank_nodes_thunk, %function
seqbank_nodes_thunk:
    push    {r3, lr}
    sub     sp, #8
    ldr     ip, [sp, #16]
    str     ip, [sp]
    mov     r0, r3
    mov     r1, sl
    mov     r2, sb
    mov     r3, r7
    bl      seqbank_nodes
    add     sp, #8
    pop     {r3, lr}
    mov     r7, r0
    ldr.w   r5, [r3, #0x7cc]
    ldr     ip, =0x080529f1
    bx      ip
    .ltorg

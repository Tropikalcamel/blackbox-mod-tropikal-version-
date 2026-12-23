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
 * 0c.6: the loop has found the message's pattern slot (its index in r3, from the search at 0x0805ed4a matching the
 * message's layer, [sp + 0x2c]); seqmod_msg gets r3 | layer << 8 as its 4th argument.
 */
    .global seqmod_msg_thunk
    .thumb_func
    .type seqmod_msg_thunk, %function
seqmod_msg_thunk:
    cmp     r2, #0x49
    bne     1f
    ldr     r1, =0x0805ed6b
    bx      r1
1:  ldrh    r0, [sp, #0x2c]
    orr.w   r3, r3, r0, lsl #8
    mov     r0, r5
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
 * Batch 7, the set handler's case 0xb7 (the sequence's mode), @0x0809febc: `bl FUN_08093e9c` (r0 = the cell's layer 0
 * store, r1 = 0xb7) reads the old mode; the caller has the new one in r11. drum_mode_set answers both.
 */
    .global drum_mode_thunk
    .thumb_func
    .type drum_mode_thunk, %function
drum_mode_thunk:
    push    {r4, lr}
    mov     r2, r11
    bl      drum_mode_set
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
    ldr     r0, [sp, #0x1c]          /* the player's [sp + 0xc]: its engine context (0c.6, for seqcore_pgm) */
    str     r0, [sp, #4]
    mov     r0, fp
    mov     r1, r4
    ldr     r2, [sp, #0x30]
    ldr     r3, [sp, #0x24]
    bl      seqmod_step_enter
    add     sp, #8
    pop     {r3, lr}
    uxth    r4, r0                   /* the step to play */
    lsrs    r0, r0, #16
    orr     ip, r0, #0x5e000000      /* 0c.7: the step the cursor shows, tagged, for seqmod_play_thunk (ip is not
                                        touched again before it: 0x0805ddd4 .. 0x0805dddc) */
    ldr     r3, [sp, #0xc]
    mov     r2, r4
    ldr     lr, =0x0805ddd5          /* lr is dead here: the bl at 0x0805dddc sets it */
    bx      lr
    .ltorg

/*
 * 0c.7, the step's own call (bl FUN_0805cda0 @0x0805dddc; r0 = seq, r2 = the step, 5th argument at [sp]): it keeps the
 * step in seq + 0x20 (the player's counter: it goes on from there right after) and posts it to the screen (message
 * 0x49: the cursor). Under Direction the cursor should show the step whose notes play: the call gets that one (from
 * seqmod_enter_thunk, in ip, tagged 0x5e), then seq + 0x20 goes back to the player's own step. Without the tag, as
 * stock. 4 pushed + 16 = 32: the frame stays 8-aligned.
 */
    .global seqmod_play_thunk
    .thumb_func
    .type seqmod_play_thunk, %function
seqmod_play_thunk:
    push    {r4, r5, r6, lr}
    mov     r4, r0
    mov     r5, r2
    lsr     r6, ip, #24
    cmp     r6, #0x5e
    bne     1f
    uxtb    r2, ip
1:  ldr     r6, [sp, #16]
    sub     sp, #16
    str     r6, [sp]
    ldr     r6, =0x0805cda1
    blx     r6
    add     sp, #16
    str     r5, [r4, #0x20]
    pop     {r4, r5, r6, pc}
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
 * the player before they are read. GEN 1e: seqmod_ratchet_note answers 1 for a note skipped for a live GEN: the thunk then
 * goes on at 0x0805d45a, past the player's note-off booking (the skipped note books no off that could cut a GEN note).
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
    cmp     r0, #0
    pop     {r4, lr}
    bne     1f
    bx      lr
1:  ldr     ip, =0x0805d45b                 @ batch 7 / GEN 1e: a skipped drum or live-GEN note books no note-off: on past the booking
    bx      ip
    .ltorg

/*
 * SEQ 0n, the arp: the note player's note-on (@0x0805d3ce: `bl 0x0805cef4`, r0 = seq, r1 = voice, r2 = velocity,
 * r3 = sample offset, chan and the 5th at [sp], [sp + 4]) becomes `bl seqmod_arp_noteon_thunk`. A sequence whose arp
 * is on: no note-on (the arp holds the note, seqmod_ratchet_note, and plays it). Otherwise on to stock's note-on with
 * everything as it came (lr = the player). 6 words pushed: the stack stays 8-aligned.
 */
    .global seqmod_arp_noteon_thunk
    .thumb_func
    .type seqmod_arp_noteon_thunk, %function
seqmod_arp_noteon_thunk:
    push    {r0, r1, r2, r3, ip, lr}
    ldr     r1, [sp, #24]                   @ batch 7: the note's chan (0x100 | pad on a Pads sequence)
    bl      seqmod_arp_on
    cmp     r0, #0
    pop     {r0, r1, r2, r3, ip, lr}
    it      ne
    bxne    lr
    ldr     ip, =0x0805cef5
    bx      ip
    .ltorg

/*
 * The project loader, as it adds an event to a sequence (@0x08095cb6): `bl 0x08063b28` (r0 = the list, r1 = the
 * event, the xml element in r4) becomes `bl seqmod_ratchet_load_thunk`: the note's ratchet attribute goes into the
 * event first, then the add, with r0 - r3 as they came and lr back to the loader.
 */
/*
 * MUT (mut.h): the note player's scale snap (@0x0805d2a4: `bl 0x0806e960`, r0 = the pattern's scale, r1 = the pitch
 * to snap) becomes `bl seqmod_mut_thunk`. seqmod_mut_pitch(frame, pitch) gives the pitch (the note's alternative when
 * its chance rolls), then on to the snap with r0, r2, r3 as they came. 4 words pushed: the frame stays 8-aligned; the
 * player's frame is this sp + 16.
 */
    .global seqmod_mut_thunk
    .thumb_func
    .type seqmod_mut_thunk, %function
seqmod_mut_thunk:
    push    {r0, r2, r3, lr}
    add     r0, sp, #16
    mov     r2, r5              @ the player's sequence (PIT 3b)
    bl      seqmod_mut_pitch
    mov     r1, r0
    pop     {r0, r2, r3, lr}
    ldr     ip, =0x0806e961
    bx      ip
    .ltorg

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
 * GEN (src/gen.c): the project loader's two calls to the sequence cell loader (@0x08096db4, @0x08096f92:
 * `bl 0x08095bfc`, r0 = the <cell> element, r1 = the sequence) come here. The loader runs as it would have, then
 * seqmod_gen_load(seq, cell) reads the cell's <gen> child (bank 2, only when live). r6 / r7 keep the two across the
 * call (the loader saves them); 8 words pushed: the stack stays 8-aligned.
 */
    .global seqmod_gen_load_thunk
    .thumb_func
    .type seqmod_gen_load_thunk, %function
seqmod_gen_load_thunk:
    push    {r0, r4, r5, r6, r7, r8, ip, lr}
    mov     r6, r0
    mov     r7, r1
    ldr     ip, =0x08095bfd
    blx     ip
    mov     r0, r7
    mov     r1, r6
    bl      seqmod_gen_load
    pop     {r0, r4, r5, r6, r7, r8, ip, pc}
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
 * PGM per pattern (0c.6): stock's MIDI dispatcher (the engine's message loop, jump table at 0x0804d02c over types
 * 0x50 .. 0x6c) skips type 0x55 (entry 0x0804d009). Its entry now points here: the CC case (0x0804cfcc) with status
 * 0xC0 and one data byte. The message sits at [sp + 0x48]: +0xc the channel ([sp + 0x54]), +0x10 the program
 * ([sp + 0x58]). r8 = the dispatcher's MIDI builder, r7 its owner (the send flags at +0x68b / +0x68d); then on to the
 * next message at 0x0804d008, as every case. Entered by the table's `ldr pc`, so sp is the dispatcher's and lr is
 * free (it pushed its own).
 */
    .global seqmod_pgm_case
    .thumb_func
    .type seqmod_pgm_case, %function
seqmod_pgm_case:
    mov     r0, r8
    ldr     r3, =0x08044d63          /* reset */
    blx     r3
    movs    r1, #0xc0
    mov     r0, r8
    ldr     r3, =0x08044c0d          /* status */
    blx     r3
    ldrb    r1, [sp, #0x54]
    mov     r0, r8
    ldr     r3, =0x08044c27          /* channel */
    blx     r3
    ldrb    r1, [sp, #0x58]
    mov     r0, r8
    ldr     r3, =0x08044d0b          /* one 7-bit data byte */
    blx     r3
    ldr     r0, =0x24002e88          /* the MIDI port, as the CC case's literal @0x0804d174 */
    mov     r1, r8
    ldrb    r3, [r7, #0x68d]
    ldrb    r2, [r7, #0x68b]
    ldr     ip, =0x08044a0f          /* send */
    blx     ip
    ldr     r0, =0x0804d009
    bx      r0
    .ltorg

/*
 * A project loaded (0c.6): stock's upload of every cell (FUN_0809cb4c) starts its loop at 0x0809cc84 with
 * `mov.w sl, #0`, which becomes `bl seqmod_load_thunk`. seqmod_migrate runs first (r0 - r3, ip saved: they may be
 * live there; r4, r5 only to keep sp 8-aligned), then the replaced instruction.
 */
    .global seqmod_load_thunk
    .thumb_func
    .type seqmod_load_thunk, %function
seqmod_load_thunk:
    push    {r0, r1, r2, r3, r4, r5, ip, lr}     /* 8 words: sp stays 8-aligned for the C call */
    bl      seqmod_migrate
    pop     {r0, r1, r2, r3, r4, r5, ip, lr}
    mov.w   sl, #0
    bx      lr

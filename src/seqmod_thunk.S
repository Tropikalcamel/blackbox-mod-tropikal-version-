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

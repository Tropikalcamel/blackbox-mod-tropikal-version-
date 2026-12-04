/*
 * Live meters (meter.c): in place of the two "pad mix -> output bus" calls, bl FUN_0804da6c @0x0805aa12 (Sample /
 * Multi pads) and @0x08068c0e (Clip / Slicer). r0 = the bus, r1 = the pad's mix buffer, r4 = the pad. Record the
 * buffer's peak, then go on into FUN_0804da6c with r0 / r1 as they were. An AAPCS call boundary, so meter_peak may
 * use the float registers. SEQ 0o: through meter.c's mix_tap, which also feeds the Cue page's bus and may name
 * another bus to add into (0 = none, for the phones-only Out 4 to come).
 */
    .syntax unified
    .thumb
    .text

    .global meter_add
    .thumb_func
    .type meter_add, %function
meter_add:
    push    {r0, r1, r4, lr}
    mov     r2, r1                  @ buffer
    mov     r1, r0                  @ bus
    mov     r0, r4                  @ pad
    bl      mix_tap                 @ the meter's peak; a cued pad into the cue bus (SEQ 0o): the bus to use, 0 = none
    mov     r12, r0
    pop     {r0, r1, r4, lr}
    cmp     r12, #0
    beq     1f
    mov     r0, r12
    ldr     r12, =0x0804da6c + 1
    bx      r12
1:  bx      lr
    .ltorg

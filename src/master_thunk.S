/*
 * INFO on the knob screen (FUN_080a2e60, case 0x23 @0x080a3064): stock loads the FX cell id from app+0x28 and only acts
 * on pad cells. The two instructions there (ldrh r3, [r0, #0x28]; ubfx r2, r3, #4, #4) are replaced by a bl here:
 * master_info_knob handles a master page and returns the id for the stock test (the global cell 0x40 = "do nothing").
 */
    .syntax unified
    .thumb
    .text

    .global master_info_thunk
    .thumb_func
    .type master_info_thunk, %function
master_info_thunk:
    push    {r0, lr}
    bl      master_info_knob
    mov     r3, r0
    pop     {r0, lr}
    ubfx    r2, r3, #4, #4
    bx      lr

/*
 * SEQ 0m.4 (dynmem.c, dyn.h): every preset load request - the five calls to PresetMgr's RequestPresetLoad
 * FUN_08090b78 (r0 = PresetMgr 0x2401f508, r1 = the preset's path) - comes here first. dyn_release hands the mod's
 * heap blocks back so the load meets the pool as stock would, and may skip a boot's load that keeps dying (the
 * safety net): 0 = do not load. Without bank 2 the request goes straight through.
 */
    .global dyn_request_thunk
    .thumb_func
    .type dyn_request_thunk, %function
dyn_request_thunk:
    push    {r0, r1, r2, lr}
    bl      b2_live
    cbz     r0, 1f
    bl      master_block
    bl      dyn_release
    cbz     r0, 2f
1:  pop     {r0, r1, r2, lr}
    ldr     ip, =0x08090b79
    bx      ip
2:  pop     {r0, r1, r2, pc}
    .ltorg

/*
 * lxr_stubs.c - Minimal stubs for LXR-02 MIDI/modulation hooks not used in Bank 2 DSP
 * Zero .bss / zero .data.
 */
#include <stdint.h>
#include "Soundengine/DSPAudio/modulationNode.h"

float midiParser_calcDetune(int16_t val)
{
    (void)val;
    return 1.0f;
}

void modNode_init(ModulationNode *node)
{
    (void)node;
}

void modNode_updateValue(ModulationNode *node, float val)
{
    (void)node;
    (void)val;
}

/* Dummy array placed in .rodata (never written by no-op stubs; 0 .bss) */
ModulationNode velocityModulators[6] __attribute__((section(".rodata"))) = {0};

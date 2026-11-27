/*
 * Stage 0c.2 proof (SEQPROOF builds only): one extra stock sequence node, a "follower" of Internal Seq 1, that sends
 * Seq 1's notes out on MIDI channel 16 instead of playing the pad. It proves the engine half of option A on the unit: an extra
 * node of stock's own sequence class, created, inited, routed and processed in the graph like the 16 Internal ones.
 *
 * The engine's graph builder (~0x08052850, every project load) makes the 16 Internal sequence nodes in a chain:
 * a type-8 node -> Seq 1 -> .. -> Seq 16 -> the next node, each joined by the earlier node's vtable +0x18 "connect".
 * At 0x080529ec, just after Seq 16 (r7), seqproof_thunk calls seqproof_add, which:
 *  - finds the follower in the node list by its own build key (PROOF_KEY, outside stock's counter, so stock's keys do
 *    not shift), or allocates one from the permanent pool and runs the constructor (0x0805c518) and links it in;
 *  - inits it as the builder does (0x0805c674 with the builder's [sp] object), gives it Seq 1's cell key (0x10000) so
 *    the message router hands it everything Seq 1 gets (notes, settings, launch), and enters it in the router;
 *  - connects Seq 16 -> follower; the chain goes on from the follower.
 * Every block (seqmod_ratchet_tick, at the note player's entry) the follower is held at MIDI on (+0x44) and pad off
 * (+0x59): stock re-sends Seq 1's own settings at load, which would otherwise make it a second pad player.
 */
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef uint8_t *(*alloc_fn)(uint32_t bytes, uint32_t zero);
typedef void (*node_fn)(uint8_t *node);
typedef void (*init_fn)(uint8_t *node, void *init);
typedef void (*connect_fn)(uint8_t *from, uint8_t *to);

#define fw_perm_alloc ((alloc_fn)FN(0x0804436c))
#define fw_seq_ctor   ((node_fn)FN(0x0805c518))
#define fw_seq_init   ((init_fn)FN(0x0805c674))

#define PROOF_KEY    0x7f5e0001u     /* our build key: stock's are a small counter */
#define SEQ1_CELL    0x10000u        /* Internal Seq 1: layer 1, col 0, row 0 */
#define LIST_HEAD    0xc08
#define LIST_TAIL    0xc0c
#define NODE_NEXT    0x10
#define NODE_KEY     0x14
#define NODE_ALIVE   5
#define NODE_CELL    0x18
#define NODE_CELL16  0x1c
#define NODE_PAD     0x59            /* 1 = the note also goes to the pad */
#define NODE_MIDI    0x44            /* 1 = MIDI out (param 0x6b, MIDI Out: 0 = Off) */
#define NODE_CHAN    0x69            /* MIDI channel - 1 (0xff while MIDI Out is Off) */
#define PROOF_CHAN   15              /* channel 16: apart from anything Seq 1 sends itself */
#define ROUTER_N     0x8d0           /* on the counter object */
#define ROUTER_AT    0x49f4          /* entries at table base + (ROUTER_AT + i) x 4 */
#define ROUTER_MAX   0x3f

uint8_t *seqproof_add(uint8_t *counter, uint8_t *list, uint8_t *table, uint8_t *last, void *init)
{
    uint8_t *node = *(uint8_t **)(list + LIST_HEAD);
    while (node && *(uint32_t *)(node + NODE_KEY) != PROOF_KEY)
        node = *(uint8_t **)(node + NODE_NEXT);
    if (!node) {
        uint8_t *tail = *(uint8_t **)(list + LIST_TAIL);
        if (!tail)
            return last;                                    /* not the list we know: leave the graph as stock built it */
        node = fw_perm_alloc(0xcb8, 0);
        if (!node)
            return last;
        fw_seq_ctor(node);
        *(uint32_t *)(node + NODE_KEY) = PROOF_KEY;
        *(uint8_t **)(tail + NODE_NEXT) = node;
        *(uint8_t **)(list + LIST_TAIL) = node;
    }
    node[NODE_ALIVE] = 1;
    fw_seq_init(node, init);
    *(uint32_t *)(node + NODE_CELL) = SEQ1_CELL;
    *(uint16_t *)(node + NODE_CELL16) = (uint16_t)SEQ1_CELL;
    node[NODE_PAD] = 0;
    node[NODE_PAD + 1] = 0;
    node[NODE_MIDI] = 1;
    node[NODE_CHAN] = PROOF_CHAN;
    uint32_t n = *(uint32_t *)(counter + ROUTER_N);
    if (n < ROUTER_MAX) {
        ((uint8_t **)table)[ROUTER_AT + n] = node;
        *(uint32_t *)(counter + ROUTER_N) = n + 1;
    }
    connect_fn connect = (connect_fn)(*(uint32_t **)last)[6];
    connect(last, node);
    return node;
}

/* From seqmod_ratchet_tick, every block a sequence plays: the follower stays MIDI only. */
void seqproof_hold(uint8_t *seq)
{
    if (*(uint32_t *)(seq + NODE_KEY) == PROOF_KEY) {
        seq[NODE_MIDI] = 1;
        seq[NODE_CHAN] = PROOF_CHAN;
        seq[NODE_PAD] = 0;
    }
}

#ifndef _PADREMAP_H_
#define _PADREMAP_H_

#include <stdint.h>

#define PAD_REMAP_IDENTITY_LO 0x76543210U
#define PAD_REMAP_IDENTITY_HI 0xFEDCBA98U

/* Swap Cross (14) <-> Circle (13) */
#define PAD_REMAP_SWAP_XO_LO        0x76543210U
#define PAD_REMAP_SWAP_XO_HI        0xFDECBA98U

/* Swap L1 (10) <-> L2 (8) and R1 (11) <-> R2 (9) */
#define PAD_REMAP_SWAP_TRIGGERS_LO  0x76543210U
#define PAD_REMAP_SWAP_TRIGGERS_HI  0xFEDC98BAU

/* Swap Cross (14) <-> Square (15) */
#define PAD_REMAP_SWAP_XSQ_LO       0x76543210U
#define PAD_REMAP_SWAP_XSQ_HI       0xEFDCBA98U

enum PadRemapPresets {
    PAD_REMAP_PRESET_DEFAULT = 0,
    PAD_REMAP_PRESET_SWAP_XO = 1,
    PAD_REMAP_PRESET_SWAP_TRIGGERS = 2,
    PAD_REMAP_PRESET_SWAP_XSQ = 3,
    PAD_REMAP_PRESET_CUSTOM = 4,
    PAD_REMAP_PRESET_COUNT = 5
};

enum PadEmuPortModes {
    PADEMU_PORTMODE_AUTO = 0,     /* Auto (PS2 P1 Priority) */
    PADEMU_PORTMODE_FORCE_P1 = 1, /* Force USB/BT P1 */
    PADEMU_PORTMODE_P2 = 2,       /* USB/BT P2 */
    PADEMU_PORTMODE_P1_P2 = 3,    /* USB/BT P1 & P2 */
    PADEMU_PORTMODE_COUNT = 4
};

static inline void padRemapGetPresetMasks(int preset, uint32_t *lo, uint32_t *hi)
{
    switch (preset) {
        case PAD_REMAP_PRESET_SWAP_XO:
            *lo = PAD_REMAP_SWAP_XO_LO;
            *hi = PAD_REMAP_SWAP_XO_HI;
            break;
        case PAD_REMAP_PRESET_SWAP_TRIGGERS:
            *lo = PAD_REMAP_SWAP_TRIGGERS_LO;
            *hi = PAD_REMAP_SWAP_TRIGGERS_HI;
            break;
        case PAD_REMAP_PRESET_SWAP_XSQ:
            *lo = PAD_REMAP_SWAP_XSQ_LO;
            *hi = PAD_REMAP_SWAP_XSQ_HI;
            break;
        case PAD_REMAP_PRESET_DEFAULT:
        default:
            *lo = PAD_REMAP_IDENTITY_LO;
            *hi = PAD_REMAP_IDENTITY_HI;
            break;
    }
}

static inline uint8_t padRemapGetTarget(uint32_t lo, uint32_t hi, int src_bit)
{
    if (src_bit < 0 || src_bit > 15)
        return 0;
    if (src_bit < 8)
        return (uint8_t)((lo >> (src_bit * 4)) & 0x0FU);
    return (uint8_t)((hi >> ((src_bit - 8) * 4)) & 0x0FU);
}

static inline void padRemapSetTarget(uint32_t *lo, uint32_t *hi, int src_bit, int dst_bit)
{
    uint32_t shift, mask;
    if (src_bit < 0 || src_bit > 15 || dst_bit < 0 || dst_bit > 15)
        return;
    if (src_bit < 8) {
        shift = (uint32_t)(src_bit * 4);
        mask = 0x0FU << shift;
        *lo = (*lo & ~mask) | (((uint32_t)dst_bit & 0x0FU) << shift);
    } else {
        shift = (uint32_t)((src_bit - 8) * 4);
        mask = 0x0FU << shift;
        *hi = (*hi & ~mask) | (((uint32_t)dst_bit & 0x0FU) << shift);
    }
}

#endif

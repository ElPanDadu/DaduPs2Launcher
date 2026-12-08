#ifndef _XINPUT_RESET_H_
#define _XINPUT_RESET_H_

#include <stdint.h>

/* Standard XInput 20-byte USB interrupt report (data[0] == 0x00, data[1] == 0x14) */
#define XINPUT_REPORT_TYPE_INPUT 0x00
#define XINPUT_REPORT_LEN_INPUT  0x14

/* data[3] digital button bitmasks */
#define XINPUT_BTN_LB    0x01
#define XINPUT_BTN_RB    0x02
#define XINPUT_BTN_GUIDE 0x04

/* Minimum analog pull (~25%) for LT (L2) and RT (R2) to ignore resting trigger noise */
#define XINPUT_TRIGGER_RESET_THRESHOLD 0x40

/* Active-low DS2 button state matching ee_core IGR_COMBO_R1_L1_R2_L2 (0xF0) + IGR_COMBO_REBOOT (0xF0) */
#define XINPUT_DS2_REBOOT_STATE 0xF0F0U

/* Menu hold debounce (~0.3 s at 60 Hz) */
#define XINPUT_MENU_RESET_HOLD_FRAMES 18

static inline int xinput_is_reset_combo(const uint8_t *data, int bytes)
{
    if (data == 0 || bytes < 6)
        return 0;

    return data[0] == XINPUT_REPORT_TYPE_INPUT &&
           data[1] == XINPUT_REPORT_LEN_INPUT &&
           ((data[3] & (XINPUT_BTN_LB | XINPUT_BTN_RB | XINPUT_BTN_GUIDE)) ==
            (XINPUT_BTN_LB | XINPUT_BTN_RB | XINPUT_BTN_GUIDE)) &&
           data[4] >= XINPUT_TRIGGER_RESET_THRESHOLD &&
           data[5] >= XINPUT_TRIGGER_RESET_THRESHOLD;
}

static inline int xinput_menu_reset_step(int *hold_frames, int is_xinput, const uint8_t *data, int bytes)
{
    if (hold_frames == 0)
        return 0;

    if (is_xinput && xinput_is_reset_combo(data, bytes)) {
        (*hold_frames)++;
        if (*hold_frames >= XINPUT_MENU_RESET_HOLD_FRAMES) {
            *hold_frames = 0;
            return 1;
        }
        return 0;
    }

    *hold_frames = 0;
    return 0;
}

#ifdef _DS34COMMON_H_
static inline void xinput_apply_reset_ds2_report(struct ds2report *out)
{
    if (out == 0)
        return;

    out->nButtonState = (uint16_t)XINPUT_DS2_REBOOT_STATE;
    out->PressureL1 = 0xFF;
    out->PressureR1 = 0xFF;
    out->PressureL2 = 0xFF;
    out->PressureR2 = 0xFF;
}
#endif

#endif

#ifndef _HID_GAMEPAD_H_
#define _HID_GAMEPAD_H_

#include <stdint.h>
#include "ds34common.h"

#define HID_MAX_BUTTONS 16

#define HID_BTN_PROFILE_PC_DINPUT      0
#define HID_BTN_PROFILE_PS2_ADAPTER    1
#define HID_BTN_PROFILE_XBOX_DINPUT    2
#define HID_BTN_PROFILE_ANDROID_SPARSE 3
#define HID_BTN_PROFILE_NINTENDO_DINPUT 4

#define HID_AXIS_LX 0
#define HID_AXIS_LY 1
#define HID_AXIS_RX 2
#define HID_AXIS_RY 3
#define HID_AXIS_LT 4
#define HID_AXIS_RT 5
#define HID_AXIS_COUNT 6

#define HID_DPAD_UP    0
#define HID_DPAD_DOWN  1
#define HID_DPAD_RIGHT 2
#define HID_DPAD_LEFT  3

typedef struct
{
    uint16_t bit_offset;
    uint8_t bit_size;
    uint8_t present;
    int32_t logical_min;
    int32_t logical_max;
} hid_field_t;

typedef struct
{
    uint8_t valid;
    uint8_t is_gamepad;
    uint8_t has_report_id;
    uint8_t report_id;
    uint8_t has_secondary_report;
    uint8_t secondary_report_id;
    uint8_t btn_profile;
    uint8_t btn_count;
    uint8_t z_split_trigger;
    uint16_t btn_present_mask;
    hid_field_t axes[HID_AXIS_COUNT];
    hid_field_t hat;
    hid_field_t dpad[4];
    hid_field_t ac_back;
    hid_field_t ac_home;
    uint16_t btn_bit_offset[HID_MAX_BUTTONS];
} hid_gamepad_layout_t;

/**
 * Parse a USB or Bluetooth HID Report Descriptor and extract gamepad/joystick field offsets.
 * Supports multi-Report-ID descriptors, Twin USB dual-gamepad Report IDs, Simulation triggers
 * (0x02: 0xC4/0xC5), digital D-Pad usages (0x01: 0x90..0x93), Slider/Dial, split-Z triggers,
 * Consumer Home/Back (0x0C: 0x223/0x224), and sparse Android/8BitDo button layouts.
 * Returns 1 if the descriptor represents a Joystick or Gamepad (Usage Page 0x01, Usage 0x04/0x05),
 * or 0 if it is not a gamepad (e.g., keyboard, mouse, vendor control device).
 */
int hid_gamepad_parse_descriptor(const uint8_t *desc, int len, uint16_t vid, uint16_t pid, hid_gamepad_layout_t *out);

/**
 * Initialize a safe fallback layout for classic 8-byte generic USB / PS2-to-USB adapters.
 */
void hid_gamepad_init_fallback(hid_gamepad_layout_t *out, uint16_t vid, uint16_t pid);

/**
 * Translate a raw USB/BT HID input report into a DS2 report using the parsed layout.
 * Optional outputs:
 *   home_button: set to 1 if Home/Guide button (Consumer 0x223 or profile Home button) is pressed.
 *   report_slot: when non-NULL, also accepts layout->secondary_report_id (Twin USB P2) and sets
 *                *report_slot = 0 for primary report or 1 for secondary report.
 * Returns 1 if report matched layout and was translated, 0 otherwise.
 */
int hid_gamepad_translate_ex(const hid_gamepad_layout_t *layout, const uint8_t *in, int len,
                             struct ds2report *out, uint8_t *home_button, uint8_t *report_slot);

/**
 * Compatibility wrapper for single-slot translation without home_button output.
 */
int hid_gamepad_translate(const hid_gamepad_layout_t *layout, const uint8_t *in, int len, struct ds2report *out);

/**
 * Extract the embedded HID Report Descriptor (type 0x22) from a concatenated Bluetooth SDP
 * AttributeList buffer returned for HIDDescriptorList (Attribute 0x0206).
 * Returns 1 on success and writes descriptor pointer/length to *desc_out / *desc_len_out, 0 otherwise.
 */
int bt_sdp_extract_hid_descriptor(const uint8_t *sdp_data, int sdp_len,
                                  const uint8_t **desc_out, int *desc_len_out);

/**
 * Translate a PS5 DualSense / DualSense Edge USB input report (Report ID 0x01, >= 11 bytes) into a DS2 report.
 * Returns 1 on success, 0 if packet is not a DualSense USB input report.
 */
int dualsense_usb_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *ps_button);

/**
 * Translate a PS5 DualSense Bluetooth input report (Report ID 0x01 short or 0x31 full) into a DS2 report.
 * Input pointer starts at Report ID (byte after 0xA1 HID_THDR_DATA_INPUT).
 */
int dualsense_bt_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *ps_button);

/**
 * Translate an Xbox One S Bluetooth Classic HID input report (Report ID 0x01, 16 or 17+ bytes) into a DS2 report.
 * Input pointer starts at Report ID (byte after 0xA1 HID_THDR_DATA_INPUT).
 */
int xbox_bt_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *guide_button);

/**
 * Translate a generic Bluetooth Classic HID gamepad report (8BitDo DInput 0x03, Switch Pro 0x3F/0x30,
 * or Android/PC HID 0x01/0x02) into a DS2 report when SDP descriptor retrieval is unavailable.
 * Input pointer starts at Report ID (byte after 0xA1 HID_THDR_DATA_INPUT).
 */
int bt_hid_generic_translate(const uint8_t *in, int len, struct ds2report *out);

#endif

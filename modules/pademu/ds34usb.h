#ifndef _DS34USB_H_
#define _DS34USB_H_

#include "irx.h"

#include <ds34common.h>
#include <hid_gamepad.h>

#define DS3       0
#define DS4       1
#define GUITAR_GH 2
#define GUITAR_RB 3
#define XBOX_USB  4

#define MODEL_GUITAR 1
#define MODEL_PS2    3

#define MAX_BUFFER_SIZE    64 // Size of general purpose data buffer
#define MAX_HID_CANDIDATES 4

typedef struct
{
    u8 intfNum;
    u8 packetSize;
    u16 reportDescLen;
    void *epInDesc;
    void *epOutDesc;
} hid_intf_candidate_t;

typedef struct _usb_ds34
{
    int devId;
    int sema;
    int cmd_sema;
    int controlEndp;
    int interruptEndp;
    int outEndp;
    u16 vid;
    u16 pid;
    u16 xbox_chunk_len;
    u32 xbox_gen;
    u8 enabled;
    u8 status;
    u8 type;      // 0 - ds3, 1 - ds4, 2 - guitar hero guitar, 3 - rock band guitar
    u8 xbox_seq;
    u8 xbox_proto;
    u8 xbox_intf_num;
    u8 xbox_packet_size;
    u8 xbox_input_seen;
    u8 xbox_hid_ready;
    u8 xbox_hid_rejected;
    u8 xbox_hid_cand_count;
    u8 xbox_hid_active_cand;
    u8 xbox_has_boot_kbd;
    s8 twin_parent;
    s8 twin_child;
    hid_intf_candidate_t xbox_hid_cands[MAX_HID_CANDIDATES];
    hid_gamepad_layout_t xbox_hid_layout;
    u8 oldled[4]; // rgb for ds4 and blink
    u8 lrum;
    u8 rrum;
    u8 update_rum;
    union
    {
        struct ds2report ds2;
        u8 data[18];
    };
    u8 analog_btn;
    u8 btn_delay;
} ds34usb_device;

enum eDS34USBStatus {
    DS34USB_STATE_DISCONNECTED = 0x00,
    DS34USB_STATE_AUTHORIZED = 0x01,
    DS34USB_STATE_CONFIGURED = 0x02,
    DS34USB_STATE_CONNECTED = 0x04,
    DS34USB_STATE_RUNNING = 0x08,
    DS34USB_STATE_INIT_SENT = 0x10,
};

enum eHID {
    // {{{
    /* HID event flag */
    HID_FLAG_STATUS_REPORTED = 0x01,
    HID_FLAG_BUTTONS_CHANGED = 0x02,
    HID_FLAG_EXTENSION = 0x04,
    HID_FLAG_COMMAND_SUCCESS = 0x08,

    /* USB HID Transaction Header (THdr) */
    HID_USB_GET_REPORT_FEATURE = 0x03,
    HID_USB_SET_REPORT_OUTPUT = 0x02,
    HID_USB_DATA_INPUT = 0x01,

    /* Defines of various parameters for PS3 Game controller reports */
    PS3_F4_REPORT_ID = 0xF4,
    PS3_F4_REPORT_LEN = 0x04,

    PS3_01_REPORT_ID = 0x01,
    PS3_01_REPORT_LEN = 0x30,

    PS4_02_REPORT_ID = 0x02,
    PS4_11_REPORT_ID = 0x11,
    PS4_11_REPORT_LEN = 0x4D,
    // }}}
};

int ds34usb_init(u8 pads, u8 options);
int ds34usb_get_status(int port);
int ds34usb_get_model(int port);
void ds34usb_reset();
int ds34usb_get_data(u8 *dst, int size, int port);
void ds34usb_set_rumble(u8 lrum, u8 rrum, int port);
void ds34usb_set_mode(int mode, int lock, int port);

#endif

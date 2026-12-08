#include "types.h"
#include "loadcore.h"
#include "stdio.h"
#include "sifrpc.h"
#include "sysclib.h"
#include "usbd.h"
#include "usbd_macro.h"
#include "thbase.h"
#include "thsemap.h"
#include "ds34usb.h"
#include "sys_utils.h"
#include "padmacro.h"
#include "xinput_reset.h"

// #define DPRINTF(x...) printf(x)
#define DPRINTF(x...)

#define REQ_USB_OUT (USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE)
#define REQ_USB_IN  (USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE)

#define MAX_PADS                       4
#define XBOX_VENDOR_MICROSOFT          0x045E
#define XBOX_VENDOR_GAMESIR            0x3537
#define XBOX_PID_GAMESIR_KALEID        0x1012
#define XBOX_PID_GAMESIR_KALEID_XINPUT 0x1086
#define DS5_PID                        0x0CE6
#define DS5_EDGE_PID                   0x0DF2
#define XBOXUSB_INPUT_PACKET           0x20

#define USB_CLASS_MASS_STOR  0x08
#define XBOX_GIP_SUBCLASS    0x47
#define XBOX_GIP_PROTOCOL    0xD0
#define XBOX_XINPUT_SUBCLASS 0x5D
#define XBOX_XINPUT_PROTOCOL 0x01

#define XBOX_PROTO_GIP         0
#define XBOX_PROTO_XINPUT      1
#define XBOX_PROTO_DUALSENSE   2
#define XBOX_PROTO_HID_GENERIC 3

#define HID_DESC_MAX_LEN 1024
#define USB_DT_HID       0x21
#define USB_DT_REPORT    0x22
#define HID_REQ_SET_IDLE 0x0A

#define GIP_CMD_ACK          0x01
#define GIP_CMD_ANNOUNCE     0x02
#define GIP_CMD_IDENTIFY     0x04
#define GIP_CMD_POWER        0x05
#define GIP_CMD_AUTHENTICATE 0x06
#define GIP_CMD_RUMBLE       0x09
#define GIP_CMD_LED          0x0A
#define GIP_CMD_INPUT        0x20

#define GIP_OPT_ACK         0x10
#define GIP_OPT_INTERNAL    0x20
#define GIP_OPT_CHUNK_START 0x40
#define GIP_OPT_CHUNK       0x80

#define XBOX_INIT_WAIT_ANNOUNCE 0
#define XBOX_INIT_IDENTIFYING   1
#define XBOX_INIT_SENT          2

static u8 output_01_report[] =
    {
        0x00,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x02,
        0xff, 0x27, 0x10, 0x00, 0x32,
        0xff, 0x27, 0x10, 0x00, 0x32,
        0xff, 0x27, 0x10, 0x00, 0x32,
        0xff, 0x27, 0x10, 0x00, 0x32,
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00};

static u8 led_patterns[][2] =
    {
        {0x1C, 0x02},
        {0x1A, 0x04},
        {0x16, 0x08},
        {0x0E, 0x10},
};

static u8 power_level[] =
    {
        0x00, 0x00, 0x02, 0x06, 0x0E, 0x1E};

static const u8 xboxone_identify_req[] = {0x04, 0x20, 0x00, 0x00};
static const u8 xboxone_power_on[] = {0x05, 0x20, 0x00, 0x01, 0x00};
static const u8 xboxone_s_init[] = {0x05, 0x20, 0x00, 0x0F, 0x06};
static const u8 xboxone_led_on[] = {0x0A, 0x20, 0x00, 0x03, 0x00, 0x01, 0x14};
static const u8 xboxone_auth_done[] = {0x06, 0x20, 0x00, 0x02, 0x01, 0x00};
static const u8 xboxone_rumble_init[] = {0x09, 0x00, 0x00, 0x09, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEB};
static const u8 xinput_led_p1[] = {0x01, 0x03, 0x06};

static u8 rgbled_patterns[][2][3] =
    {
        {{0x00, 0x00, 0x10}, {0x00, 0x00, 0x7F}}, // light blue/blue
        {{0x00, 0x10, 0x00}, {0x00, 0x7F, 0x00}}, // light green/green
        {{0x10, 0x10, 0x00}, {0x7F, 0x7F, 0x00}}, // light yellow/yellow
        {{0x00, 0x10, 0x10}, {0x00, 0x7F, 0x7F}}, // light cyan/cyan
};

static u8 usb_buf[MAX_BUFFER_SIZE + 32] __attribute((aligned(4))) = {0};
static u8 xbox_poll_buf[MAX_PADS][MAX_BUFFER_SIZE + 16] __attribute((aligned(4))) = {{0}};
static u8 xbox_tx_buf[MAX_BUFFER_SIZE + 32] __attribute((aligned(4))) = {0};
static u8 xbox_hid_desc_buf[HID_DESC_MAX_LEN + 16] __attribute((aligned(4))) = {0};
static int xbox_poll_sema = -1;
static volatile int xbox_poll_done[MAX_PADS] = {0};
static volatile int xbox_poll_result[MAX_PADS] = {1, 1, 1, 1};
static volatile int xbox_poll_bytes[MAX_PADS] = {0};
static volatile int xbox_tx_result = 1;
static volatile int xbox_tx_bytes = 0;
static int xbox_poll_tid = -1;
static short xbox_axis_center[MAX_PADS][4] = {{0}};
static u8 xbox_axis_center_valid[MAX_PADS] = {0};

int usb_probe(int devId);
int usb_connect(int devId);
int usb_disconnect(int devId);

static void usb_release(int pad);
static void usb_config_set(int result, int count, void *arg);

UsbDriver usb_driver = {NULL, NULL, "ds34usb", usb_probe, usb_connect, usb_disconnect};

static void DS3USB_init(int pad);
static void readReport(u8 *data, int pad);
static int LEDRumble(u8 *led, u8 lrum, u8 rrum, int pad);
static void TransferWait(int sema);
static void TransferWaitTimeout(int sema, u32 timeout_lo);
static int xboxusb_is_supported_device(int devId, UsbDeviceDescriptor *device);
static UsbInterfaceDescriptor *xboxusb_find_interface(int devId, UsbDeviceDescriptor *device, UsbConfigDescriptor *config,
                                                      u8 *protoOut, hid_intf_candidate_t *candsOut, u8 *candCountOut, u8 *hasBootOut);
static int xboxusb_init_hid_descriptor(int pad);
static int xboxusb_is_input_packet(const u8 *data);
static int xboxusb_is_xinput_packet(const u8 *data, int bytes);
static void xboxusb_poll_thread(void *arg);
static void xboxusb_poll_cb(int resultCode, int bytes, void *arg);
static void xboxusb_tx_cb(int resultCode, int bytes, void *arg);
static int xboxusb_axis_to_ds2_centered(int pad, int axis, u8 low, u8 high, int invert);
static void xboxusb_update_axis_center(int pad, const u8 *data);
static void xboxusb_update_xinput_axis_center(int pad, const u8 *data);
static void xboxusb_apply_buttons(const u8 *in, struct ds2report *out);
static void xboxusb_translate_input(int pad, const u8 *in, struct ds2report *out);
static void xboxusb_translate_xinput(int pad, const u8 *in, struct ds2report *out);
static u8 xboxusb_next_seq(int pad);
static int xboxusb_send_packet(int pad, const u8 *data, int len, int keepSeq);
static void xboxusb_send_gip_ack(int pad, u8 cmd, u8 opt, u8 seq, u16 ackLen, u16 remaining);
static void xboxusb_send_gip_startup(int pad);
static void xboxusb_handle_rx_packet(int pad, const u8 *data, int bytes, u8 *initState, int *waitTicks);

ds34usb_device ds34pad[MAX_PADS];

static int xboxusb_is_excluded_sony_device(UsbDeviceDescriptor *device)
{
    if (device->idVendor == DS34_VID &&
        (device->idProduct == DS3_PID || device->idProduct == DS4_PID || device->idProduct == DS4_PID_SLIM))
        return 1;

    if (device->idVendor == SONY_VID &&
        (device->idProduct == GUITAR_HERO_PS3_PID || device->idProduct == ROCK_BAND_PS3_PID))
        return 1;

    return 0;
}

static int xboxusb_scan_hid_interface(int devId, UsbInterfaceDescriptor *intf, hid_intf_candidate_t *cand)
{
    u8 *desc;

    mips_memset(cand, 0, sizeof(*cand));
    cand->intfNum = intf->bInterfaceNumber;

    desc = (u8 *)UsbGetDeviceStaticDescriptor(devId, intf, 0);
    while (desc != NULL) {
        u8 bLen = desc[0];
        u8 bType = desc[1];

        if (bLen == 0 || bType == USB_DT_INTERFACE)
            break;

        if (bType == USB_DT_HID && bLen >= 9) {
            u8 numDesc = desc[5];
            u8 k;
            for (k = 0; k < numDesc; k++) {
                int off = 6 + (int)k * 3;
                if (off + 2 >= bLen)
                    break;
                if (desc[off] == USB_DT_REPORT) {
                    cand->reportDescLen = (u16)(desc[off + 1] | ((u16)desc[off + 2] << 8));
                    break;
                }
            }
        } else if (bType == USB_DT_ENDPOINT && bLen >= 7) {
            UsbEndpointDescriptor *ep = (UsbEndpointDescriptor *)desc;
            if ((ep->bmAttributes & 0x03) == USB_ENDPOINT_XFER_INT) {
                if ((ep->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN && cand->epInDesc == NULL) {
                    int maxPkt = ((int)ep->wMaxPacketSizeHB << 8) | ep->wMaxPacketSizeLB;
                    if (maxPkt <= 0 || maxPkt > MAX_BUFFER_SIZE)
                        maxPkt = MAX_BUFFER_SIZE;
                    cand->epInDesc = ep;
                    cand->packetSize = (u8)maxPkt;
                } else if ((ep->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_OUT && cand->epOutDesc == NULL) {
                    cand->epOutDesc = ep;
                }
            }
        }

        desc = (u8 *)UsbGetDeviceStaticDescriptor(devId, desc, 0);
    }

    return cand->epInDesc != NULL;
}

static UsbInterfaceDescriptor *xboxusb_find_interface(int devId, UsbDeviceDescriptor *device, UsbConfigDescriptor *config,
                                                      u8 *protoOut, hid_intf_candidate_t *candsOut, u8 *candCountOut, u8 *hasBootOut)
{
    UsbInterfaceDescriptor *intf;
    UsbInterfaceDescriptor *xinput_intf = NULL;
    UsbInterfaceDescriptor *first_hid_intf = NULL;
    UsbInterfaceDescriptor *first = NULL;
    u8 candCount = 0;
    u8 has_kbd_or_mouse = 0;

    if (candCountOut != NULL)
        *candCountOut = 0;
    if (hasBootOut != NULL)
        *hasBootOut = 0;

    if (device->idVendor == DS34_VID && (device->idProduct == DS5_PID || device->idProduct == DS5_EDGE_PID)) {
        intf = (UsbInterfaceDescriptor *)UsbGetDeviceStaticDescriptor(devId, config, USB_DT_INTERFACE);
        while (intf != NULL) {
            if (intf->bInterfaceClass == USB_CLASS_HID) {
                if (protoOut != NULL)
                    *protoOut = XBOX_PROTO_DUALSENSE;
                return intf;
            }
            intf = (UsbInterfaceDescriptor *)UsbGetDeviceStaticDescriptor(devId, intf, USB_DT_INTERFACE);
        }
    }

    intf = (UsbInterfaceDescriptor *)UsbGetDeviceStaticDescriptor(devId, config, USB_DT_INTERFACE);
    while (intf != NULL) {
        if (first == NULL)
            first = intf;

        if (intf->bInterfaceClass == USB_CLASS_MASS_STOR ||
            intf->bInterfaceClass == USB_CLASS_HUB ||
            (intf->bInterfaceClass == USB_CLASS_WIRELESS_CONTROLLER &&
             intf->bInterfaceSubClass == USB_SUBCLASS_RF_CONTROLLER &&
             intf->bInterfaceProtocol == USB_PROTOCOL_BLUETOOTH_PROG)) {
            return NULL;
        }

        if (intf->bInterfaceClass == USB_CLASS_VENDOR_SPEC &&
            intf->bInterfaceSubClass == XBOX_GIP_SUBCLASS &&
            intf->bInterfaceProtocol == XBOX_GIP_PROTOCOL) {
            if (protoOut != NULL)
                *protoOut = XBOX_PROTO_GIP;
            return intf;
        }

        if (intf->bInterfaceClass == USB_CLASS_VENDOR_SPEC &&
            intf->bInterfaceSubClass == XBOX_XINPUT_SUBCLASS &&
            intf->bInterfaceProtocol == XBOX_XINPUT_PROTOCOL &&
            xinput_intf == NULL) {
            xinput_intf = intf;
        }

        if (intf->bInterfaceClass == USB_CLASS_HID) {
            if (intf->bInterfaceProtocol == 0x01 || intf->bInterfaceProtocol == 0x02) {
                has_kbd_or_mouse = 1;
            } else if (intf->bInterfaceProtocol == 0x00 && intf->bNumEndpoints >= 1) {
                hid_intf_candidate_t cand;
                if (xboxusb_scan_hid_interface(devId, intf, &cand)) {
                    if (first_hid_intf == NULL)
                        first_hid_intf = intf;
                    if (candsOut != NULL && candCount < MAX_HID_CANDIDATES)
                        mips_memcpy(&candsOut[candCount], &cand, sizeof(cand));
                    if (candCount < MAX_HID_CANDIDATES)
                        candCount++;
                }
            }
        }

        intf = (UsbInterfaceDescriptor *)UsbGetDeviceStaticDescriptor(devId, intf, USB_DT_INTERFACE);
    }

    if (hasBootOut != NULL)
        *hasBootOut = has_kbd_or_mouse;

    if (xinput_intf != NULL) {
        if (protoOut != NULL)
            *protoOut = XBOX_PROTO_XINPUT;
        return xinput_intf;
    }

    if (first_hid_intf != NULL && candCount > 0) {
        if (protoOut != NULL)
            *protoOut = XBOX_PROTO_HID_GENERIC;
        if (candCountOut != NULL)
            *candCountOut = candCount;
        return first_hid_intf;
    }

    if (device->idVendor == XBOX_VENDOR_MICROSOFT ||
        (device->idVendor == XBOX_VENDOR_GAMESIR &&
         (device->idProduct == XBOX_PID_GAMESIR_KALEID || device->idProduct == XBOX_PID_GAMESIR_KALEID_XINPUT))) {
        if (protoOut != NULL)
            *protoOut = (device->idProduct == XBOX_PID_GAMESIR_KALEID_XINPUT) ? XBOX_PROTO_XINPUT : XBOX_PROTO_GIP;
        return first;
    }

    return NULL;
}

static int xboxusb_is_supported_device(int devId, UsbDeviceDescriptor *device)
{
    UsbConfigDescriptor *config;
    u8 proto = XBOX_PROTO_GIP;

    if (xboxusb_is_excluded_sony_device(device))
        return 0;

    if (device->bDeviceClass == USB_CLASS_HUB || device->bDeviceClass == USB_CLASS_MASS_STOR)
        return 0;

    config = (UsbConfigDescriptor *)UsbGetDeviceStaticDescriptor(devId, device, USB_DT_CONFIG);
    if (config == NULL)
        return 0;

    return xboxusb_find_interface(devId, device, config, &proto, NULL, NULL, NULL) != NULL;
}

int usb_probe(int devId)
{
    UsbDeviceDescriptor *device = NULL;

    DPRINTF("DS34USB: probe: devId=%i\n", devId);

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    if (device == NULL) {
        DPRINTF("DS34USB: Error - Couldn't get device descriptor\n");
        return 0;
    }

    if (device->idVendor == SONY_VID && (device->idProduct == GUITAR_HERO_PS3_PID || device->idProduct == ROCK_BAND_PS3_PID)) {
        return 1;
    }

    if (device->idVendor == DS34_VID && (device->idProduct == DS3_PID || device->idProduct == DS4_PID || device->idProduct == DS4_PID_SLIM))
        return 1;

    if (xboxusb_is_supported_device(devId, device))
        return 1;

    return 0;
}

int usb_connect(int devId)
{
    int pad, epCount;
    UsbDeviceDescriptor *device;
    UsbConfigDescriptor *config;
    UsbInterfaceDescriptor *interface;
    UsbEndpointDescriptor *endpoint;

    DPRINTF("DS34USB: connect: devId=%i\n", devId);

    for (pad = 0; pad < MAX_PADS; pad++) {
        if (ds34pad[pad].devId == -1 && ds34pad[pad].enabled)
            break;
    }

    if (pad >= MAX_PADS) {
        DPRINTF("DS34USB: Error - only %d device allowed !\n", MAX_PADS);
        return 1;
    }

    PollSema(ds34pad[pad].sema);

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    config = (UsbConfigDescriptor *)UsbGetDeviceStaticDescriptor(devId, device, USB_DT_CONFIG);
    if (device == NULL || config == NULL) {
        SignalSema(ds34pad[pad].sema);
        return 1;
    }

    ds34pad[pad].devId = devId;
    ds34pad[pad].vid = device->idVendor;
    ds34pad[pad].pid = device->idProduct;

    ds34pad[pad].status = DS34USB_STATE_AUTHORIZED;

    ds34pad[pad].controlEndp = UsbOpenEndpoint(devId, NULL);

    interface = (UsbInterfaceDescriptor *)((char *)config + config->bLength);

    if (xboxusb_is_supported_device(devId, device)) {
        int maxPkt;

        ds34pad[pad].type = XBOX_USB;
        ds34pad[pad].analog_btn = 1;
        ds34pad[pad].xbox_seq = 0;
        ds34pad[pad].xbox_chunk_len = 0;
        ds34pad[pad].xbox_input_seen = 0;
        ds34pad[pad].xbox_hid_ready = 0;
        ds34pad[pad].xbox_hid_rejected = 0;
        ds34pad[pad].xbox_hid_cand_count = 0;
        ds34pad[pad].xbox_hid_active_cand = 0;
        ds34pad[pad].xbox_has_boot_kbd = 0;
        ds34pad[pad].twin_parent = -1;
        ds34pad[pad].twin_child = -1;
        ds34pad[pad].xbox_intf_num = 0;
        ds34pad[pad].xbox_packet_size = MAX_BUFFER_SIZE;
        ds34pad[pad].xbox_gen++;
        mips_memset(ds34pad[pad].xbox_hid_cands, 0, sizeof(ds34pad[pad].xbox_hid_cands));
        mips_memset(&ds34pad[pad].xbox_hid_layout, 0, sizeof(ds34pad[pad].xbox_hid_layout));
        xbox_axis_center_valid[pad] = 0;

        interface = xboxusb_find_interface(devId, device, config, &ds34pad[pad].xbox_proto,
                                           ds34pad[pad].xbox_hid_cands, &ds34pad[pad].xbox_hid_cand_count,
                                           &ds34pad[pad].xbox_has_boot_kbd);
        if (interface != NULL)
            ds34pad[pad].xbox_intf_num = interface->bInterfaceNumber;

        if (ds34pad[pad].xbox_proto == XBOX_PROTO_HID_GENERIC && ds34pad[pad].xbox_hid_cand_count > 0) {
            hid_intf_candidate_t *c0 = &ds34pad[pad].xbox_hid_cands[0];
            ds34pad[pad].xbox_intf_num = c0->intfNum;
            if (c0->epInDesc != NULL) {
                ds34pad[pad].interruptEndp = UsbOpenEndpointAligned(devId, (UsbEndpointDescriptor *)c0->epInDesc);
                ds34pad[pad].xbox_packet_size = c0->packetSize;
            }
            if (c0->epOutDesc != NULL)
                ds34pad[pad].outEndp = UsbOpenEndpointAligned(devId, (UsbEndpointDescriptor *)c0->epOutDesc);
        } else {
            endpoint = (UsbEndpointDescriptor *)UsbGetDeviceStaticDescriptor(devId, interface != NULL ? (void *)interface : (void *)config, USB_DT_ENDPOINT);
            epCount = interface != NULL ? interface->bNumEndpoints : 0;

            while (endpoint != NULL && epCount-- > 0) {
                if ((endpoint->bmAttributes & 0x03) == USB_ENDPOINT_XFER_INT) {
                    if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN && ds34pad[pad].interruptEndp < 0) {
                        ds34pad[pad].interruptEndp = UsbOpenEndpointAligned(devId, endpoint);
                        maxPkt = ((int)endpoint->wMaxPacketSizeHB << 8) | endpoint->wMaxPacketSizeLB;
                        if (maxPkt <= 0 || maxPkt > MAX_BUFFER_SIZE)
                            maxPkt = MAX_BUFFER_SIZE;
                        ds34pad[pad].xbox_packet_size = (u8)maxPkt;
                    }
                    if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_OUT && ds34pad[pad].outEndp < 0) {
                        ds34pad[pad].outEndp = UsbOpenEndpointAligned(devId, endpoint);
                    }
                }
                endpoint = (UsbEndpointDescriptor *)UsbGetDeviceStaticDescriptor(devId, endpoint, USB_DT_ENDPOINT);
            }
        }
    } else {
        if (device->idProduct == DS3_PID) {
            ds34pad[pad].type = DS3;
            epCount = interface->bNumEndpoints - 1;
        } else if (device->idProduct == GUITAR_HERO_PS3_PID) {
            ds34pad[pad].type = GUITAR_GH;
            epCount = interface->bNumEndpoints - 1;
        } else if (device->idProduct == ROCK_BAND_PS3_PID) {
            ds34pad[pad].type = GUITAR_RB;
            epCount = interface->bNumEndpoints - 1;
        } else {
            ds34pad[pad].type = DS4;
            epCount = 20; // ds4 v2 returns interface->bNumEndpoints as 0
        }

        endpoint = (UsbEndpointDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_ENDPOINT);

        do {
            if (endpoint->bmAttributes == USB_ENDPOINT_XFER_INT) {
                if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN && ds34pad[pad].interruptEndp < 0) {
                    ds34pad[pad].interruptEndp = UsbOpenEndpointAligned(devId, endpoint);
                    DPRINTF("DS34USB: register Event endpoint id =%i addr=%02X packetSize=%i\n", ds34pad[pad].interruptEndp, endpoint->bEndpointAddress, (unsigned short int)endpoint->wMaxPacketSizeHB << 8 | endpoint->wMaxPacketSizeLB);
                }
                if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_OUT && ds34pad[pad].outEndp < 0) {
                    ds34pad[pad].outEndp = UsbOpenEndpointAligned(devId, endpoint);
                    DPRINTF("DS34USB: register Output endpoint id =%i addr=%02X packetSize=%i\n", ds34pad[pad].outEndp, endpoint->bEndpointAddress, (unsigned short int)endpoint->wMaxPacketSizeHB << 8 | endpoint->wMaxPacketSizeLB);
                }
            }

            endpoint = (UsbEndpointDescriptor *)((char *)endpoint + endpoint->bLength);

        } while (epCount--);
    }

    if (ds34pad[pad].interruptEndp < 0 ||
        (ds34pad[pad].type != XBOX_USB && ds34pad[pad].outEndp < 0)) {
        usb_release(pad);
        return 1;
    }

    ds34pad[pad].status |= DS34USB_STATE_CONNECTED;

    UsbSetDeviceConfiguration(ds34pad[pad].controlEndp, config->bConfigurationValue, usb_config_set, (void *)pad);
    SignalSema(ds34pad[pad].sema);

    return 0;
}

int usb_disconnect(int devId)
{
    u8 pad;

    DPRINTF("DS34USB: disconnect: devId=%i\n", devId);

    for (pad = 0; pad < MAX_PADS; pad++) {
        if (ds34pad[pad].devId == devId)
            break;
    }

    if (pad < MAX_PADS)
        usb_release(pad);

    return 0;
}

static void usb_release(int pad)
{
    s8 child;

    PollSema(ds34pad[pad].sema);

    child = ds34pad[pad].twin_child;
    ds34pad[pad].twin_child = -1;
    ds34pad[pad].twin_parent = -1;

    if (ds34pad[pad].interruptEndp >= 0)
        UsbCloseEndpoint(ds34pad[pad].interruptEndp);

    if (ds34pad[pad].outEndp >= 0)
        UsbCloseEndpoint(ds34pad[pad].outEndp);

    ds34pad[pad].controlEndp = -1;
    ds34pad[pad].interruptEndp = -1;
    ds34pad[pad].outEndp = -1;
    ds34pad[pad].devId = -1;
    ds34pad[pad].vid = 0;
    ds34pad[pad].pid = 0;
    ds34pad[pad].xbox_seq = 0;
    ds34pad[pad].xbox_chunk_len = 0;
    ds34pad[pad].xbox_proto = XBOX_PROTO_GIP;
    ds34pad[pad].xbox_intf_num = 0;
    ds34pad[pad].xbox_packet_size = 0;
    ds34pad[pad].xbox_input_seen = 0;
    ds34pad[pad].xbox_hid_ready = 0;
    ds34pad[pad].xbox_hid_rejected = 0;
    ds34pad[pad].xbox_hid_cand_count = 0;
    ds34pad[pad].xbox_hid_active_cand = 0;
    ds34pad[pad].xbox_has_boot_kbd = 0;
    mips_memset(ds34pad[pad].xbox_hid_cands, 0, sizeof(ds34pad[pad].xbox_hid_cands));
    mips_memset(&ds34pad[pad].xbox_hid_layout, 0, sizeof(ds34pad[pad].xbox_hid_layout));
    ds34pad[pad].xbox_gen++;
    ds34pad[pad].status = DS34USB_STATE_DISCONNECTED;
    xbox_axis_center_valid[pad] = 0;

    SignalSema(ds34pad[pad].sema);

    if (child >= 0 && child < MAX_PADS && child != pad && ds34pad[child].twin_parent == pad)
        usb_release(child);
}

static int usb_resulCode;

static void usb_data_cb(int resultCode, int bytes, void *arg)
{
    int pad = (int)arg;

    // DPRINTF("DS34USB: usb_data_cb: res %d, bytes %d, arg %p \n", resultCode, bytes, arg);

    usb_resulCode = resultCode;

    SignalSema(ds34pad[pad].sema);
}

static void usb_cmd_cb(int resultCode, int bytes, void *arg)
{
    int pad = (int)arg;

    // DPRINTF("DS34USB: usb_cmd_cb: res %d, bytes %d, arg %p \n", resultCode, bytes, arg);

    SignalSema(ds34pad[pad].cmd_sema);
}

static void usb_config_set(int result, int count, void *arg)
{
    int pad = (int)arg;
    u8 led[4];

    PollSema(ds34pad[pad].sema);

    if (result != USB_RC_OK) {
        SignalSema(ds34pad[pad].sema);
        return;
    }

    ds34pad[pad].status |= DS34USB_STATE_CONFIGURED;

    if (ds34pad[pad].type == DS3) {
        DS3USB_init(pad);
        DelayThread(10000);
        led[0] = led_patterns[pad][1];
        led[3] = 0;
    } else if (ds34pad[pad].type == DS4) {
        led[0] = rgbled_patterns[pad][1][0];
        led[1] = rgbled_patterns[pad][1][1];
        led[2] = rgbled_patterns[pad][1][2];
        led[3] = 0;
    }

    if (ds34pad[pad].type != XBOX_USB)
        LEDRumble(led, 0, 0, pad);

    ds34pad[pad].status |= DS34USB_STATE_RUNNING;

    SignalSema(ds34pad[pad].sema);
}

static void DS3USB_init(int pad)
{
    usb_buf[0] = 0x42;
    usb_buf[1] = 0x0c;
    usb_buf[2] = 0x00;
    usb_buf[3] = 0x00;

    UsbControlTransfer(ds34pad[pad].controlEndp, REQ_USB_OUT, USB_REQ_SET_REPORT, (HID_USB_GET_REPORT_FEATURE << 8) | 0xF4, 0, 4, usb_buf, NULL, NULL);
}

#define MAX_DELAY 10

static void readReport(u8 *data, int pad_idx)
{
    ds34usb_device *pad = &ds34pad[pad_idx];
    if (pad->type == GUITAR_GH || pad->type == GUITAR_RB) {
        struct ds3guitarreport *report;

        report = (struct ds3guitarreport *)data;

        translate_pad_guitar(report, &pad->ds2, pad->type == GUITAR_GH);
        padMacroPerform(&pad->ds2, report->PSButton);
    }
    if (pad->type == XBOX_USB) {
        if (!xboxusb_is_input_packet(data))
            return;

        if (!xbox_axis_center_valid[pad_idx])
            xboxusb_update_axis_center(pad_idx, data);
        xboxusb_translate_input(pad_idx, data, &pad->ds2);
        padMacroPerform(&pad->ds2, 0);
        return;
    }

    if (data[0]) {

        if (pad->type == DS3) {
            struct ds3report *report;

            report = (struct ds3report *)&data[2];

            if (report->RightStickX == 0 && report->RightStickY == 0) // ledrumble cmd causes null report sometime
                return;

            pad->data[0] = ~report->ButtonStateL;
            pad->data[1] = ~report->ButtonStateH;

            translate_pad_ds3(report, &pad->ds2, 0);
            padMacroPerform(&pad->ds2, report->PSButton);
            if (report->PSButton) {                                    // display battery level
                if (report->Select && (pad->btn_delay == MAX_DELAY)) { // PS + SELECT
                    if (pad->analog_btn < 2)                           // unlocked mode
                        pad->analog_btn = !pad->analog_btn;

                    pad->oldled[0] = led_patterns[pad_idx][(pad->analog_btn & 1)];
                    pad->btn_delay = 1;
                } else {
                    if (report->Power <= 0x05)
                        pad->oldled[0] = power_level[report->Power];

                    if (pad->btn_delay < MAX_DELAY)
                        pad->btn_delay++;
                }
            } else {
                pad->oldled[0] = led_patterns[pad_idx][(pad->analog_btn & 1)];

                if (pad->btn_delay > 0)
                    pad->btn_delay--;
            }

            if (report->Power == 0xEE) // charging
                pad->oldled[3] = 1;
            else
                pad->oldled[3] = 0;

        } else if (pad->type == DS4) {
            struct ds4report *report;
            report = (struct ds4report *)data;
            translate_pad_ds4(report, &pad->ds2, 1);
            padMacroPerform(&pad->ds2, report->PSButton);

            if (report->PSButton) {                                   // display battery level
                if (report->Share && (pad->btn_delay == MAX_DELAY)) { // PS + Share
                    if (pad->analog_btn < 2)                          // unlocked mode
                        pad->analog_btn = !pad->analog_btn;

                    pad->oldled[0] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][0];
                    pad->oldled[1] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][1];
                    pad->oldled[2] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][2];
                    pad->btn_delay = 1;
                } else {
                    pad->oldled[0] = report->Battery;
                    pad->oldled[1] = 0;
                    pad->oldled[2] = 0;

                    if (pad->btn_delay < MAX_DELAY)
                        pad->btn_delay++;
                }
            } else {
                pad->oldled[0] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][0];
                pad->oldled[1] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][1];
                pad->oldled[2] = rgbled_patterns[pad_idx][(pad->analog_btn & 1)][2];

                if (pad->btn_delay > 0)
                    pad->btn_delay--;
            }

            if (report->Power != 0xB && report->Usb_plugged) // charging
                pad->oldled[3] = 1;
            else
                pad->oldled[3] = 0;
        }
        if (pad->btn_delay > 0) {
            pad->update_rum = 1;
        }
    }
}

static int xboxusb_is_input_packet(const u8 *data)
{
    return data[0] == XBOXUSB_INPUT_PACKET;
}

static int xboxusb_is_xinput_packet(const u8 *data, int bytes)
{
    return bytes >= 14 && data[0] == 0x00 && data[1] == 0x14;
}

static void xboxusb_poll_cb(int resultCode, int bytes, void *arg)
{
    u32 tag = (u32)arg;
    int pad = (int)(tag & 0x0F);
    u32 gen = (tag >> 4) & 0x0FFFFFFF;

    if (pad >= 0 && pad < MAX_PADS && (ds34pad[pad].xbox_gen & 0x0FFFFFFF) == gen) {
        xbox_poll_result[pad] = resultCode;
        xbox_poll_bytes[pad] = bytes;
        xbox_poll_done[pad] = 1;
    }
    SignalSema(xbox_poll_sema);
}

static void xboxusb_tx_cb(int resultCode, int bytes, void *arg)
{
    int pad = (int)arg;

    xbox_tx_result = resultCode;
    xbox_tx_bytes = bytes;
    SignalSema(ds34pad[pad].cmd_sema);
}

static void xboxusb_send_hid_set_idle(int pad, u8 intfNum)
{
    int ret, ticks;

    if (ds34pad[pad].controlEndp < 0)
        return;

    while (PollSema(ds34pad[pad].cmd_sema) == 0)
        ;

    xbox_tx_result = 1;
    ret = UsbControlTransfer(ds34pad[pad].controlEndp,
                             USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                             HID_REQ_SET_IDLE,
                             0,
                             intfNum,
                             0,
                             NULL,
                             xboxusb_tx_cb,
                             (void *)pad);
    if (ret == USB_RC_OK) {
        for (ticks = 0; ticks < 20; ticks++) {
            if (PollSema(ds34pad[pad].cmd_sema) == 0)
                break;
            DelayThread(5000);
        }
    }
}

static int xboxusb_switch_hid_candidate(int pad, u8 candIdx)
{
    hid_intf_candidate_t *cand;
    int newIn, newOut = -1;

    if (candIdx >= ds34pad[pad].xbox_hid_cand_count || ds34pad[pad].devId < 0)
        return 0;

    if (candIdx == ds34pad[pad].xbox_hid_active_cand && ds34pad[pad].interruptEndp >= 0)
        return 1;

    cand = &ds34pad[pad].xbox_hid_cands[candIdx];
    if (cand->epInDesc == NULL)
        return 0;

    WaitSema(ds34pad[pad].sema);
    if (ds34pad[pad].devId < 0) {
        SignalSema(ds34pad[pad].sema);
        return 0;
    }

    if (ds34pad[pad].interruptEndp >= 0) {
        UsbCloseEndpoint(ds34pad[pad].interruptEndp);
        ds34pad[pad].interruptEndp = -1;
    }
    if (ds34pad[pad].outEndp >= 0) {
        UsbCloseEndpoint(ds34pad[pad].outEndp);
        ds34pad[pad].outEndp = -1;
    }

    newIn = UsbOpenEndpointAligned(ds34pad[pad].devId, (UsbEndpointDescriptor *)cand->epInDesc);
    if (cand->epOutDesc != NULL)
        newOut = UsbOpenEndpointAligned(ds34pad[pad].devId, (UsbEndpointDescriptor *)cand->epOutDesc);

    ds34pad[pad].interruptEndp = newIn;
    ds34pad[pad].outEndp = newOut;
    ds34pad[pad].xbox_intf_num = cand->intfNum;
    ds34pad[pad].xbox_packet_size = cand->packetSize;
    ds34pad[pad].xbox_hid_active_cand = candIdx;
    SignalSema(ds34pad[pad].sema);

    return newIn >= 0;
}

static void xboxusb_claim_twin_child(int pad)
{
    int pad2;

    if (!ds34pad[pad].xbox_hid_layout.has_secondary_report || ds34pad[pad].twin_child >= 0)
        return;

    for (pad2 = 0; pad2 < MAX_PADS; pad2++) {
        if (pad2 != pad && ds34pad[pad2].devId == -1 && ds34pad[pad2].enabled) {
            WaitSema(ds34pad[pad2].sema);
            if (ds34pad[pad2].devId == -1) {
                ds34pad[pad2].devId = -2;
                ds34pad[pad2].type = XBOX_USB;
                ds34pad[pad2].twin_parent = (s8)pad;
                ds34pad[pad2].twin_child = -1;
                ds34pad[pad2].analog_btn = 1;
                ds34pad[pad2].xbox_hid_rejected = 0;
                ds34pad[pad2].status = DS34USB_STATE_RUNNING | DS34USB_STATE_CONNECTED |
                                       DS34USB_STATE_CONFIGURED | DS34USB_STATE_AUTHORIZED;
                ds34pad[pad2].data[0] = 0xFF;
                ds34pad[pad2].data[1] = 0xFF;
                mips_memset(&ds34pad[pad2].data[2], 0x7F, 4);
                mips_memset(&ds34pad[pad2].data[6], 0x00, 12);
                ds34pad[pad].twin_child = (s8)pad2;
            }
            SignalSema(ds34pad[pad2].sema);
            if (ds34pad[pad].twin_child >= 0)
                break;
        }
    }
}

static int xboxusb_init_hid_descriptor(int pad)
{
    int ret, ticks;
    u8 c;
    int anyDescRead = 0;

    if (ds34pad[pad].xbox_hid_ready)
        return !ds34pad[pad].xbox_hid_rejected;

    ds34pad[pad].xbox_hid_ready = 1;
    ds34pad[pad].xbox_hid_rejected = 0;

    if (ds34pad[pad].controlEndp < 0 || ds34pad[pad].xbox_hid_cand_count == 0) {
        if (ds34pad[pad].xbox_has_boot_kbd) {
            ds34pad[pad].xbox_hid_rejected = 1;
            return 0;
        }
        hid_gamepad_init_fallback(&ds34pad[pad].xbox_hid_layout, ds34pad[pad].vid, ds34pad[pad].pid);
        return 1;
    }

    for (c = 0; c < ds34pad[pad].xbox_hid_cand_count; c++) {
        hid_intf_candidate_t *cand = &ds34pad[pad].xbox_hid_cands[c];
        int reqLen = cand->reportDescLen;

        if (reqLen <= 0 || reqLen > HID_DESC_MAX_LEN)
            reqLen = HID_DESC_MAX_LEN;

        while (PollSema(ds34pad[pad].cmd_sema) == 0)
            ;

        mips_memset(xbox_hid_desc_buf, 0, sizeof(xbox_hid_desc_buf));
        xbox_tx_result = 1;
        xbox_tx_bytes = 0;

        ret = UsbControlTransfer(ds34pad[pad].controlEndp,
                                 USB_DIR_IN | USB_TYPE_STANDARD | USB_RECIP_INTERFACE,
                                 USB_REQ_GET_DESCRIPTOR,
                                 (USB_DT_REPORT << 8) | 0,
                                 cand->intfNum,
                                 reqLen,
                                 xbox_hid_desc_buf,
                                 xboxusb_tx_cb,
                                 (void *)pad);

        if (ret == USB_RC_OK) {
            for (ticks = 0; ticks < 50; ticks++) {
                if (PollSema(ds34pad[pad].cmd_sema) == 0) {
                    if (xbox_tx_result == USB_RC_OK && xbox_tx_bytes > 0) {
                        anyDescRead = 1;
                        if (hid_gamepad_parse_descriptor(xbox_hid_desc_buf, xbox_tx_bytes,
                                                         ds34pad[pad].vid, ds34pad[pad].pid,
                                                         &ds34pad[pad].xbox_hid_layout)) {
                            if (!xboxusb_switch_hid_candidate(pad, c)) {
                                ds34pad[pad].xbox_hid_rejected = 1;
                                return 0;
                            }
                            xboxusb_send_hid_set_idle(pad, cand->intfNum);
                            xboxusb_claim_twin_child(pad);
                            return 1;
                        }
                    }
                    break;
                }
                DelayThread(5000);
            }
        }
    }

    if (anyDescRead || ds34pad[pad].xbox_has_boot_kbd) {
        ds34pad[pad].xbox_hid_rejected = 1;
        WaitSema(ds34pad[pad].sema);
        if (ds34pad[pad].interruptEndp >= 0) {
            UsbCloseEndpoint(ds34pad[pad].interruptEndp);
            ds34pad[pad].interruptEndp = -1;
        }
        SignalSema(ds34pad[pad].sema);
        return 0;
    }

    hid_gamepad_init_fallback(&ds34pad[pad].xbox_hid_layout, ds34pad[pad].vid, ds34pad[pad].pid);
    xboxusb_send_hid_set_idle(pad, ds34pad[pad].xbox_intf_num);
    return 1;
}

static void xboxusb_apply_buttons(const u8 *in, struct ds2report *out)
{
    u16 buttons = 0;
    u16 lt = in[6] | (in[7] << 8);
    u16 rt = in[8] | (in[9] << 8);

    if (in[5] & 0x01)
        buttons |= DS2ButtonUp;
    if (in[5] & 0x02)
        buttons |= DS2ButtonDown;
    if (in[5] & 0x04)
        buttons |= DS2ButtonLeft;
    if (in[5] & 0x08)
        buttons |= DS2ButtonRight;
    if (in[5] & 0x10)
        buttons |= DS2ButtonL1;
    if (in[5] & 0x20)
        buttons |= DS2ButtonR1;
    if (in[5] & 0x40)
        buttons |= DS2ButtonL3;
    if (in[5] & 0x80)
        buttons |= DS2ButtonR3;

    if (in[4] & 0x04)
        buttons |= DS2ButtonStart;
    if (in[4] & 0x08)
        buttons |= DS2ButtonSelect;
    if (in[4] & 0x10)
        buttons |= DS2ButtonCross;
    if (in[4] & 0x20)
        buttons |= DS2ButtonCircle;
    if (in[4] & 0x40)
        buttons |= DS2ButtonSquare;
    if (in[4] & 0x80)
        buttons |= DS2ButtonTriangle;

    if (lt > 0)
        buttons |= DS2ButtonL2;
    if (rt > 0)
        buttons |= DS2ButtonR2;

    out->nButtonState = ~buttons;
    out->PressureUp = (buttons & DS2ButtonUp) ? 0xFF : 0x00;
    out->PressureDown = (buttons & DS2ButtonDown) ? 0xFF : 0x00;
    out->PressureLeft = (buttons & DS2ButtonLeft) ? 0xFF : 0x00;
    out->PressureRight = (buttons & DS2ButtonRight) ? 0xFF : 0x00;
    out->PressureTriangle = (buttons & DS2ButtonTriangle) ? 0xFF : 0x00;
    out->PressureCircle = (buttons & DS2ButtonCircle) ? 0xFF : 0x00;
    out->PressureCross = (buttons & DS2ButtonCross) ? 0xFF : 0x00;
    out->PressureSquare = (buttons & DS2ButtonSquare) ? 0xFF : 0x00;
    out->PressureL1 = (buttons & DS2ButtonL1) ? 0xFF : 0x00;
    out->PressureR1 = (buttons & DS2ButtonR1) ? 0xFF : 0x00;
    out->PressureL2 = lt > 0x3FF ? 0xFF : (lt >> 2);
    out->PressureR2 = rt > 0x3FF ? 0xFF : (rt >> 2);
}

static int xboxusb_decode_leb128(const u8 *data, int len, u32 *out)
{
    u32 val = 0;
    int i;

    for (i = 0; i < 4 && i < len; i++) {
        val |= (u32)(data[i] & 0x7F) << (i * 7);
        if ((data[i] & 0x80) == 0)
            break;
    }

    *out = val;
    return (i < len) ? (i + 1) : len;
}

static void xboxusb_handle_rx_packet(int pad, const u8 *data, int bytes, u8 *initState, int *waitTicks)
{
    if (bytes <= 0)
        return;

    if (ds34pad[pad].xbox_proto == XBOX_PROTO_DUALSENSE) {
        struct ds2report translated;
        uint8_t ps_btn = 0;
        if (dualsense_usb_translate(data, bytes, &translated, &ps_btn)) {
            WaitSema(ds34pad[pad].sema);
            ds34pad[pad].xbox_input_seen = 1;
            mips_memcpy(&ds34pad[pad].ds2, &translated, sizeof(translated));
            padMacroPerform(&ds34pad[pad].ds2, ps_btn);
            SignalSema(ds34pad[pad].sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
        return;
    }

    if (ds34pad[pad].xbox_proto == XBOX_PROTO_HID_GENERIC) {
        struct ds2report translated;
        uint8_t home_btn = 0;
        uint8_t slot = 0;
        if (hid_gamepad_translate_ex(&ds34pad[pad].xbox_hid_layout, data, bytes, &translated, &home_btn, &slot)) {
            int dstPad = pad;
            if (slot == 1 && ds34pad[pad].twin_child >= 0 && ds34pad[pad].twin_child < MAX_PADS)
                dstPad = ds34pad[pad].twin_child;
            WaitSema(ds34pad[dstPad].sema);
            ds34pad[pad].xbox_input_seen = 1;
            mips_memcpy(&ds34pad[dstPad].ds2, &translated, sizeof(translated));
            padMacroPerform(&ds34pad[dstPad].ds2, home_btn);
            SignalSema(ds34pad[dstPad].sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
        return;
    }

    if (ds34pad[pad].xbox_proto == XBOX_PROTO_XINPUT || xboxusb_is_xinput_packet(data, bytes)) {
        if (xboxusb_is_xinput_packet(data, bytes)) {
            WaitSema(ds34pad[pad].sema);
            ds34pad[pad].xbox_proto = XBOX_PROTO_XINPUT;
            ds34pad[pad].xbox_input_seen = 1;
            if (!xbox_axis_center_valid[pad])
                xboxusb_update_xinput_axis_center(pad, data);
            xboxusb_translate_xinput(pad, data, &ds34pad[pad].ds2);
            padMacroPerform(&ds34pad[pad].ds2, 0);
            if (xinput_is_reset_combo(data, bytes))
                xinput_apply_reset_ds2_report(&ds34pad[pad].ds2);
            SignalSema(ds34pad[pad].sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
    }

    if (xboxusb_is_input_packet(data) && bytes >= 18) {
        WaitSema(ds34pad[pad].sema);
        ds34pad[pad].xbox_input_seen = 1;
        if (!xbox_axis_center_valid[pad])
            xboxusb_update_axis_center(pad, data);
        xboxusb_translate_input(pad, data, &ds34pad[pad].ds2);
        padMacroPerform(&ds34pad[pad].ds2, 0);
        SignalSema(ds34pad[pad].sema);
        *initState = XBOX_INIT_SENT;
        return;
    }

    if (bytes >= 4) {
        u8 cmd = data[0];
        u8 opt = data[1];
        u8 seq = data[2];
        u32 pktLen = 0;
        u32 chunkOffset = 0;
        int pos = 3;

        pos += xboxusb_decode_leb128(data + pos, bytes - pos, &pktLen);
        if ((opt & GIP_OPT_CHUNK) && pos < bytes)
            pos += xboxusb_decode_leb128(data + pos, bytes - pos, &chunkOffset);

        if (opt & GIP_OPT_CHUNK_START) {
            ds34pad[pad].xbox_chunk_len = (u16)chunkOffset;
            chunkOffset = 0;
        }

        if (opt & GIP_OPT_ACK) {
            u16 ackLen = (u16)(chunkOffset + pktLen);
            u16 rem = 0;
            if ((opt & GIP_OPT_CHUNK) && ds34pad[pad].xbox_chunk_len >= ackLen)
                rem = (u16)(ds34pad[pad].xbox_chunk_len - ackLen);
            xboxusb_send_gip_ack(pad, cmd, opt, seq, ackLen, rem);
        }

        if ((opt & GIP_OPT_INTERNAL) && (opt & 0x0F) == 0) {
            if (cmd == GIP_CMD_ANNOUNCE) {
                ds34pad[pad].xbox_chunk_len = 0;
                xboxusb_send_packet(pad, xboxone_identify_req, sizeof(xboxone_identify_req), 0);
                *initState = XBOX_INIT_IDENTIFYING;
                *waitTicks = 0;
            } else if (cmd == GIP_CMD_IDENTIFY) {
                if ((opt & GIP_OPT_CHUNK) == 0 || pktLen == 0) {
                    ds34pad[pad].xbox_chunk_len = 0;
                    if (!ds34pad[pad].xbox_input_seen) {
                        xboxusb_send_gip_startup(pad);
                        *initState = XBOX_INIT_SENT;
                        *waitTicks = 0;
                    }
                }
            }
        }
    }
}

static void xboxusb_poll_thread(void *arg)
{
    int pad, ret;
    int rxPending[MAX_PADS];
    u32 lastGen[MAX_PADS];
    u8 initState[MAX_PADS];
    int waitTicks[MAX_PADS];
    int initRetries[MAX_PADS];

    for (pad = 0; pad < MAX_PADS; pad++) {
        rxPending[pad] = 0;
        lastGen[pad] = 0;
        initState[pad] = XBOX_INIT_WAIT_ANNOUNCE;
        waitTicks[pad] = 0;
        initRetries[pad] = 0;
    }

    while (1) {
        int anyActive = 0;
        int anyInputSeen = 0;
        int anyHandled = 0;

        while (PollSema(xbox_poll_sema) == 0)
            ;

        for (pad = 0; pad < MAX_PADS; pad++) {
            if (ds34pad[pad].type != XBOX_USB ||
                ds34pad[pad].devId < 0 ||
                !(ds34pad[pad].status & DS34USB_STATE_CONFIGURED) ||
                ds34pad[pad].interruptEndp < 0) {
                rxPending[pad] = 0;
                xbox_poll_done[pad] = 0;
                initState[pad] = XBOX_INIT_WAIT_ANNOUNCE;
                waitTicks[pad] = 0;
                initRetries[pad] = 0;
                continue;
            }

            if (lastGen[pad] != ds34pad[pad].xbox_gen) {
                lastGen[pad] = ds34pad[pad].xbox_gen;
                rxPending[pad] = 0;
                xbox_poll_done[pad] = 0;
                initState[pad] = XBOX_INIT_WAIT_ANNOUNCE;
                waitTicks[pad] = 0;
                initRetries[pad] = 0;

                if (ds34pad[pad].xbox_proto == XBOX_PROTO_XINPUT) {
                    xboxusb_send_gip_startup(pad);
                    initState[pad] = XBOX_INIT_SENT;
                } else if (ds34pad[pad].xbox_proto == XBOX_PROTO_DUALSENSE) {
                    ds34pad[pad].status |= DS34USB_STATE_INIT_SENT;
                    initState[pad] = XBOX_INIT_SENT;
                } else if (ds34pad[pad].xbox_proto == XBOX_PROTO_HID_GENERIC) {
                    xboxusb_init_hid_descriptor(pad);
                    ds34pad[pad].status |= DS34USB_STATE_INIT_SENT;
                    initState[pad] = XBOX_INIT_SENT;
                }
            }

            if (ds34pad[pad].xbox_hid_rejected)
                continue;

            anyActive = 1;
            if (ds34pad[pad].xbox_input_seen)
                anyInputSeen = 1;

            if (rxPending[pad] && xbox_poll_done[pad]) {
                int rxRes = xbox_poll_result[pad];
                int rxLen = xbox_poll_bytes[pad];
                xbox_poll_done[pad] = 0;
                rxPending[pad] = 0;
                anyHandled = 1;

                if (rxRes == USB_RC_OK && rxLen > 0)
                    xboxusb_handle_rx_packet(pad, xbox_poll_buf[pad], rxLen, &initState[pad], &waitTicks[pad]);
            }

            if (!rxPending[pad] && !ds34pad[pad].xbox_hid_rejected &&
                ds34pad[pad].type == XBOX_USB &&
                (ds34pad[pad].status & DS34USB_STATE_CONFIGURED) &&
                ds34pad[pad].interruptEndp >= 0) {
                int readLen = (ds34pad[pad].xbox_packet_size > 0 && ds34pad[pad].xbox_packet_size <= MAX_BUFFER_SIZE)
                                  ? ds34pad[pad].xbox_packet_size
                                  : MAX_BUFFER_SIZE;
                u32 tag = (u32)(pad & 0x0F) | ((ds34pad[pad].xbox_gen & 0x0FFFFFFF) << 4);
                xbox_poll_done[pad] = 0;
                xbox_poll_result[pad] = 1;
                xbox_poll_bytes[pad] = 0;
                ret = UsbInterruptTransfer(ds34pad[pad].interruptEndp, xbox_poll_buf[pad], readLen, xboxusb_poll_cb, (void *)tag);
                if (ret == USB_RC_OK)
                    rxPending[pad] = 1;
            }
        }

        if (!anyActive) {
            DelayThread(10000);
            continue;
        }

        if (anyInputSeen) {
            /* Once gamepad input is flowing, always pace USB interrupt polling to 125 Hz (8 ms,
             * 2x the PS2 60 Hz frame poll rate). Prevents 250-1000 Hz USB OHCI interrupt storms
             * from preempting Ethernet (udpfs_smap) and FMV audio/video streaming on IOP. */
            DelayThread(8000);
        } else if (!anyHandled) {
            DelayThread(10000);
        } else {
            continue;
        }

        for (pad = 0; pad < MAX_PADS; pad++) {
            if (ds34pad[pad].type == XBOX_USB &&
                (ds34pad[pad].status & DS34USB_STATE_CONFIGURED) &&
                !ds34pad[pad].xbox_input_seen &&
                ds34pad[pad].xbox_proto == XBOX_PROTO_GIP) {
                waitTicks[pad]++;
                if (initState[pad] == XBOX_INIT_WAIT_ANNOUNCE && waitTicks[pad] >= 25) {
                    xboxusb_send_gip_startup(pad);
                    initState[pad] = XBOX_INIT_SENT;
                    waitTicks[pad] = 0;
                    initRetries[pad]++;
                } else if (initState[pad] == XBOX_INIT_IDENTIFYING && waitTicks[pad] >= 15) {
                    xboxusb_send_gip_startup(pad);
                    initState[pad] = XBOX_INIT_SENT;
                    waitTicks[pad] = 0;
                    initRetries[pad]++;
                } else if (initState[pad] == XBOX_INIT_SENT && waitTicks[pad] >= 100 && initRetries[pad] < 3) {
                    xboxusb_send_gip_startup(pad);
                    waitTicks[pad] = 0;
                    initRetries[pad]++;
                }
            }
        }
    }
}

static void xboxusb_update_axis_center(int pad, const u8 *data)
{
    const u8 *in = data;

    xbox_axis_center[pad][0] = (short)((in[11] << 8) | in[10]);
    xbox_axis_center[pad][1] = (short)((in[13] << 8) | in[12]);
    xbox_axis_center[pad][2] = (short)((in[15] << 8) | in[14]);
    xbox_axis_center[pad][3] = (short)((in[17] << 8) | in[16]);
    xbox_axis_center_valid[pad] = 1;
}

static void xboxusb_update_xinput_axis_center(int pad, const u8 *data)
{
    const u8 *in = data;

    xbox_axis_center[pad][0] = (short)((in[7] << 8) | in[6]);
    xbox_axis_center[pad][1] = (short)((in[9] << 8) | in[8]);
    xbox_axis_center[pad][2] = (short)((in[11] << 8) | in[10]);
    xbox_axis_center[pad][3] = (short)((in[13] << 8) | in[12]);
    xbox_axis_center_valid[pad] = 1;
}

static int xboxusb_axis_to_ds2_centered(int pad, int axis, u8 low, u8 high, int invert)
{
    int value = (short)((high << 8) | low);
    int center = xbox_axis_center_valid[pad] ? xbox_axis_center[pad][axis] : 0;
    int delta = value - center;

    if (delta > -12000 && delta < 12000)
        delta = 0;

    if (invert)
        delta = -delta;

    value = (delta >> 8) + 128;
    if (value < 0)
        value = 0;
    if (value > 255)
        value = 255;

    return value;
}

static void xboxusb_translate_input(int pad, const u8 *in, struct ds2report *out)
{
    xboxusb_apply_buttons(in, out);
    out->LeftStickX = xboxusb_axis_to_ds2_centered(pad, 0, in[10], in[11], 0);
    out->LeftStickY = xboxusb_axis_to_ds2_centered(pad, 1, in[12], in[13], 1);
    out->RightStickX = xboxusb_axis_to_ds2_centered(pad, 2, in[14], in[15], 0);
    out->RightStickY = xboxusb_axis_to_ds2_centered(pad, 3, in[16], in[17], 1);
}

static void xboxusb_translate_xinput(int pad, const u8 *in, struct ds2report *out)
{
    u16 buttons = 0;

    if (in[2] & 0x01)
        buttons |= DS2ButtonUp;
    if (in[2] & 0x02)
        buttons |= DS2ButtonDown;
    if (in[2] & 0x04)
        buttons |= DS2ButtonLeft;
    if (in[2] & 0x08)
        buttons |= DS2ButtonRight;
    if (in[2] & 0x10)
        buttons |= DS2ButtonStart;
    if (in[2] & 0x20)
        buttons |= DS2ButtonSelect;
    if (in[2] & 0x40)
        buttons |= DS2ButtonL3;
    if (in[2] & 0x80)
        buttons |= DS2ButtonR3;

    if (in[3] & 0x01)
        buttons |= DS2ButtonL1;
    if (in[3] & 0x02)
        buttons |= DS2ButtonR1;
    if (in[3] & 0x10)
        buttons |= DS2ButtonCross;
    if (in[3] & 0x20)
        buttons |= DS2ButtonCircle;
    if (in[3] & 0x40)
        buttons |= DS2ButtonSquare;
    if (in[3] & 0x80)
        buttons |= DS2ButtonTriangle;

    if (in[4] > 0)
        buttons |= DS2ButtonL2;
    if (in[5] > 0)
        buttons |= DS2ButtonR2;

    out->nButtonState = ~buttons;
    out->LeftStickX = xboxusb_axis_to_ds2_centered(pad, 0, in[6], in[7], 0);
    out->LeftStickY = xboxusb_axis_to_ds2_centered(pad, 1, in[8], in[9], 1);
    out->RightStickX = xboxusb_axis_to_ds2_centered(pad, 2, in[10], in[11], 0);
    out->RightStickY = xboxusb_axis_to_ds2_centered(pad, 3, in[12], in[13], 1);

    out->PressureUp = (buttons & DS2ButtonUp) ? 0xFF : 0x00;
    out->PressureDown = (buttons & DS2ButtonDown) ? 0xFF : 0x00;
    out->PressureLeft = (buttons & DS2ButtonLeft) ? 0xFF : 0x00;
    out->PressureRight = (buttons & DS2ButtonRight) ? 0xFF : 0x00;
    out->PressureTriangle = (buttons & DS2ButtonTriangle) ? 0xFF : 0x00;
    out->PressureCircle = (buttons & DS2ButtonCircle) ? 0xFF : 0x00;
    out->PressureCross = (buttons & DS2ButtonCross) ? 0xFF : 0x00;
    out->PressureSquare = (buttons & DS2ButtonSquare) ? 0xFF : 0x00;
    out->PressureL1 = (buttons & DS2ButtonL1) ? 0xFF : 0x00;
    out->PressureR1 = (buttons & DS2ButtonR1) ? 0xFF : 0x00;
    out->PressureL2 = in[4];
    out->PressureR2 = in[5];
}

static u8 xboxusb_next_seq(int pad)
{
    ds34pad[pad].xbox_seq++;
    if (ds34pad[pad].xbox_seq == 0)
        ds34pad[pad].xbox_seq = 1;
    return ds34pad[pad].xbox_seq;
}

static int xboxusb_send_packet(int pad, const u8 *data, int len, int keepSeq)
{
    int ret, ticks;

    if (ds34pad[pad].outEndp < 0 || len <= 0 || len > MAX_BUFFER_SIZE)
        return 0;

    while (PollSema(ds34pad[pad].cmd_sema) == 0)
        ;

    mips_memset(xbox_tx_buf, 0, sizeof(xbox_tx_buf));
    mips_memcpy(xbox_tx_buf, data, len);
    if (!keepSeq && len >= 3)
        xbox_tx_buf[2] = xboxusb_next_seq(pad);

    xbox_tx_result = 1;
    ret = UsbInterruptTransfer(ds34pad[pad].outEndp, xbox_tx_buf, len, xboxusb_tx_cb, (void *)pad);
    if (ret != USB_RC_OK)
        return 0;

    for (ticks = 0; ticks < 40; ticks++) {
        if (PollSema(ds34pad[pad].cmd_sema) == 0) {
            ret = (xbox_tx_result == USB_RC_OK);
            xbox_tx_result = 1;
            return ret;
        }
        DelayThread(5000);
    }

    return 0;
}

static void xboxusb_send_gip_ack(int pad, u8 cmd, u8 opt, u8 seq, u16 ackLen, u16 remaining)
{
    u8 ack[13];
    u8 clientId = opt & 0x0F;

    ack[0] = GIP_CMD_ACK;
    ack[1] = GIP_OPT_INTERNAL | clientId;
    ack[2] = seq;
    ack[3] = 0x09;
    ack[4] = 0x00;
    ack[5] = cmd;
    ack[6] = GIP_OPT_INTERNAL | clientId;
    ack[7] = ackLen & 0xFF;
    ack[8] = (ackLen >> 8) & 0xFF;
    ack[9] = 0x00;
    ack[10] = 0x00;
    ack[11] = remaining & 0xFF;
    ack[12] = (remaining >> 8) & 0xFF;

    xboxusb_send_packet(pad, ack, sizeof(ack), 1);
}

static void xboxusb_send_gip_startup(int pad)
{
    if ((ds34pad[pad].status & DS34USB_STATE_CONFIGURED) == 0)
        return;

    if (ds34pad[pad].xbox_proto == XBOX_PROTO_XINPUT) {
        xboxusb_send_packet(pad, xinput_led_p1, sizeof(xinput_led_p1), 1);
        ds34pad[pad].status |= DS34USB_STATE_INIT_SENT;
        return;
    }

    xboxusb_send_packet(pad, xboxone_power_on, sizeof(xboxone_power_on), 0);
    DelayThread(10000);
    if (ds34pad[pad].vid == XBOX_VENDOR_MICROSOFT && ds34pad[pad].pid == 0x02EA) {
        xboxusb_send_packet(pad, xboxone_s_init, sizeof(xboxone_s_init), 0);
        DelayThread(10000);
    }
    xboxusb_send_packet(pad, xboxone_led_on, sizeof(xboxone_led_on), 0);
    DelayThread(10000);
    xboxusb_send_packet(pad, xboxone_auth_done, sizeof(xboxone_auth_done), 0);
    DelayThread(10000);
    xboxusb_send_packet(pad, xboxone_rumble_init, sizeof(xboxone_rumble_init), 0);

    ds34pad[pad].status |= DS34USB_STATE_INIT_SENT;
}

static int LEDRumble(u8 *led, u8 lrum, u8 rrum, int pad)
{
    int ret = 0;

    PollSema(ds34pad[pad].cmd_sema);

    mips_memset(usb_buf, 0, sizeof(usb_buf));

    if (ds34pad[pad].type == DS3) {
        mips_memcpy(usb_buf, output_01_report, sizeof(output_01_report));

        usb_buf[1] = 0xFE; // rt
        usb_buf[2] = rrum; // rp
        usb_buf[3] = 0xFE; // lt
        usb_buf[4] = lrum; // lp

        usb_buf[9] = led[0] & 0x7F; // LED Conf

        if (led[3]) // means charging, so blink
        {
            usb_buf[13] = 0x32;
            usb_buf[18] = 0x32;
            usb_buf[23] = 0x32;
            usb_buf[28] = 0x32;
        }

        ret = UsbControlTransfer(ds34pad[pad].controlEndp, REQ_USB_OUT, USB_REQ_SET_REPORT, (HID_USB_SET_REPORT_OUTPUT << 8) | 0x01, 0, sizeof(output_01_report), usb_buf, usb_cmd_cb, (void *)pad);
    } else if (ds34pad[pad].type == DS4) {
        usb_buf[0] = 0x05;
        usb_buf[1] = 0xFF;

        usb_buf[4] = rrum * 255; // ds4 has full control
        usb_buf[5] = lrum;

        usb_buf[6] = led[0]; // r
        usb_buf[7] = led[1]; // g
        usb_buf[8] = led[2]; // b

        if (led[3]) // means charging, so blink
        {
            usb_buf[9] = 0x80;  // Time to flash bright (255 = 2.5 seconds)
            usb_buf[10] = 0x80; // Time to flash dark (255 = 2.5 seconds)
        }

        ret = UsbInterruptTransfer(ds34pad[pad].outEndp, usb_buf, 32, usb_cmd_cb, (void *)pad);
    }

    ds34pad[pad].oldled[0] = led[0];
    ds34pad[pad].oldled[1] = led[1];
    ds34pad[pad].oldled[2] = led[2];
    ds34pad[pad].oldled[3] = led[3];

    return ret;
}

static unsigned int timeout(void *arg)
{
    int sema = (int)arg;
    iSignalSema(sema);
    return 0;
}

static void TransferWait(int sema)
{
    TransferWaitTimeout(sema, 200000);
}

static void TransferWaitTimeout(int sema, u32 timeout_lo)
{
    iop_sys_clock_t cmd_timeout;

    cmd_timeout.lo = timeout_lo;
    cmd_timeout.hi = 0;

    if (SetAlarm(&cmd_timeout, timeout, (void *)sema) == 0) {
        WaitSema(sema);
        CancelAlarm(timeout, (void *)sema);
    }
}

void ds34usb_set_rumble(u8 lrum, u8 rrum, int port)
{
    WaitSema(ds34pad[port].sema);

    ds34pad[port].update_rum = 1;
    ds34pad[port].lrum = lrum;
    ds34pad[port].rrum = rrum;

    SignalSema(ds34pad[port].sema);
}

int ds34usb_get_data(u8 *dst, int size, int port)
{
    int ret = 0;

    WaitSema(ds34pad[port].sema);

    if (ds34pad[port].type == XBOX_USB) {
        mips_memcpy(dst, ds34pad[port].data, size);
        ret = ds34pad[port].analog_btn & 1;
        SignalSema(ds34pad[port].sema);
        return ret;
    }

    PollSema(ds34pad[port].sema);

    ret = UsbInterruptTransfer(ds34pad[port].interruptEndp, usb_buf, MAX_BUFFER_SIZE, usb_data_cb, (void *)port);

    if (ret == USB_RC_OK) {
        if (ds34pad[port].type == XBOX_USB)
            TransferWaitTimeout(ds34pad[port].sema, 2000);
        else
            TransferWait(ds34pad[port].sema);
        if (!usb_resulCode)
            readReport(usb_buf, port);

        usb_resulCode = 1;
    } else {
        DPRINTF("DS34USB: ds34usb_get_data usb transfer error %d\n", ret);
    }

    mips_memcpy(dst, ds34pad[port].data, size);
    ret = ds34pad[port].analog_btn & 1;

    if (ds34pad[port].update_rum) {
        if (ds34pad[port].type != XBOX_USB) {
            ret = LEDRumble(ds34pad[port].oldled, ds34pad[port].lrum, ds34pad[port].rrum, port);
            if (ret == USB_RC_OK)
                TransferWait(ds34pad[port].cmd_sema);
            else
                DPRINTF("DS34USB: LEDRumble usb transfer error %d\n", ret);
        }
        ds34pad[port].update_rum = 0;
    }

    SignalSema(ds34pad[port].sema);

    return ret;
}

void ds34usb_set_mode(int mode, int lock, int port)
{
    if (lock == 3)
        ds34pad[port].analog_btn = 3;
    else
        ds34pad[port].analog_btn = mode;
}

void ds34usb_reset()
{
    int pad;

    for (pad = 0; pad < MAX_PADS; pad++)
        usb_release(pad);
}

int ds34usb_get_status(int port)
{
    int ret;

    WaitSema(ds34pad[port].sema);
    if (ds34pad[port].type == XBOX_USB && (ds34pad[port].devId >= 0 || ds34pad[port].twin_parent >= 0)) {
        if (ds34pad[port].xbox_hid_rejected)
            ret = DS34USB_STATE_DISCONNECTED;
        else
            ret = DS34USB_STATE_RUNNING | DS34USB_STATE_CONNECTED | DS34USB_STATE_CONFIGURED | DS34USB_STATE_AUTHORIZED;
    } else
        ret = ds34pad[port].status;
    SignalSema(ds34pad[port].sema);

    return ret;
}

int ds34usb_get_model(int port)
{
    int ret;

    WaitSema(ds34pad[port].sema);
    if (ds34pad[port].type == GUITAR_GH || ds34pad[port].type == GUITAR_RB) {
        ret = MODEL_GUITAR;
    } else {
        ret = MODEL_PS2;
    }
    SignalSema(ds34pad[port].sema);

    return ret;
}

int ds34usb_init(u8 pads, u8 options)
{
    int pad;
    iop_thread_t thread;

    for (pad = 0; pad < MAX_PADS; pad++) {
        ds34pad[pad].status = 0;
        ds34pad[pad].devId = -1;
        ds34pad[pad].oldled[0] = 0;
        ds34pad[pad].oldled[1] = 0;
        ds34pad[pad].oldled[2] = 0;
        ds34pad[pad].oldled[3] = 0;
        ds34pad[pad].lrum = 0;
        ds34pad[pad].rrum = 0;
        ds34pad[pad].update_rum = 1;
        ds34pad[pad].sema = -1;
        ds34pad[pad].cmd_sema = -1;
        ds34pad[pad].controlEndp = -1;
        ds34pad[pad].interruptEndp = -1;
        ds34pad[pad].outEndp = -1;
        ds34pad[pad].vid = 0;
        ds34pad[pad].pid = 0;
        ds34pad[pad].xbox_seq = 0;
        ds34pad[pad].xbox_chunk_len = 0;
        ds34pad[pad].xbox_gen = 0;
        ds34pad[pad].xbox_proto = XBOX_PROTO_GIP;
        ds34pad[pad].xbox_intf_num = 0;
        ds34pad[pad].xbox_packet_size = 0;
        ds34pad[pad].xbox_input_seen = 0;
        ds34pad[pad].xbox_hid_ready = 0;
        ds34pad[pad].xbox_hid_rejected = 0;
        ds34pad[pad].xbox_hid_cand_count = 0;
        ds34pad[pad].xbox_hid_active_cand = 0;
        ds34pad[pad].xbox_has_boot_kbd = 0;
        ds34pad[pad].twin_parent = -1;
        ds34pad[pad].twin_child = -1;
        mips_memset(ds34pad[pad].xbox_hid_cands, 0, sizeof(ds34pad[pad].xbox_hid_cands));
        mips_memset(&ds34pad[pad].xbox_hid_layout, 0, sizeof(ds34pad[pad].xbox_hid_layout));
        ds34pad[pad].enabled = (pads >> pad) & 1;
        ds34pad[pad].type = 0;

        ds34pad[pad].data[0] = 0xFF;
        ds34pad[pad].data[1] = 0xFF;
        ds34pad[pad].analog_btn = 0;

        mips_memset(&ds34pad[pad].data[2], 0x7F, 4);
        mips_memset(&ds34pad[pad].data[6], 0x00, 12);

        ds34pad[pad].sema = CreateMutex(IOP_MUTEX_UNLOCKED);
        ds34pad[pad].cmd_sema = CreateMutex(IOP_MUTEX_UNLOCKED);

        if (ds34pad[pad].sema < 0 || ds34pad[pad].cmd_sema < 0) {
            DPRINTF("DS34USB: Failed to allocate I/O semaphore.\n");
            return 0;
        }
    }

    if (UsbRegisterDriver(&usb_driver) != USB_RC_OK) {
        DPRINTF("DS34USB: Error registering USB devices\n");
        return 0;
    }

    xbox_poll_sema = CreateMutex(IOP_MUTEX_LOCKED);
    if (xbox_poll_sema < 0) {
        DPRINTF("DS34USB: Failed to allocate Xbox poll semaphore.\n");
        return 0;
    }

    thread.attr = TH_C;
    thread.thread = xboxusb_poll_thread;
    thread.priority = 40;
    thread.stacksize = 0x1000;
    thread.option = 0;

    xbox_poll_tid = CreateThread(&thread);
    if (xbox_poll_tid >= 0)
        StartThread(xbox_poll_tid, NULL);

    return 1;
}

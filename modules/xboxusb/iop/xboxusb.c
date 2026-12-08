#include "types.h"
#include "loadcore.h"
#include "sifrpc.h"
#include "stdio.h"
#include "sysclib.h"
#include "thbase.h"
#include "thsemap.h"
#include "usbd.h"
#include "usbd_macro.h"
#include "ds34common.h"
#include "hid_gamepad.h"

IRX_ID("xboxusb", 1, 1);

#define XBOXUSB_BIND_RPC_ID 0x18E38791
#define XBOXUSB_GET_RAW     1
#define XBOXUSB_GET_DATA    2

#define XBOX_VENDOR_MICROSOFT          0x045E
#define XBOX_VENDOR_GAMESIR            0x3537
#define XBOX_PID_GAMESIR_KALEID        0x1012
#define XBOX_PID_GAMESIR_KALEID_XINPUT 0x1086
#define DS5_PID                        0x0CE6
#define DS5_EDGE_PID                   0x0DF2

#define USB_CLASS_MASS_STOR  0x08
#define XBOX_GIP_SUBCLASS    0x47
#define XBOX_GIP_PROTOCOL    0xD0
#define XBOX_XINPUT_SUBCLASS 0x5D
#define XBOX_XINPUT_PROTOCOL 0x01

#define XBOX_PROTO_GIP         0
#define XBOX_PROTO_XINPUT      1
#define XBOX_PROTO_DUALSENSE   2
#define XBOX_PROTO_HID_GENERIC 3

#define HID_DESC_MAX_LEN   1024
#define MAX_HID_CANDIDATES 4
#define USB_DT_HID         0x21
#define USB_DT_REPORT      0x22
#define HID_REQ_SET_IDLE   0x0A

#define XBOXUSB_STATE_CONNECTED  0x01
#define XBOXUSB_STATE_CONFIGURED 0x02
#define XBOXUSB_STATE_RUNNING    0x04
#define XBOXUSB_STATE_INIT_SENT  0x08
#define XBOXUSB_STATE_ANNOUNCED  0x10
#define XBOXUSB_STATE_IDENTIFIED 0x20
#define XBOXUSB_STATE_INPUT_SEEN 0x40
#define XBOXUSB_STATE_XINPUT     0x80

#define GIP_CMD_ACK          0x01
#define GIP_CMD_ANNOUNCE     0x02
#define GIP_CMD_STATUS       0x03
#define GIP_CMD_IDENTIFY     0x04
#define GIP_CMD_POWER        0x05
#define GIP_CMD_AUTHENTICATE 0x06
#define GIP_CMD_VIRTUAL_KEY  0x07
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

#define RAW_REPORT_SIZE      64
#define RPC_REPORT_SIZE      72
#define XBOXUSB_INPUT_PACKET GIP_CMD_INPUT

typedef struct
{
    u8 intfNum;
    u8 packetSize;
    u16 reportDescLen;
    UsbEndpointDescriptor *epInDesc;
    UsbEndpointDescriptor *epOutDesc;
} hid_intf_candidate_t;

typedef struct xboxusb_device
{
    int devId;
    int sema;
    int transferSema;
    int txSema;
    int controlEndp;
    int interruptEndp;
    int interruptOutEndp;
    u32 generation;
    u16 vid;
    u16 pid;
    u16 gipChunkLength;
    u8 status;
    u8 proto;
    u8 intfNum;
    u8 epIn;
    u8 epOut;
    u8 packetSize;
    u8 reportLen;
    u8 seq;
    u8 inputSeen;
    u8 hidReady;
    u8 hidRejected;
    u8 hidCandCount;
    u8 hidActiveCand;
    u8 hasBootKbdOrMouse;
    hid_intf_candidate_t hidCands[MAX_HID_CANDIDATES];
    hid_gamepad_layout_t hidLayout;
    u8 report[RAW_REPORT_SIZE];
    struct ds2report ds2;
} xboxusb_device;

static xboxusb_device xboxpad;
static u8 usb_buf[RAW_REPORT_SIZE + 32] __attribute((aligned(4))) = {0};
static u8 tx_buf[RAW_REPORT_SIZE + 32] __attribute((aligned(4))) = {0};
static u8 hid_desc_buf[HID_DESC_MAX_LEN + 16] __attribute((aligned(4))) = {0};
static volatile int usb_result = 1;
static volatile int usb_bytes = 0;
static volatile int usb_tx_result = 1;
static volatile int usb_tx_bytes = 0;
static int rpc_buf[RPC_REPORT_SIZE] __attribute((aligned(16)));

static const u8 xboxone_identify_req[] = {0x04, 0x20, 0x00, 0x00};
static const u8 xboxone_power_on[] = {0x05, 0x20, 0x00, 0x01, 0x00};
static const u8 xboxone_s_init[] = {0x05, 0x20, 0x00, 0x0F, 0x06};
static const u8 xboxone_led_on[] = {0x0A, 0x20, 0x00, 0x03, 0x00, 0x01, 0x14};
static const u8 xboxone_auth_done[] = {0x06, 0x20, 0x00, 0x02, 0x01, 0x00};
static const u8 xboxone_rumble_init[] = {0x09, 0x00, 0x00, 0x09, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEB};
static const u8 xinput_led_p1[] = {0x01, 0x03, 0x06};

static int xboxusb_is_supported_device(int devId, UsbDeviceDescriptor *device);
static UsbInterfaceDescriptor *xboxusb_find_interface(int devId, UsbDeviceDescriptor *device, UsbConfigDescriptor *config,
                                                      u8 *protoOut, hid_intf_candidate_t *candsOut, u8 *candCountOut, u8 *hasBootOut);
static int xboxusb_init_hid_descriptor(void);
static int usb_probe(int devId);
static int usb_connect(int devId);
static int usb_disconnect(int devId);
static void xboxusb_reset_ds2(void);
static void usb_release(void);
static void usb_config_set(int result, int count, void *arg);
static void usb_data_cb(int resultCode, int bytes, void *arg);
static void usb_tx_cb(int resultCode, int bytes, void *arg);
static u8 xboxusb_next_seq(void);
static int xboxusb_send_packet(const u8 *data, int len, int keepSeq);
static void xboxusb_send_gip_ack(u8 cmd, u8 opt, u8 seq, u16 ackLen, u16 remaining);
static void xboxusb_send_gip_startup(void);
static void xboxusb_handle_rx_packet(const u8 *data, int bytes, u8 *initState, int *waitTicks);
static void xboxusb_poll_thread(void *arg);
static int xboxusb_is_input_packet(const u8 *in);
static int xboxusb_is_xinput_packet(const u8 *in, int bytes);
static int xboxusb_axis_to_ds2(u8 low, u8 high);
static void xboxusb_translate_input(const u8 *in, struct ds2report *out);
static void xboxusb_translate_xinput(const u8 *in, struct ds2report *out);
static void xboxusb_get_raw(char *dst, int size);
static void xboxusb_get_data(char *dst, int size);

static UsbDriver usb_driver = {NULL, NULL, "xboxusb", usb_probe, usb_connect, usb_disconnect};

static void xboxusb_memset(void *dst, int value, int size)
{
    u8 *out = dst;
    int i;

    for (i = 0; i < size; i++)
        out[i] = value;
}

static void xboxusb_memcpy(void *dst, const void *src, int size)
{
    u8 *out = dst;
    const u8 *in = src;
    int i;

    for (i = 0; i < size; i++)
        out[i] = in[i];
}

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

    xboxusb_memset(cand, 0, sizeof(*cand));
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
                    if (maxPkt <= 0 || maxPkt > RAW_REPORT_SIZE)
                        maxPkt = RAW_REPORT_SIZE;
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
                        xboxusb_memcpy(&candsOut[candCount], &cand, sizeof(cand));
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

static int usb_probe(int devId)
{
    UsbDeviceDescriptor *device;

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    if (device == NULL)
        return 0;

    return xboxusb_is_supported_device(devId, device);
}

static int usb_connect(int devId)
{
    UsbDeviceDescriptor *device;
    UsbConfigDescriptor *config;
    UsbInterfaceDescriptor *interface;
    UsbEndpointDescriptor *endpoint;
    int epCount;
    int maxPkt;

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    config = (UsbConfigDescriptor *)UsbGetDeviceStaticDescriptor(devId, device, USB_DT_CONFIG);
    if (device == NULL || config == NULL)
        return 1;

    WaitSema(xboxpad.sema);
    usb_release();
    xboxusb_reset_ds2();

    xboxpad.devId = devId;
    xboxpad.vid = device->idVendor;
    xboxpad.pid = device->idProduct;
    xboxpad.status = XBOXUSB_STATE_CONNECTED;
    xboxpad.generation++;
    xboxpad.controlEndp = UsbOpenEndpoint(devId, NULL);

    interface = xboxusb_find_interface(devId, device, config, &xboxpad.proto,
                                       xboxpad.hidCands, &xboxpad.hidCandCount, &xboxpad.hasBootKbdOrMouse);
    if (interface == NULL) {
        usb_release();
        SignalSema(xboxpad.sema);
        return 1;
    }

    xboxpad.intfNum = interface->bInterfaceNumber;
    xboxpad.hidActiveCand = 0;
    if (xboxpad.proto == XBOX_PROTO_XINPUT)
        xboxpad.status |= XBOXUSB_STATE_XINPUT;

    if (xboxpad.proto == XBOX_PROTO_HID_GENERIC && xboxpad.hidCandCount > 0) {
        hid_intf_candidate_t *c0 = &xboxpad.hidCands[0];
        xboxpad.intfNum = c0->intfNum;
        if (c0->epInDesc != NULL) {
            xboxpad.interruptEndp = UsbOpenEndpointAligned(devId, c0->epInDesc);
            xboxpad.epIn = c0->epInDesc->bEndpointAddress;
            xboxpad.packetSize = c0->packetSize;
        }
        if (c0->epOutDesc != NULL) {
            xboxpad.interruptOutEndp = UsbOpenEndpointAligned(devId, c0->epOutDesc);
            xboxpad.epOut = c0->epOutDesc->bEndpointAddress;
        }
    } else {
        endpoint = (UsbEndpointDescriptor *)UsbGetDeviceStaticDescriptor(devId, interface, USB_DT_ENDPOINT);
        epCount = interface->bNumEndpoints;

        while (endpoint != NULL && epCount-- > 0) {
            if ((endpoint->bmAttributes & 0x03) == USB_ENDPOINT_XFER_INT) {
                if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN && xboxpad.interruptEndp < 0) {
                    xboxpad.interruptEndp = UsbOpenEndpointAligned(devId, endpoint);
                    xboxpad.epIn = endpoint->bEndpointAddress;
                    maxPkt = ((int)endpoint->wMaxPacketSizeHB << 8) | endpoint->wMaxPacketSizeLB;
                    if (maxPkt <= 0 || maxPkt > RAW_REPORT_SIZE)
                        maxPkt = RAW_REPORT_SIZE;
                    xboxpad.packetSize = (u8)maxPkt;
                } else if ((endpoint->bEndpointAddress & USB_ENDPOINT_DIR_MASK) == USB_DIR_OUT && xboxpad.interruptOutEndp < 0) {
                    xboxpad.interruptOutEndp = UsbOpenEndpointAligned(devId, endpoint);
                    xboxpad.epOut = endpoint->bEndpointAddress;
                }
            }

            endpoint = (UsbEndpointDescriptor *)UsbGetDeviceStaticDescriptor(devId, endpoint, USB_DT_ENDPOINT);
        }
    }

    if (xboxpad.interruptEndp < 0) {
        usb_release();
        SignalSema(xboxpad.sema);
        return 1;
    }

    if (xboxpad.controlEndp >= 0)
        UsbSetDeviceConfiguration(xboxpad.controlEndp, config->bConfigurationValue, usb_config_set, NULL);

    SignalSema(xboxpad.sema);
    return 0;
}

static int usb_disconnect(int devId)
{
    WaitSema(xboxpad.sema);

    if (xboxpad.devId == devId)
        usb_release();

    SignalSema(xboxpad.sema);
    return 0;
}

static void xboxusb_reset_ds2(void)
{
    xboxpad.ds2.nButtonState = 0xFFFF;
    xboxpad.ds2.RightStickX = 0x7F;
    xboxpad.ds2.RightStickY = 0x7F;
    xboxpad.ds2.LeftStickX = 0x7F;
    xboxpad.ds2.LeftStickY = 0x7F;
    xboxpad.ds2.PressureRight = 0;
    xboxpad.ds2.PressureLeft = 0;
    xboxpad.ds2.PressureUp = 0;
    xboxpad.ds2.PressureDown = 0;
    xboxpad.ds2.PressureTriangle = 0;
    xboxpad.ds2.PressureCircle = 0;
    xboxpad.ds2.PressureCross = 0;
    xboxpad.ds2.PressureSquare = 0;
    xboxpad.ds2.PressureL1 = 0;
    xboxpad.ds2.PressureR1 = 0;
    xboxpad.ds2.PressureL2 = 0;
    xboxpad.ds2.PressureR2 = 0;
}

static void usb_release(void)
{
    if (xboxpad.interruptEndp >= 0)
        UsbCloseEndpoint(xboxpad.interruptEndp);
    if (xboxpad.interruptOutEndp >= 0)
        UsbCloseEndpoint(xboxpad.interruptOutEndp);
    if (xboxpad.controlEndp >= 0)
        UsbCloseEndpoint(xboxpad.controlEndp);

    xboxpad.devId = -1;
    xboxpad.controlEndp = -1;
    xboxpad.interruptEndp = -1;
    xboxpad.interruptOutEndp = -1;
    xboxpad.generation++;
    xboxpad.gipChunkLength = 0;
    xboxpad.status = 0;
    xboxpad.proto = XBOX_PROTO_GIP;
    xboxpad.intfNum = 0;
    xboxpad.epIn = 0;
    xboxpad.epOut = 0;
    xboxpad.packetSize = 0;
    xboxpad.reportLen = 0;
    xboxpad.seq = 0;
    xboxpad.inputSeen = 0;
    xboxpad.hidReady = 0;
    xboxpad.hidRejected = 0;
    xboxpad.hidCandCount = 0;
    xboxpad.hidActiveCand = 0;
    xboxpad.hasBootKbdOrMouse = 0;
    xboxusb_memset(xboxpad.hidCands, 0, sizeof(xboxpad.hidCands));
    xboxusb_memset(&xboxpad.hidLayout, 0, sizeof(xboxpad.hidLayout));
    xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
    xboxusb_reset_ds2();
}

static void usb_config_set(int result, int count, void *arg)
{
    if (result == USB_RC_OK)
        xboxpad.status |= XBOXUSB_STATE_CONFIGURED | XBOXUSB_STATE_RUNNING;
}

static void usb_data_cb(int resultCode, int bytes, void *arg)
{
    usb_result = resultCode;
    usb_bytes = bytes;
    SignalSema(xboxpad.transferSema);
}

static void usb_tx_cb(int resultCode, int bytes, void *arg)
{
    usb_tx_result = resultCode;
    usb_tx_bytes = bytes;
    SignalSema(xboxpad.txSema);
}

static void xboxusb_send_hid_set_idle(u8 intfNum)
{
    int ret, ticks;

    if (xboxpad.controlEndp < 0)
        return;

    while (PollSema(xboxpad.txSema) == 0)
        ;

    usb_tx_result = 1;
    ret = UsbControlTransfer(xboxpad.controlEndp,
                             USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                             HID_REQ_SET_IDLE,
                             0,
                             intfNum,
                             0,
                             NULL,
                             usb_tx_cb,
                             NULL);
    if (ret == USB_RC_OK) {
        for (ticks = 0; ticks < 20; ticks++) {
            if (PollSema(xboxpad.txSema) == 0)
                break;
            DelayThread(5000);
        }
    }
}

static int xboxusb_switch_hid_candidate(u8 candIdx)
{
    hid_intf_candidate_t *cand;
    int newIn, newOut = -1;

    if (candIdx >= xboxpad.hidCandCount || xboxpad.devId < 0)
        return 0;

    if (candIdx == xboxpad.hidActiveCand && xboxpad.interruptEndp >= 0)
        return 1;

    cand = &xboxpad.hidCands[candIdx];
    if (cand->epInDesc == NULL)
        return 0;

    WaitSema(xboxpad.sema);
    if (xboxpad.devId < 0) {
        SignalSema(xboxpad.sema);
        return 0;
    }

    if (xboxpad.interruptEndp >= 0) {
        UsbCloseEndpoint(xboxpad.interruptEndp);
        xboxpad.interruptEndp = -1;
    }
    if (xboxpad.interruptOutEndp >= 0) {
        UsbCloseEndpoint(xboxpad.interruptOutEndp);
        xboxpad.interruptOutEndp = -1;
    }

    newIn = UsbOpenEndpointAligned(xboxpad.devId, cand->epInDesc);
    if (cand->epOutDesc != NULL)
        newOut = UsbOpenEndpointAligned(xboxpad.devId, cand->epOutDesc);

    xboxpad.interruptEndp = newIn;
    xboxpad.interruptOutEndp = newOut;
    xboxpad.intfNum = cand->intfNum;
    xboxpad.epIn = cand->epInDesc->bEndpointAddress;
    xboxpad.epOut = cand->epOutDesc != NULL ? cand->epOutDesc->bEndpointAddress : 0;
    xboxpad.packetSize = cand->packetSize;
    xboxpad.hidActiveCand = candIdx;
    SignalSema(xboxpad.sema);

    return newIn >= 0;
}

static int xboxusb_init_hid_descriptor(void)
{
    int ret, ticks;
    u8 c;
    int anyDescRead = 0;

    if (xboxpad.hidReady)
        return !xboxpad.hidRejected;

    xboxpad.hidReady = 1;
    xboxpad.hidRejected = 0;

    if (xboxpad.controlEndp < 0 || xboxpad.hidCandCount == 0) {
        if (xboxpad.hasBootKbdOrMouse) {
            xboxpad.hidRejected = 1;
            return 0;
        }
        hid_gamepad_init_fallback(&xboxpad.hidLayout, xboxpad.vid, xboxpad.pid);
        return 1;
    }

    for (c = 0; c < xboxpad.hidCandCount; c++) {
        hid_intf_candidate_t *cand = &xboxpad.hidCands[c];
        int reqLen = cand->reportDescLen;

        if (reqLen <= 0 || reqLen > HID_DESC_MAX_LEN)
            reqLen = HID_DESC_MAX_LEN;

        while (PollSema(xboxpad.txSema) == 0)
            ;

        xboxusb_memset(hid_desc_buf, 0, sizeof(hid_desc_buf));
        usb_tx_result = 1;
        usb_tx_bytes = 0;

        ret = UsbControlTransfer(xboxpad.controlEndp,
                                 USB_DIR_IN | USB_TYPE_STANDARD | USB_RECIP_INTERFACE,
                                 USB_REQ_GET_DESCRIPTOR,
                                 (USB_DT_REPORT << 8) | 0,
                                 cand->intfNum,
                                 reqLen,
                                 hid_desc_buf,
                                 usb_tx_cb,
                                 NULL);

        if (ret == USB_RC_OK) {
            for (ticks = 0; ticks < 50; ticks++) {
                if (PollSema(xboxpad.txSema) == 0) {
                    if (usb_tx_result == USB_RC_OK && usb_tx_bytes > 0) {
                        anyDescRead = 1;
                        if (hid_gamepad_parse_descriptor(hid_desc_buf, usb_tx_bytes, xboxpad.vid, xboxpad.pid, &xboxpad.hidLayout)) {
                            if (!xboxusb_switch_hid_candidate(c)) {
                                xboxpad.hidRejected = 1;
                                return 0;
                            }
                            xboxusb_send_hid_set_idle(cand->intfNum);
                            xboxpad.status |= XBOXUSB_STATE_IDENTIFIED;
                            return 1;
                        }
                    }
                    break;
                }
                DelayThread(5000);
            }
        }
    }

    if (anyDescRead || xboxpad.hasBootKbdOrMouse) {
        xboxpad.hidRejected = 1;
        WaitSema(xboxpad.sema);
        if (xboxpad.interruptEndp >= 0) {
            UsbCloseEndpoint(xboxpad.interruptEndp);
            xboxpad.interruptEndp = -1;
        }
        SignalSema(xboxpad.sema);
        return 0;
    }

    hid_gamepad_init_fallback(&xboxpad.hidLayout, xboxpad.vid, xboxpad.pid);
    xboxusb_send_hid_set_idle(xboxpad.intfNum);
    return 1;
}

static u8 xboxusb_next_seq(void)
{
    xboxpad.seq++;
    if (xboxpad.seq == 0)
        xboxpad.seq = 1;
    return xboxpad.seq;
}

static int xboxusb_send_packet(const u8 *data, int len, int keepSeq)
{
    int ret, ticks;

    if (xboxpad.interruptOutEndp < 0 || len <= 0 || len > RAW_REPORT_SIZE)
        return 0;

    while (PollSema(xboxpad.txSema) == 0)
        ;

    xboxusb_memset(tx_buf, 0, sizeof(tx_buf));
    xboxusb_memcpy(tx_buf, data, len);
    if (!keepSeq && len >= 3)
        tx_buf[2] = xboxusb_next_seq();

    usb_tx_result = 1;
    ret = UsbInterruptTransfer(xboxpad.interruptOutEndp, tx_buf, len, usb_tx_cb, NULL);
    if (ret != USB_RC_OK)
        return 0;

    for (ticks = 0; ticks < 40; ticks++) {
        if (PollSema(xboxpad.txSema) == 0) {
            ret = (usb_tx_result == USB_RC_OK);
            usb_tx_result = 1;
            return ret;
        }
        DelayThread(5000);
    }

    return 0;
}

static void xboxusb_send_gip_ack(u8 cmd, u8 opt, u8 seq, u16 ackLen, u16 remaining)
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

    xboxusb_send_packet(ack, sizeof(ack), 1);
}

static void xboxusb_send_gip_startup(void)
{
    if ((xboxpad.status & XBOXUSB_STATE_CONFIGURED) == 0)
        return;

    if (xboxpad.proto == XBOX_PROTO_XINPUT) {
        xboxusb_send_packet(xinput_led_p1, sizeof(xinput_led_p1), 1);
        xboxpad.status |= XBOXUSB_STATE_INIT_SENT;
        return;
    }

    xboxusb_send_packet(xboxone_power_on, sizeof(xboxone_power_on), 0);
    DelayThread(10000);
    if (xboxpad.vid == XBOX_VENDOR_MICROSOFT && xboxpad.pid == 0x02EA) {
        xboxusb_send_packet(xboxone_s_init, sizeof(xboxone_s_init), 0);
        DelayThread(10000);
    }
    xboxusb_send_packet(xboxone_led_on, sizeof(xboxone_led_on), 0);
    DelayThread(10000);
    xboxusb_send_packet(xboxone_auth_done, sizeof(xboxone_auth_done), 0);
    DelayThread(10000);
    xboxusb_send_packet(xboxone_rumble_init, sizeof(xboxone_rumble_init), 0);

    xboxpad.status |= XBOXUSB_STATE_INIT_SENT;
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

static void xboxusb_handle_rx_packet(const u8 *data, int bytes, u8 *initState, int *waitTicks)
{
    int copyLen;

    if (bytes <= 0)
        return;

    copyLen = bytes > RAW_REPORT_SIZE ? RAW_REPORT_SIZE : bytes;

    if (xboxpad.proto == XBOX_PROTO_DUALSENSE) {
        struct ds2report translated;
        if (dualsense_usb_translate(data, bytes, &translated, NULL)) {
            WaitSema(xboxpad.sema);
            xboxpad.inputSeen = 1;
            xboxpad.status |= XBOXUSB_STATE_INPUT_SEEN;
            xboxpad.reportLen = (u8)copyLen;
            xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
            xboxusb_memcpy(xboxpad.report, data, copyLen);
            xboxusb_memcpy(&xboxpad.ds2, &translated, sizeof(translated));
            SignalSema(xboxpad.sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
    }

    if (xboxpad.proto == XBOX_PROTO_HID_GENERIC) {
        struct ds2report translated;
        uint8_t slot = 0;
        if (hid_gamepad_translate_ex(&xboxpad.hidLayout, data, bytes, &translated, NULL, &slot)) {
            WaitSema(xboxpad.sema);
            xboxpad.inputSeen = 1;
            xboxpad.status |= XBOXUSB_STATE_INPUT_SEEN;
            xboxpad.reportLen = (u8)copyLen;
            xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
            xboxusb_memcpy(xboxpad.report, data, copyLen);
            xboxusb_memcpy(&xboxpad.ds2, &translated, sizeof(translated));
            SignalSema(xboxpad.sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
        if (!xboxpad.inputSeen) {
            WaitSema(xboxpad.sema);
            xboxpad.reportLen = (u8)copyLen;
            xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
            xboxusb_memcpy(xboxpad.report, data, copyLen);
            SignalSema(xboxpad.sema);
        }
        return;
    }

    if (xboxpad.proto == XBOX_PROTO_XINPUT || xboxusb_is_xinput_packet(data, bytes)) {
        if (xboxusb_is_xinput_packet(data, bytes)) {
            WaitSema(xboxpad.sema);
            xboxpad.proto = XBOX_PROTO_XINPUT;
            xboxpad.inputSeen = 1;
            xboxpad.status |= XBOXUSB_STATE_INPUT_SEEN | XBOXUSB_STATE_XINPUT;
            xboxpad.reportLen = (u8)copyLen;
            xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
            xboxusb_memcpy(xboxpad.report, data, copyLen);
            xboxusb_translate_xinput(xboxpad.report, &xboxpad.ds2);
            SignalSema(xboxpad.sema);
            *initState = XBOX_INIT_SENT;
            return;
        }
    }

    if (xboxusb_is_input_packet(data) && bytes >= 18) {
        WaitSema(xboxpad.sema);
        xboxpad.inputSeen = 1;
        xboxpad.status |= XBOXUSB_STATE_INPUT_SEEN;
        xboxpad.reportLen = (u8)copyLen;
        xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
        xboxusb_memcpy(xboxpad.report, data, copyLen);
        xboxusb_translate_input(xboxpad.report, &xboxpad.ds2);
        SignalSema(xboxpad.sema);
        *initState = XBOX_INIT_SENT;
        return;
    }

    if (!xboxpad.inputSeen) {
        WaitSema(xboxpad.sema);
        xboxpad.reportLen = (u8)copyLen;
        xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
        xboxusb_memcpy(xboxpad.report, data, copyLen);
        SignalSema(xboxpad.sema);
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
            xboxpad.gipChunkLength = (u16)chunkOffset;
            chunkOffset = 0;
        }

        if (opt & GIP_OPT_ACK) {
            u16 ackLen = (u16)(chunkOffset + pktLen);
            u16 rem = 0;
            if ((opt & GIP_OPT_CHUNK) && xboxpad.gipChunkLength >= ackLen)
                rem = (u16)(xboxpad.gipChunkLength - ackLen);
            xboxusb_send_gip_ack(cmd, opt, seq, ackLen, rem);
        }

        if ((opt & GIP_OPT_INTERNAL) && (opt & 0x0F) == 0) {
            if (cmd == GIP_CMD_ANNOUNCE) {
                xboxpad.status |= XBOXUSB_STATE_ANNOUNCED;
                xboxpad.gipChunkLength = 0;
                xboxusb_send_packet(xboxone_identify_req, sizeof(xboxone_identify_req), 0);
                *initState = XBOX_INIT_IDENTIFYING;
                *waitTicks = 0;
            } else if (cmd == GIP_CMD_IDENTIFY) {
                if ((opt & GIP_OPT_CHUNK) == 0 || pktLen == 0) {
                    xboxpad.status |= XBOXUSB_STATE_IDENTIFIED;
                    xboxpad.gipChunkLength = 0;
                    if (!xboxpad.inputSeen) {
                        xboxusb_send_gip_startup();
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
    int ret;
    int rxPending = 0;
    u32 lastGen = 0;
    u8 initState = XBOX_INIT_WAIT_ANNOUNCE;
    int waitTicks = 0;
    int initRetries = 0;

    while (1) {
        if (xboxpad.interruptEndp >= 0 && (xboxpad.status & XBOXUSB_STATE_CONFIGURED)) {
            if (lastGen != xboxpad.generation) {
                lastGen = xboxpad.generation;
                rxPending = 0;
                initState = XBOX_INIT_WAIT_ANNOUNCE;
                waitTicks = 0;
                initRetries = 0;
                while (PollSema(xboxpad.transferSema) == 0)
                    ;
                if (xboxpad.proto == XBOX_PROTO_XINPUT) {
                    xboxusb_send_gip_startup();
                    initState = XBOX_INIT_SENT;
                } else if (xboxpad.proto == XBOX_PROTO_DUALSENSE) {
                    xboxpad.status |= XBOXUSB_STATE_INIT_SENT;
                    initState = XBOX_INIT_SENT;
                } else if (xboxpad.proto == XBOX_PROTO_HID_GENERIC) {
                    xboxusb_init_hid_descriptor();
                    xboxpad.status |= XBOXUSB_STATE_INIT_SENT;
                    initState = XBOX_INIT_SENT;
                }
            }

            if (xboxpad.hidRejected) {
                DelayThread(50000);
                continue;
            }

            if (!rxPending) {
                int readLen = (xboxpad.packetSize > 0 && xboxpad.packetSize <= RAW_REPORT_SIZE) ? xboxpad.packetSize : RAW_REPORT_SIZE;
                usb_result = 1;
                usb_bytes = 0;
                ret = UsbInterruptTransfer(xboxpad.interruptEndp, usb_buf, readLen, usb_data_cb, NULL);
                if (ret == USB_RC_OK) {
                    rxPending = 1;
                } else {
                    DelayThread(10000);
                    continue;
                }
            }

            if (PollSema(xboxpad.transferSema) == 0) {
                int rxRes = usb_result;
                int rxLen = usb_bytes;
                rxPending = 0;
                usb_result = 1;
                usb_bytes = 0;

                if (rxRes == USB_RC_OK && rxLen > 0)
                    xboxusb_handle_rx_packet(usb_buf, rxLen, &initState, &waitTicks);
            } else {
                DelayThread(xboxpad.inputSeen ? 4000 : 10000);
                if (!xboxpad.inputSeen && xboxpad.proto == XBOX_PROTO_GIP) {
                    waitTicks++;
                    if (initState == XBOX_INIT_WAIT_ANNOUNCE && waitTicks >= 25) {
                        xboxusb_send_gip_startup();
                        initState = XBOX_INIT_SENT;
                        waitTicks = 0;
                        initRetries++;
                    } else if (initState == XBOX_INIT_IDENTIFYING && waitTicks >= 15) {
                        xboxusb_send_gip_startup();
                        initState = XBOX_INIT_SENT;
                        waitTicks = 0;
                        initRetries++;
                    } else if (initState == XBOX_INIT_SENT && waitTicks >= 100 && initRetries < 3) {
                        xboxusb_send_gip_startup();
                        waitTicks = 0;
                        initRetries++;
                    }
                }
            }
        } else {
            rxPending = 0;
            initState = XBOX_INIT_WAIT_ANNOUNCE;
            waitTicks = 0;
            initRetries = 0;
            DelayThread(10000);
        }
    }
}

static int xboxusb_is_input_packet(const u8 *in)
{
    return in[0] == XBOXUSB_INPUT_PACKET;
}

static int xboxusb_is_xinput_packet(const u8 *in, int bytes)
{
    return bytes >= 14 && in[0] == 0x00 && in[1] == 0x14;
}

static int xboxusb_axis_to_ds2(u8 low, u8 high)
{
    int value = (short)((high << 8) | low);

    if (value > -12000 && value < 12000)
        value = 0;

    value = (value >> 8) + 128;
    if (value < 0)
        value = 0;
    if (value > 255)
        value = 255;

    return value;
}

static void xboxusb_translate_input(const u8 *in, struct ds2report *out)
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
    out->LeftStickX = xboxusb_axis_to_ds2(in[10], in[11]);
    out->LeftStickY = 255 - xboxusb_axis_to_ds2(in[12], in[13]);
    out->RightStickX = xboxusb_axis_to_ds2(in[14], in[15]);
    out->RightStickY = 255 - xboxusb_axis_to_ds2(in[16], in[17]);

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

static void xboxusb_translate_xinput(const u8 *in, struct ds2report *out)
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
    out->LeftStickX = xboxusb_axis_to_ds2(in[6], in[7]);
    out->LeftStickY = 255 - xboxusb_axis_to_ds2(in[8], in[9]);
    out->RightStickX = xboxusb_axis_to_ds2(in[10], in[11]);
    out->RightStickY = 255 - xboxusb_axis_to_ds2(in[12], in[13]);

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

static void xboxusb_get_raw(char *dst, int size)
{
    u8 *out = (u8 *)dst;
    int i;

    if (size < RPC_REPORT_SIZE)
        return;

    xboxusb_memset(dst, 0, size);

    WaitSema(xboxpad.sema);

    out[0] = xboxpad.vid & 0xFF;
    out[1] = (xboxpad.vid >> 8) & 0xFF;
    out[2] = xboxpad.pid & 0xFF;
    out[3] = (xboxpad.pid >> 8) & 0xFF;
    out[4] = xboxpad.status;
    out[5] = xboxpad.reportLen;
    out[6] = xboxpad.epIn;
    out[7] = xboxpad.packetSize;

    for (i = 0; i < RAW_REPORT_SIZE; i++)
        out[8 + i] = xboxpad.report[i];

    SignalSema(xboxpad.sema);
}

static void xboxusb_get_data(char *dst, int size)
{
    if (size < 18)
        return;

    WaitSema(xboxpad.sema);
    xboxusb_memcpy(dst, &xboxpad.ds2, 18);
    SignalSema(xboxpad.sema);
}

static void *rpc_server(int cmd, void *data, int size)
{
    switch (cmd) {
        case XBOXUSB_GET_RAW:
            xboxusb_get_raw((char *)data, RPC_REPORT_SIZE);
            break;
        case XBOXUSB_GET_DATA:
            xboxusb_get_data((char *)data, 18);
            break;
        default:
            break;
    }

    return data;
}

static void rpc_thread(void *arg)
{
    SifRpcDataQueue_t qd;
    SifRpcServerData_t sd;

    sceSifInitRpc(0);
    sceSifSetRpcQueue(&qd, GetThreadId());
    sceSifRegisterRpc(&sd, XBOXUSB_BIND_RPC_ID, rpc_server, rpc_buf, NULL, NULL, &qd);
    sceSifRpcLoop(&qd);
}

int _start(int argc, char *argv[])
{
    iop_thread_t thread;
    iop_sema_t sema;
    int tid;

    xboxusb_memset(&xboxpad, 0, sizeof(xboxpad));
    xboxpad.devId = -1;
    xboxpad.controlEndp = -1;
    xboxpad.interruptEndp = -1;
    xboxpad.interruptOutEndp = -1;
    xboxusb_reset_ds2();

    sema.attr = 1;
    sema.initial = 1;
    sema.max = 1;
    sema.option = 0;
    xboxpad.sema = CreateSema(&sema);

    sema.initial = 0;
    xboxpad.transferSema = CreateSema(&sema);
    xboxpad.txSema = CreateSema(&sema);

    UsbRegisterDriver(&usb_driver);

    thread.attr = TH_C;
    thread.thread = rpc_thread;
    thread.priority = 40;
    thread.stacksize = 0x800;
    thread.option = 0;
    tid = CreateThread(&thread);
    if (tid > 0)
        StartThread(tid, NULL);

    thread.thread = xboxusb_poll_thread;
    thread.priority = 39;
    thread.stacksize = 0x1000;
    tid = CreateThread(&thread);
    if (tid > 0)
        StartThread(tid, NULL);

    return MODULE_RESIDENT_END;
}

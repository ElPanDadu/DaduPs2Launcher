
enum eDS34BTStatus {
    DS34BT_STATE_USB_DISCONNECTED = 0x00,
    DS34BT_STATE_USB_AUTHORIZED = 0x01,
    DS34BT_STATE_USB_CONFIGURED = 0x02,
    DS34BT_STATE_CONNECTED = 0x04,
    DS34BT_STATE_RUNNING = 0x08,
};

typedef struct
{
    u8 hci_ver;     // Version of the Current HCI in the BR/EDR Controller
    u16 hci_rev;    // Revision of the Current HCI in the BR/EDR Controller
    u8 lmp_ver;     // Version of the Current LMP or PAL in the Controller
    u16 mf_name;    // Manufacturer Name of the BR/EDR Controller
    u16 lmp_subver; // Subversion of the Current LMP or PAL in the Controller
    u16 vid;
    u16 pid;
    u16 rev;
} __attribute__((packed)) hci_information_t;

#define DS34BT_MAX_SCAN_RESULTS 6

typedef struct
{
    u8 bdaddr[6];
    u8 cod[3];
    char name[23];
} __attribute__((packed)) bt_scan_entry_t;

typedef struct
{
    u8 scanning;
    u8 count;
    bt_scan_entry_t entries[DS34BT_MAX_SCAN_RESULTS];
} __attribute__((packed)) bt_scan_results_t;

int ds34bt_init();
int ds34bt_deinit();
int ds34bt_reinit_ports(u8 ports);
int ds34bt_init_charging();
int ds34bt_get_status(int port);
int ds34bt_get_bdaddr(u8 *bdaddr);
int ds34bt_set_rumble(int port, u8 lrum, u8 rrum);
int ds34bt_set_led(int port, u8 *led); // rgb for ds4
int ds34bt_get_data(int port, u8 *data);
int ds34bt_reset();
int ds34bt_get_version(hci_information_t *info);
int ds34bt_get_features(u8 *info);
int ds34bt_start_scan(void);
int ds34bt_get_scan_results(bt_scan_results_t *out);
int ds34bt_connect_addr(const u8 *bdaddr);
int ds34bt_get_paired_key(u8 *bdaddr, u8 *key);
int ds34bt_set_paired_key(int valid, const u8 *bdaddr, const u8 *key);

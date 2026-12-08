/*
 * UDPFS Files device driver for OPL cdvdman.
 * The menu opens the ISO (and optional VMC files) on udpfs_ioman and keeps them open across
 * the IOP reset; cdvdman_settings.iso_handle holds the server's persistent handle (ioctl2 0x80).
 * After IOP reset, ee_core loads udpfs_smap, udpfs_ministack, and udpfs_fhi, which reconnects
 * to the UDPFS server and reads/writes 512-byte sectors of those handles over UDPRDMA.
 */

#include <stdint.h>

#include "internal.h"
#include "device.h"
#include "ioplib_util.h"

extern struct cdvdman_settings_udpfs cdvdman_settings;

// udpfs_fhi's "udpfsfhi" library exports: [4] read, [5] connected, [6] write
static int (*fp_udpfs_fhi_read)(int handle, void *buffer, u32 sector, u32 count);
static int (*fp_udpfs_fhi_connected)(void);
static int (*fp_udpfs_fhi_write)(int handle, const void *buffer, u32 sector, u32 count);

static int udpfs_io_sema;
static int udpfs_dev_ready;

// 30 s of 100 ms polls; udpfs_fhi watchdog re-discovers every ~6 s
#define UDPFS_WAIT_POLLS 300

// Shared by unaligned disc reads (up to 4 DVD sectors = 8 KiB per RTT) and VMC pages; only used while holding udpfs_io_sema.
#define UDPFS_BOUNCE_DVD_SECTORS 4
static u8 bounce[UDPFS_BOUNCE_DVD_SECTORS * 2048] __attribute__((aligned(64)));

void DeviceInit(void)
{
    iop_sema_t sema;

    DPRINTF("%s\n", __func__);

    sema.initial = 1;
    sema.max = 1;
    sema.option = 0;
    sema.attr = SA_THPRI;
    udpfs_io_sema = CreateSema(&sema);

    // Stop any USB OHCI host controller left active by the menu before post-reset modules load.
    cdvdman_usb_host_stop();
}

void DeviceDeinit(void)
{
    DPRINTF("%s\n", __func__);
}

int DeviceReady(void)
{
    return SCECdComplete;
}

static int udpfs_wait_connected(void)
{
    int tries;

    for (tries = 0; tries < UDPFS_WAIT_POLLS; tries++) {
        if (fp_udpfs_fhi_connected())
            return 1;
        DelayThread(100 * 1000);
    }
    return 0;
}

void DeviceFSInit(void)
{
    modinfo_t info;

    DPRINTF("%s\n", __func__);

    if (!getModInfo("udpfsfhi", &info)) {
        udpfs_dev_ready = 0;
        DPRINTF("DeviceFSInit: udpfs_fhi not resident\n");
        return;
    }
    fp_udpfs_fhi_read = (void *)info.exports[4];
    fp_udpfs_fhi_connected = (void *)info.exports[5];
    fp_udpfs_fhi_write = (void *)info.exports[6];

    DPRINTF("Waiting for UDPFS server (handle %d)...\n", (int)cdvdman_settings.iso_handle);
    udpfs_dev_ready = udpfs_wait_connected();
    DPRINTF("UDPFS server %s\n", udpfs_dev_ready ? "connected" : "timed out");
}

void DeviceLock(void)
{
    DPRINTF("%s\n", __func__);
    WaitSema(udpfs_io_sema);
}

void DeviceUnmount(void)
{
    DPRINTF("%s\n", __func__);
}

void DeviceStop(void)
{
    DPRINTF("%s\n", __func__);
}

static int udpfs_read_once(u32 lsn, void *buffer, unsigned int sectors)
{
    u8 *p = (u8 *)buffer;

    if (((u32)buffer & 3) == 0)
        return fp_udpfs_fhi_read(cdvdman_settings.iso_handle, buffer, lsn * 4, sectors * 4) == (int)(sectors * 4);

    while (sectors > 0) {
        unsigned int chunk = sectors > UDPFS_BOUNCE_DVD_SECTORS ? UDPFS_BOUNCE_DVD_SECTORS : sectors;
        if (fp_udpfs_fhi_read(cdvdman_settings.iso_handle, bounce, lsn * 4, chunk * 4) != (int)(chunk * 4))
            return 0;
        memcpy(p, bounce, chunk * 2048);
        p += chunk * 2048;
        lsn += chunk;
        sectors -= chunk;
    }
    return 1;
}

int DeviceReadSectors(u64 lsn, void *buffer, unsigned int sectors)
{
    int rv = SCECdErNO;
    int attempt;

    if (fp_udpfs_fhi_read == NULL)
        return SCECdErREAD;

    WaitSema(udpfs_io_sema);
    if (!udpfs_dev_ready) {
        if (!fp_udpfs_fhi_connected()) {
            SignalSema(udpfs_io_sema);
            return SCECdErREAD;
        }
        udpfs_dev_ready = 1;
    }

    for (attempt = 0; attempt < 3; attempt++) {
        if (udpfs_read_once((u32)lsn, buffer, sectors))
            break;
        if (attempt == 2 || !udpfs_wait_connected()) {
            rv = SCECdErREAD;
            break;
        }
    }

    SignalSema(udpfs_io_sema);
    return rv;
}

static int udpfs_vmc_once(int handle, u32 sector, u32 count, u8 *buffer, int is_write)
{
    if (((u32)buffer & 3) == 0) {
        if (is_write)
            return fp_udpfs_fhi_write(handle, buffer, sector, count) == (int)count;
        return fp_udpfs_fhi_read(handle, buffer, sector, count) == (int)count;
    }

    while (count > 0) {
        if (is_write) {
            memcpy(bounce, buffer, 512);
            if (fp_udpfs_fhi_write(handle, bounce, sector, 1) != 1)
                return 0;
        } else {
            if (fp_udpfs_fhi_read(handle, bounce, sector, 1) != 1)
                return 0;
            memcpy(buffer, bounce, 512);
        }
        buffer += 512;
        sector++;
        count--;
    }
    return 1;
}

static int udpfs_vmc_io(int handle, unsigned int offset, unsigned int size, unsigned char *buffer, int is_write)
{
    int ok = 0;
    int attempt;

    if (handle < 0 || (offset & 511) != 0 || size == 0 || (size & 511) != 0)
        return 0;
    if ((is_write ? (void *)fp_udpfs_fhi_write : (void *)fp_udpfs_fhi_read) == NULL)
        return 0;

    WaitSema(udpfs_io_sema);
    if (udpfs_dev_ready || fp_udpfs_fhi_connected()) {
        udpfs_dev_ready = 1;
        for (attempt = 0; attempt < 3 && !ok; attempt++) {
            ok = udpfs_vmc_once(handle, offset / 512, size / 512, buffer, is_write);
            if (!ok && (attempt == 2 || !udpfs_wait_connected()))
                break;
        }
    }
    SignalSema(udpfs_io_sema);

    return ok;
}

int udpfs_vmc_read(int handle, unsigned int offset, unsigned int size, unsigned char *buffer)
{
    return udpfs_vmc_io(handle, offset, size, buffer, 0);
}

int udpfs_vmc_write(int handle, unsigned int offset, unsigned int size, const unsigned char *buffer)
{
    return udpfs_vmc_io(handle, offset, size, (unsigned char *)buffer, 1);
}

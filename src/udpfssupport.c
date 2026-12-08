#include "include/opl.h"
#include "include/lang.h"
#include "include/gui.h"
#include "include/supportbase.h"
#include "include/udpfssupport.h"
#include "include/udpfs_config.h"
#include "include/ethsupport.h"
#include "include/util.h"
#include "include/renderman.h"
#include "include/themes.h"
#include "include/textures.h"
#include "include/ioman.h"
#include "include/system.h"
#include "include/extern_irx.h"
#include "include/cheatman.h"
#include "include/OSDHistory.h"
#include "modules/iopcore/common/cdvd_config.h"

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>
#include <io_common.h>
#include <errno.h>

static char udpfsPrefix[64] = "udpfs:/";
static int udpfsULSizePrev = -2;
static time_t udpfsModifiedCDPrev = 0;
static time_t udpfsModifiedDVDPrev = 0;
static int udpfsGameCount = 0;
static base_game_info_t *udpfsGames = NULL;

static unsigned char udpfsModulesLoaded = 0;
static unsigned char udpfsNicClaimed = 0;
static unsigned char udpfsThemesScanned = 0;
static unsigned char udpfsLanguagesScanned = 0;
static unsigned char udpfsActivePs2Ip[4] = {0, 0, 0, 0};
static unsigned char udpfsActivePs2IpValid = 0;
static unsigned char udpfsServerIp[4] = {0, 0, 0, 0};
static unsigned char udpfsServerIpValid = 0;
static int udpfsMcemuSlotOff[2] = {-1, -1};

static item_list_t udpfsGameList;

static void udpfsRefreshPrefix(void)
{
    udpfsBuildPrefix(gUDPFSPrefix, udpfsPrefix, sizeof(udpfsPrefix));
}

static void udpfsGetConfiguredIp(unsigned char out[4])
{
    if (udpfsValidateIpOctets(ps2_ip[0], ps2_ip[1], ps2_ip[2], ps2_ip[3])) {
        out[0] = (unsigned char)ps2_ip[0];
        out[1] = (unsigned char)ps2_ip[1];
        out[2] = (unsigned char)ps2_ip[2];
        out[3] = (unsigned char)ps2_ip[3];
    } else {
        out[0] = UDPFS_DEFAULT_IP_0;
        out[1] = UDPFS_DEFAULT_IP_1;
        out[2] = UDPFS_DEFAULT_IP_2;
        out[3] = UDPFS_DEFAULT_IP_3;
    }
}

int udpfsIsNicClaimed(void)
{
    return udpfsNicClaimed ? 1 : 0;
}

int udpfsIsLoaded(void)
{
    return udpfsModulesLoaded ? 1 : 0;
}

int udpfsIsConnected(void)
{
    int ret;

    if (!udpfsModulesLoaded)
        return 0;

    ret = fileXioDevctl("udpfs0:", UDPFS_DEVCTL_GET_STATUS, NULL, 0, NULL, 0);
    return ret > 0 ? 1 : 0;
}

int udpfsCheckIpConflict(unsigned char macOut[6])
{
    unsigned char mac[6];
    int ret;

    if (!udpfsModulesLoaded)
        return 0;

    memset(mac, 0, sizeof(mac));
    ret = fileXioDevctl("udpfs0:", UDPFS_DEVCTL_IP_CONFLICT, NULL, 0, mac, sizeof(mac));
    if (ret > 0 && macOut != NULL)
        memcpy(macOut, mac, 6);
    return ret > 0 ? 1 : 0;
}

static void udpfsSyncPeerInfo(void)
{
    unsigned char info[8];
    int ret;

    if (!udpfsModulesLoaded) {
        udpfsServerIpValid = 0;
        return;
    }

    memset(info, 0, sizeof(info));
    ret = fileXioDevctl("udpfs0:", UDPFS_DEVCTL_GET_PEER_INFO, NULL, 0, info, sizeof(info));
    if (ret >= 0 && udpfsValidateIpOctets(info[0], info[1], info[2], info[3])) {
        memcpy(udpfsActivePs2Ip, info, 4);
        udpfsActivePs2IpValid = 1;
        /* Keep EE ps2_ip in sync with any auto-matched subnet so ee_core boots
         * udpfs_ministack in-game on the exact same subnet as the PC server. */
        ps2_ip[0] = info[0];
        ps2_ip[1] = info[1];
        ps2_ip[2] = info[2];
        ps2_ip[3] = info[3];
    }

    if (ret > 0 && udpfsValidateIpOctets(info[4], info[5], info[6], info[7])) {
        memcpy(udpfsServerIp, &info[4], 4);
        udpfsServerIpValid = 1;
    } else {
        udpfsServerIpValid = 0;
    }
}

int udpfsGetServerIp(unsigned char ipOut[4])
{
    if (!udpfsServerIpValid)
        return 0;
    if (ipOut != NULL)
        memcpy(ipOut, udpfsServerIp, 4);
    return 1;
}

void udpfsGetActivePs2Ip(unsigned char ipOut[4])
{
    if (ipOut == NULL)
        return;
    if (udpfsActivePs2IpValid)
        memcpy(ipOut, udpfsActivePs2Ip, 4);
    else
        udpfsGetConfiguredIp(ipOut);
}

static int udpfsLoadModules(void)
{
    unsigned char ip[4];
    char ipArg[24];
    int ipArgLen;

    if (udpfsModulesLoaded)
        return 0;

    if (udpfsNicClaimed) {
        gNetworkStartup = ERROR_ETH_MODULE_NETIF_FAILURE;
        return -1;
    }

    if (ethIsLoaded()) {
        LOG("UDPFSSUPPORT: Ethernet already claimed by HTTP stack\n");
        gNetworkStartup = ERROR_ETH_UDPFS_CONFLICT;
        return ERROR_ETH_UDPFS_CONFLICT;
    }

    udpfsGetConfiguredIp(ip);
    ipArgLen = udpfsFormatModuleArg(ip, ipArg, sizeof(ipArg));

    sysInitDev9();

    LOG("[UDPFS_SMAP]:\n");
    if (sysLoadModuleBuffer(&udpfs_smap_irx, size_udpfs_smap_irx, 0, NULL) >= 0) {
        udpfsNicClaimed = 1;
        LOG("[UDPFS_MINISTACK]: %s\n", ipArg);
        if (sysLoadModuleBuffer(&udpfs_ministack_irx, size_udpfs_ministack_irx, ipArgLen, ipArg) >= 0) {
            LOG("[UDPFS_IOMAN]:\n");
            if (sysLoadModuleBuffer(&udpfs_ioman_irx, size_udpfs_ioman_irx, 0, NULL) >= 0) {
                udpfsModulesLoaded = 1;
                LOG("UDPFSSUPPORT Modules loaded\n");
                return 0;
            }
        }
    }

    if (!udpfsNicClaimed)
        sysShutdownDev9();

    gNetworkStartup = ERROR_ETH_MODULE_NETIF_FAILURE;
    return -1;
}

int udpfsApplyIpOrLoad(void)
{
    unsigned char ip[4];
    int ret;

    udpfsRefreshPrefix();

    if (!udpfsModulesLoaded) {
        ret = udpfsLoadModules();
        if (ret != 0)
            return ret;
    } else {
        udpfsGetConfiguredIp(ip);
        fileXioDevctl("udpfs0:", UDPFS_DEVCTL_SET_IP, ip, sizeof(ip), NULL, 0);
    }

    if (udpfsIsConnected()) {
        udpfsSyncPeerInfo();
        gNetworkStartup = 0;
        return 0;
    }

    udpfsServerIpValid = 0;
    gNetworkStartup = ERROR_UDPFS_CONN;
    return ERROR_UDPFS_CONN;
}

static int udpfsUpdateGameList(item_list_t *itemList);

int udpfsProbeAndRefresh(void)
{
    unsigned char ip[4];
    int ret;

    udpfsRefreshPrefix();

    if (!udpfsModulesLoaded) {
        ret = udpfsLoadModules();
        if (ret != 0)
            return ret;
    } else {
        udpfsGetConfiguredIp(ip);
        fileXioDevctl("udpfs0:", UDPFS_DEVCTL_SET_IP, ip, sizeof(ip), NULL, 0);
    }

    if (!udpfsIsConnected())
        fileXioDevctl("udpfs0:", UDPFS_DEVCTL_PROBE, NULL, 0, NULL, 0);

    if (!udpfsIsConnected()) {
        udpfsServerIpValid = 0;
        udpfsClearGameList();
        gNetworkStartup = ERROR_UDPFS_CONN;
        return ERROR_UDPFS_CONN;
    }

    udpfsSyncPeerInfo();
    gNetworkStartup = 0;
    udpfsGameList.enabled = 1;
    udpfsModifiedCDPrev = 0;
    udpfsModifiedDVDPrev = 0;
    udpfsULSizePrev = -2;
    udpfsUpdateGameList(&udpfsGameList);
    return 0;
}

void udpfsClearGameList(void)
{
    free(udpfsGames);
    udpfsGames = NULL;
    udpfsGameCount = 0;
    udpfsULSizePrev = -2;
    udpfsModifiedCDPrev = 0;
    udpfsModifiedDVDPrev = 0;
}

static void udpfsSnapshotDirTimestamps(void)
{
    char path[256];
    struct stat st;

    snprintf(path, sizeof(path), "%sCD", udpfsPrefix);
    udpfsModifiedCDPrev = (stat(path, &st) == 0) ? st.st_mtime : 0;

    snprintf(path, sizeof(path), "%sDVD", udpfsPrefix);
    udpfsModifiedDVDPrev = (stat(path, &st) == 0) ? st.st_mtime : 0;
}

void udpfsInit(item_list_t *itemList)
{
    LOG("UDPFSSUPPORT Init\n");
    udpfsRefreshPrefix();
    udpfsModifiedCDPrev = 0;
    udpfsModifiedDVDPrev = 0;
    udpfsULSizePrev = -2;
    udpfsGameCount = 0;
    udpfsGames = NULL;
    itemList->enabled = 1;

    if (udpfsLoadModules() == 0) {
        if (udpfsIsConnected()) {
            udpfsSyncPeerInfo();
            gNetworkStartup = 0;
        } else {
            udpfsServerIpValid = 0;
            gNetworkStartup = ERROR_UDPFS_CONN;
        }
    }
}

static int udpfsNeedsUpdate(item_list_t *itemList)
{
    char path[256];
    struct stat st;
    int result = 0;

    if (gUDPFSStartMode == START_MODE_DISABLED)
        return 0;

    if (!udpfsModulesLoaded)
        return 0;

    if (!udpfsIsConnected()) {
        udpfsServerIpValid = 0;
        if (udpfsGameCount > 0) {
            udpfsClearGameList();
            return 1;
        }
        gNetworkStartup = ERROR_UDPFS_CONN;
        return 0;
    }

    if (gNetworkStartup != 0 || !udpfsServerIpValid) {
        udpfsSyncPeerInfo();
        gNetworkStartup = 0;
        result = 1;
    }

    udpfsRefreshPrefix();

    snprintf(path, sizeof(path), "%sCD", udpfsPrefix);
    if (stat(path, &st) != 0)
        st.st_mtime = 0;
    if (udpfsModifiedCDPrev != st.st_mtime) {
        udpfsModifiedCDPrev = st.st_mtime;
        result = 1;
    }

    snprintf(path, sizeof(path), "%sDVD", udpfsPrefix);
    if (stat(path, &st) != 0)
        st.st_mtime = 0;
    if (udpfsModifiedDVDPrev != st.st_mtime) {
        udpfsModifiedDVDPrev = st.st_mtime;
        result = 1;
    }

    if (!sbIsSameSize(udpfsPrefix, udpfsULSizePrev))
        result = 1;

    return result;
}

static int udpfsUpdateGameList(item_list_t *itemList)
{
    char path[256];

    if (!udpfsModulesLoaded || !udpfsIsConnected()) {
        udpfsClearGameList();
        gNetworkStartup = udpfsModulesLoaded ? ERROR_UDPFS_CONN : gNetworkStartup;
        return 0;
    }

    gNetworkStartup = 0;
    udpfsRefreshPrefix();

    if (!udpfsThemesScanned) {
        snprintf(path, sizeof(path), "%sTHM", udpfsPrefix);
        if (thmAddElements(path, "/", 1) > 0)
            udpfsThemesScanned = 1;
    }
    if (!udpfsLanguagesScanned) {
        snprintf(path, sizeof(path), "%sLNG", udpfsPrefix);
        if (lngAddLanguages(path, "/", itemList->mode) > 0)
            udpfsLanguagesScanned = 1;
    }

    sbCreateFolders(udpfsPrefix, 1);
    sbReadList(&udpfsGames, udpfsPrefix, &udpfsULSizePrev, &udpfsGameCount);
    /* Snapshot post-scan directory timestamps so creating/updating games.bin
     * inside CD/DVD never triggers a self-inflicted refresh loop. */
    udpfsSnapshotDirTimestamps();
    return udpfsGameCount;
}

static int udpfsGetGameCount(item_list_t *itemList)
{
    (void)itemList;
    return udpfsGameCount;
}

static void *udpfsGetGame(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return NULL;
    return (void *)&udpfsGames[id];
}

static char *udpfsGetGameName(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return "";
    return udpfsGames[id].name;
}

static int udpfsGetGameNameLength(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return 0;
    return ((udpfsGames[id].format != GAME_FORMAT_USBLD) ? ISO_GAME_NAME_MAX + 1 : UL_GAME_NAME_MAX + 1);
}

static char *udpfsGetGameStartup(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return "";
    return udpfsGames[id].startup;
}

static void udpfsDeleteGame(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return;
    sbDelete(&udpfsGames, udpfsPrefix, "/", udpfsGameCount, id);
    udpfsULSizePrev = -2;
}

static void udpfsRenameGame(item_list_t *itemList, int id, char *newName)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return;
    sbRename(&udpfsGames, udpfsPrefix, "/", udpfsGameCount, id, newName);
    udpfsULSizePrev = -2;
}

static void udpfsCloseHandles(int isoFile, const int *vmcFiles)
{
    int i;

    for (i = 0; i < 2; i++) {
        if (vmcFiles[i] >= 0)
            fileXioClose(vmcFiles[i]);
    }
    if (isoFile >= 0)
        fileXioClose(isoFile);
}

static void udpfsLaunchGame(item_list_t *itemList, int id, config_set_t *configSet)
{
    int i, index, compatmask, result;
    int EnablePS2Logo = 0;
    char partname[256], filename[32];
    char vmc_name[2][32];
    int vmc_id, size_mcemu_irx = 0;
    int vmc_files[2] = {-1, -1};
    udpfs_vmc_infos_t vmc_infos[2];
    vmc_superblock_t vmc_superblock;
    struct cdvdman_settings_udpfs *settings;
    u32 layer1_start = 0;
    base_game_info_t *game;

    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return;

    game = &udpfsGames[id];
    udpfsRefreshPrefix();

    if (game->format == GAME_FORMAT_USBLD) {
        guiMsgBox(_l(_STR_ERR_FILE_INVALID), 0, NULL);
        return;
    }

    // Validate VMC metadata before opening persistent handles
    memset(vmc_infos, 0, sizeof(vmc_infos));
    for (vmc_id = 0; vmc_id < 2; vmc_id++) {
        int have_error = 0;

        vmc_name[vmc_id][0] = '\0';
        vmc_infos[vmc_id].fd = -1;
        configGetVMC(configSet, vmc_name[vmc_id], sizeof(vmc_name[vmc_id]), vmc_id);
        if (vmc_name[vmc_id][0]) {
            have_error = 1;
            if (sysCheckVMC(udpfsPrefix, "/", vmc_name[vmc_id], 0, &vmc_superblock) > 0) {
                vmc_infos[vmc_id].flags = vmc_superblock.mc_flag & 0xFF;
                vmc_infos[vmc_id].flags |= 0x100;
                vmc_infos[vmc_id].specs.page_size = vmc_superblock.page_size;
                vmc_infos[vmc_id].specs.block_size = vmc_superblock.pages_per_block;
                vmc_infos[vmc_id].specs.card_size = vmc_superblock.pages_per_cluster * vmc_superblock.clusters_per_card;
                vmc_infos[vmc_id].active = 1;
                have_error = 0;
            }
        }

        if (have_error) {
            char error[256];
            snprintf(error, sizeof(error), _l(_STR_ERR_VMC_CONTINUE), vmc_name[vmc_id], (vmc_id + 1));
            if (!guiMsgBox(error, 1, NULL))
                return;
        }
    }

    index = -1;
    compatmask = sbPrepare(game, configSet, size_udpfs_cdvdman_irx, udpfs_cdvdman_irx, &index);
    if (compatmask < 0 || index < 0)
        return;

    settings = (struct cdvdman_settings_udpfs *)((u8 *)udpfs_cdvdman_irx + index);

    sbCreatePath(game, partname, udpfsPrefix, "/", 0);

    if (gPS2Logo) {
        int fd = open(partname, O_RDONLY);
        if (fd >= 0) {
            EnablePS2Logo = CheckPS2Logo(fd, 0);
            close(fd);
        }
    }

    layer1_start = sbGetISO9660MaxLBA(partname);
    if (sbProbeISO9660(partname, game, layer1_start) != 0) {
        layer1_start = 0;
        LOG("UDPFS: DVD detected.\n");
    } else {
        layer1_start -= 16;
        LOG("UDPFS: DVD-DL layer 1 @ sector 0x%lx.\n", layer1_start);
    }
    settings->common.layer1_start = layer1_start;
    settings->common.zso_cache = bdmCacheSize;

    if ((result = sbLoadCheats(udpfsPrefix, game->startup)) < 0) {
        switch (result) {
            case -ENOENT:
                guiWarning(_l(_STR_NO_CHEATS_FOUND), 10);
                break;
            default:
                guiWarning(_l(_STR_ERR_CHEATS_LOAD_FAILED), 10);
                break;
        }
    }

    if (gRememberLastPlayed) {
        configSetStr(configGetByType(CONFIG_LAST), "last_played", game->startup);
        saveConfig(CONFIG_LAST, 0);
    }

    if (configGetStrCopy(configSet, CONFIG_ITEM_ALTSTARTUP, filename, sizeof(filename)) == 0)
        strcpy(filename, game->startup);

    // Open ISO on udpfs_ioman and keep it open across IOP reset so udpfsd retains the server handle.
    // NOTE: fileXioOpen uses iomanX FIO_O_RDONLY (0x1), NOT newlib O_RDONLY (0).
    int iso_file = fileXioOpen(partname, FIO_O_RDONLY, 0666);
    int iso_handle = (iso_file >= 0) ? fileXioIoctl2(iso_file, 0x80, NULL, 0, NULL, 0) : -1;
    if (iso_handle < 0) {
        LOG("UDPFSSUPPORT: cannot open %s (fd=%d, handle=%d)\n", partname, iso_file, iso_handle);
        udpfsCloseHandles(iso_file, vmc_files);
        sbUnprepare(&settings->common);
        guiMsgBox(_l(_STR_ERR_FILE_INVALID), 0, NULL);
        return;
    }
    settings->iso_handle = iso_handle;

    // Open each active VMC read-write (FIO_O_RDWR = 0x3) and patch udpfs_mcemu_irx slots.
    for (vmc_id = 0; vmc_id < 2; vmc_id++) {
        if (vmc_infos[vmc_id].active) {
            char vmc_path[256];
            snprintf(vmc_path, sizeof(vmc_path), "%sVMC/%s.bin", udpfsPrefix, vmc_name[vmc_id]);
            vmc_files[vmc_id] = fileXioOpen(vmc_path, FIO_O_RDWR, 0666);
            vmc_infos[vmc_id].fd = (vmc_files[vmc_id] >= 0) ? fileXioIoctl2(vmc_files[vmc_id], 0x80, NULL, 0, NULL, 0) : -1;
            if (vmc_infos[vmc_id].fd < 0) {
                char error[256];
                if (vmc_files[vmc_id] >= 0)
                    fileXioClose(vmc_files[vmc_id]);
                vmc_files[vmc_id] = -1;
                memset(&vmc_infos[vmc_id], 0, sizeof(vmc_infos[vmc_id]));
                vmc_infos[vmc_id].fd = -1;
                snprintf(error, sizeof(error), _l(_STR_ERR_VMC_CONTINUE), vmc_name[vmc_id], (vmc_id + 1));
                if (!guiMsgBox(error, 1, NULL)) {
                    udpfsCloseHandles(iso_file, vmc_files);
                    sbUnprepare(&settings->common);
                    return;
                }
            }
        }

        if (udpfsMcemuSlotOff[vmc_id] < 0) {
            int maxWords = (size_udpfs_mcemu_irx - (int)sizeof(udpfs_vmc_infos_t)) / 4;
            for (i = 0; i <= maxWords; i++) {
                if (((u32 *)&udpfs_mcemu_irx)[i] == (u32)(0xC0DEFAC0 + vmc_id)) {
                    udpfsMcemuSlotOff[vmc_id] = i;
                    break;
                }
            }
        }
        if (udpfsMcemuSlotOff[vmc_id] >= 0) {
            if (vmc_infos[vmc_id].active)
                size_mcemu_irx = size_udpfs_mcemu_irx;
            memcpy(&((u32 *)&udpfs_mcemu_irx)[udpfsMcemuSlotOff[vmc_id]], &vmc_infos[vmc_id], sizeof(udpfs_vmc_infos_t));
        }
    }

#if (!defined(__DEBUG) && !defined(_DTL_T10000))
    AddHistoryRecordUsingFullPath(filename);
#endif

    // Sync any auto-matched PS2 IP right before IOP teardown so ee_core starts
    // udpfs_ministack in-game on the PC server's exact LAN subnet.
    udpfsSyncPeerInfo();

    // Fake DEV9 and SMAP so games cannot reset the NIC used by udpfs_fhi in-game.
    settings->common.fakemodule_flags |= FAKE_MODULE_FLAG_DEV9 | FAKE_MODULE_FLAG_SMAP;

    deinit(NO_EXCEPTION, itemList->mode);

    sysLaunchLoaderElf(filename, "UDPFS_MODE", size_udpfs_cdvdman_irx, udpfs_cdvdman_irx, size_mcemu_irx, udpfs_mcemu_irx, EnablePS2Logo, compatmask);
}

static config_set_t *udpfsGetConfig(item_list_t *itemList, int id)
{
    (void)itemList;
    if (udpfsGames == NULL || id < 0 || id >= udpfsGameCount)
        return NULL;
    return sbPopulateConfig(&udpfsGames[id], udpfsPrefix, "/");
}

static int udpfsGetImage(item_list_t *itemList, char *folder, int isRelative, char *value, char *suffix, GSTEXTURE *resultTex, short psm)
{
    char path[256];
    (void)itemList;
    (void)psm;

    if (!udpfsModulesLoaded || !udpfsIsConnected())
        return -1;

    if (isRelative)
        snprintf(path, sizeof(path), "%s%s/%s_%s", udpfsPrefix, folder, value, suffix);
    else
        snprintf(path, sizeof(path), "%s%s_%s", folder, value, suffix);

    return texDiscoverLoad(resultTex, path, -1);
}

static int udpfsGetTextId(item_list_t *itemList)
{
    (void)itemList;
    return _STR_NET_GAMES;
}

static int udpfsGetIconId(item_list_t *itemList)
{
    (void)itemList;
    return ETH_ICON;
}

static void udpfsCleanUp(item_list_t *itemList, int exception)
{
    (void)exception;
    if (itemList->enabled) {
        LOG("UDPFSSUPPORT CleanUp\n");
        free(udpfsGames);
        udpfsGames = NULL;
        udpfsGameCount = 0;
    }
}

static void udpfsShutdown(item_list_t *itemList)
{
    if (itemList->enabled) {
        LOG("UDPFSSUPPORT Shutdown\n");
        free(udpfsGames);
        udpfsGames = NULL;
        udpfsGameCount = 0;
    }
}

static int udpfsCheckVMC(item_list_t *itemList, char *name, int createSize)
{
    (void)itemList;
    return sysCheckVMC(udpfsPrefix, "/", name, createSize, NULL);
}

static char *udpfsGetPrefix(item_list_t *itemList)
{
    (void)itemList;
    return udpfsPrefix;
}

static item_list_t udpfsGameList = {
    UDPFS_MODE, 1, 0, 0, MENU_MIN_INACTIVE_FRAMES, UDPFS_MODE_UPDATE_DELAY, NULL, NULL,
    &udpfsGetTextId, &udpfsGetPrefix, &udpfsInit, &udpfsNeedsUpdate, &udpfsUpdateGameList,
    &udpfsGetGameCount, &udpfsGetGame, &udpfsGetGameName, &udpfsGetGameNameLength,
    &udpfsGetGameStartup, &udpfsDeleteGame, &udpfsRenameGame, &udpfsLaunchGame,
    &udpfsGetConfig, &udpfsGetImage, &udpfsCleanUp, &udpfsShutdown, &udpfsCheckVMC, &udpfsGetIconId};

item_list_t *udpfsGetObject(int initOnly)
{
    if (initOnly && !udpfsGameList.enabled)
        return NULL;
    return &udpfsGameList;
}

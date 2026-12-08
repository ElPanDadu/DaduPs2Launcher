/*
 * On-demand Ethernet + lwIP + HTTP client module loader for Game Covers download.
 * SMB support has been completely removed and replaced by UDPFS (src/udpfssupport.c).
 * Because the PS2 has a single SMAP Ethernet controller, ethLoadModules() refuses to
 * load smap.irx whenever UDPFS has already claimed the NIC.
 */

#include "include/opl.h"
#include "include/lang.h"
#include "include/gui.h"
#include "include/supportbase.h"
#include "include/ethsupport.h"
#include "include/udpfssupport.h"
#include "include/udpfs_config.h"
#include "include/util.h"
#include "include/ioman.h"
#include "include/renderman.h"
#include "include/system.h"
#include "include/extern_irx.h"
#include "httpclient.h"

static unsigned char ethModulesLoaded = 0;
static struct ip4_addr lastIP;
static struct ip4_addr lastNM;
static struct ip4_addr lastGW;
static int ethInitSemaID = -1;

static int ethWaitValidNetIFLinkState(void);
static int ethWaitValidDHCPState(void);
static int ethGetNetIFLinkStatus(void);
static int ethApplyNetIFConfig(void);
static int ethApplyIPConfig(void);
static int ethReadNetConfig(void);

static int ethInitSema(void)
{
    if (ethInitSemaID < 0) {
        if ((ethInitSemaID = sbCreateSemaphore()) < 0)
            return ethInitSemaID;
    }
    return 0;
}

static void EthStatusCheckCb(s32 alarm_id, u16 time, void *common)
{
    (void)alarm_id;
    (void)time;
    iSignalSema(*(int *)common);
}

static int WaitValidNetState(int (*checkingFunction)(void))
{
    int SemaID, retry_cycles;
    ee_sema_t SemaData;

    SemaData.option = SemaData.attr = 0;
    SemaData.init_count = 0;
    SemaData.max_count = 1;
    if ((SemaID = CreateSema(&SemaData)) < 0)
        return SemaID;

    for (retry_cycles = 0; checkingFunction() == 0; retry_cycles++) {
        SetAlarm(1000 * rmGetHsync(), &EthStatusCheckCb, &SemaID);
        WaitSema(SemaID);

        if (retry_cycles >= 30) {
            DeleteSema(SemaID);
            return -1;
        }
    }

    DeleteSema(SemaID);
    return 0;
}

static int ethWaitValidNetIFLinkState(void)
{
    return WaitValidNetState(&ethGetNetIFLinkStatus);
}

static int ethWaitValidDHCPState(void)
{
    return WaitValidNetState(&ethGetDHCPStatus);
}

static int ethInitApplyConfig(void)
{
    LOG("ETHSUPPORT ApplyConfig\n");

    do {
        if (ethWaitValidNetIFLinkState() != 0) {
            gNetworkStartup = ERROR_ETH_LINK_FAIL;
            return ERROR_ETH_LINK_FAIL;
        }
    } while (ethApplyNetIFConfig() != 0);

    if (ethWaitValidNetIFLinkState() != 0) {
        gNetworkStartup = ERROR_ETH_LINK_FAIL;
        return ERROR_ETH_LINK_FAIL;
    }

    ethApplyIPConfig();

    if (ps2_ip_use_dhcp && (ethWaitValidDHCPState() != 0)) {
        gNetworkStartup = ERROR_ETH_DHCP_FAIL;
        return ERROR_ETH_DHCP_FAIL;
    }

    return 0;
}

int ethApplyConfig(void)
{
    int ret;

    if (!ethModulesLoaded)
        return -1;

    WaitSema(ethInitSemaID);
    ret = ethInitApplyConfig();
    SignalSema(ethInitSemaID);

    return ret;
}

int ethIsLoaded(void)
{
    return ethModulesLoaded ? 1 : 0;
}

static int ethLoadModules(void)
{
    LOG("ETHSUPPORT LoadModules (HTTP on-demand)\n");

    if (udpfsIsNicClaimed()) {
        LOG("ETHSUPPORT: SMAP already claimed by UDPFS -- refusing to load HTTP stack\n");
        gNetworkStartup = ERROR_ETH_UDPFS_CONFLICT;
        return ERROR_ETH_UDPFS_CONFLICT;
    }

    if (!ethModulesLoaded) {
        ethModulesLoaded = 1;

        sysInitDev9();

        LOG("[NETMAN]:\n");
        if (sysLoadModuleBuffer(&netman_irx, size_netman_irx, 0, NULL) >= 0) {
            NetManInit();
            LOG("[SMSUTILS]:\n");
            sysLoadModuleBuffer(&smsutils_irx, size_smsutils_irx, 0, NULL);
            LOG("[SMAP]:\n");
            if (sysLoadModuleBuffer(&smap_irx, size_smap_irx, 0, NULL) >= 0) {
                ethApplyNetIFConfig();
                LOG("[PS2IP]:\n");
                if (sysLoadModuleBuffer(&ps2ip_irx, size_ps2ip_irx, 0, NULL) >= 0) {
                    LOG("[PS2IPS]:\n");
                    sysLoadModuleBuffer(&ps2ips_irx, size_ps2ips_irx, 0, NULL);
                    LOG("[HTTPCLIENT]:\n");
                    sysLoadModuleBuffer(&httpclient_irx, size_httpclient_irx, 0, NULL);
                    ps2ip_init();
                    HttpInit();

                    LOG("ETHSUPPORT HTTP Modules loaded\n");
                    return 0;
                }
            }
        }

        ethModulesLoaded = 0;
        gNetworkStartup = ERROR_ETH_MODULE_NETIF_FAILURE;
        return -1;
    }

    return 0;
}

void ethDeinitModules(void)
{
    if (ethModulesLoaded) {
        if (ethInitSemaID >= 0)
            WaitSema(ethInitSemaID);

        HttpDeinit();
        NetManDeinit();
        ethModulesLoaded = 0;
        gNetworkStartup = ERROR_ETH_NOT_STARTED;

        if (ethInitSemaID >= 0) {
            DeleteSema(ethInitSemaID);
            ethInitSemaID = -1;
        }

        ethReadNetConfig();
        ps2ip_deinit();
    }
}

int ethLoadInitModules(void)
{
    int ret;

    if (udpfsIsNicClaimed()) {
        gNetworkStartup = ERROR_ETH_UDPFS_CONFLICT;
        return ERROR_ETH_UDPFS_CONFLICT;
    }

    if ((ret = ethInitSema()) < 0)
        return ret;

    WaitSema(ethInitSemaID);

    if ((ret = ethLoadModules()) == 0) {
        ret = ethInitApplyConfig();
    }

    SignalSema(ethInitSemaID);

    return ret;
}

void ethDisplayErrorStatus(void)
{
    if (gPS5Mode) {
        LOG("ETH: Silent PS5 network error %d.\n", gNetworkStartup);
        return;
    }

    switch (gNetworkStartup) {
        case 0:
            break;
        case ERROR_ETH_MODULE_NETIF_FAILURE:
            setErrorMessageWithCode(_STR_NETWORK_STARTUP_ERROR_NETIF, gNetworkStartup);
            break;
        case ERROR_ETH_UDPFS_CONFLICT:
            LOG("ETH: Ethernet is currently used by UDPFS.\n");
            break;
        case ERROR_UDPFS_CONN:
            LOG("UDPFS: Unable to connect to UDPFS server.\n");
            break;
        case ERROR_ETH_LINK_FAIL:
            LOG("ETH: Unable to get valid link status.\n");
            break;
        case ERROR_ETH_DHCP_FAIL:
            LOG("ETH: Unable to obtain IP via DHCP.\n");
            break;
        default:
            LOG("ETH: Network error %d.\n", gNetworkStartup);
            break;
    }
}

static int ethReadNetConfig(void)
{
    t_ip_info ip_info;
    int result;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
    if ((result = ps2ip_getconfig("sm0", &ip_info)) >= 0) {
        lastIP = *(struct ip4_addr *)&ip_info.ipaddr;
        lastNM = *(struct ip4_addr *)&ip_info.netmask;
        lastGW = *(struct ip4_addr *)&ip_info.gw;
    } else {
        ip4_addr_set_zero(&lastIP);
        ip4_addr_set_zero(&lastNM);
        ip4_addr_set_zero(&lastGW);
    }
#pragma GCC diagnostic pop

    return result;
}

int ethGetNetConfig(u8 *ip_address, u8 *netmask, u8 *gateway)
{
    int result;

    if (ethModulesLoaded) {
        result = ethReadNetConfig();
        ip_address[0] = ip4_addr1(&lastIP);
        ip_address[1] = ip4_addr2(&lastIP);
        ip_address[2] = ip4_addr3(&lastIP);
        ip_address[3] = ip4_addr4(&lastIP);

        netmask[0] = ip4_addr1(&lastNM);
        netmask[1] = ip4_addr2(&lastNM);
        netmask[2] = ip4_addr3(&lastNM);
        netmask[3] = ip4_addr4(&lastNM);

        gateway[0] = ip4_addr1(&lastGW);
        gateway[1] = ip4_addr2(&lastGW);
        gateway[2] = ip4_addr3(&lastGW);
        gateway[3] = ip4_addr4(&lastGW);
        return result;
    }

    if (udpfsValidateIpOctets(ps2_ip[0], ps2_ip[1], ps2_ip[2], ps2_ip[3])) {
        ip_address[0] = (u8)ps2_ip[0];
        ip_address[1] = (u8)ps2_ip[1];
        ip_address[2] = (u8)ps2_ip[2];
        ip_address[3] = (u8)ps2_ip[3];
    } else {
        ip_address[0] = UDPFS_DEFAULT_IP_0;
        ip_address[1] = UDPFS_DEFAULT_IP_1;
        ip_address[2] = UDPFS_DEFAULT_IP_2;
        ip_address[3] = UDPFS_DEFAULT_IP_3;
    }

    netmask[0] = (u8)ps2_netmask[0];
    netmask[1] = (u8)ps2_netmask[1];
    netmask[2] = (u8)ps2_netmask[2];
    netmask[3] = (u8)ps2_netmask[3];

    gateway[0] = (u8)ps2_gateway[0];
    gateway[1] = (u8)ps2_gateway[1];
    gateway[2] = (u8)ps2_gateway[2];
    gateway[3] = (u8)ps2_gateway[3];

    return 0;
}

static int ethApplyNetIFConfig(void)
{
    int mode, result;
    static int CurrentMode = NETMAN_NETIF_ETH_LINK_MODE_AUTO;

    switch (gETHOpMode) {
        case ETH_OP_MODE_100M_FDX:
            mode = NETMAN_NETIF_ETH_LINK_MODE_100M_FDX;
            break;
        case ETH_OP_MODE_100M_HDX:
            mode = NETMAN_NETIF_ETH_LINK_MODE_100M_HDX;
            break;
        case ETH_OP_MODE_10M_FDX:
            mode = NETMAN_NETIF_ETH_LINK_MODE_10M_FDX;
            break;
        case ETH_OP_MODE_10M_HDX:
            mode = NETMAN_NETIF_ETH_LINK_MODE_10M_HDX;
            break;
        default:
            mode = NETMAN_NETIF_ETH_LINK_MODE_AUTO;
            break;
    }

    if (CurrentMode != mode) {
        if ((result = NetManSetLinkMode(mode)) == 0)
            CurrentMode = mode;
    } else {
        result = 0;
    }

    return result;
}

static int ethGetNetIFLinkStatus(void)
{
    return (NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0) == NETMAN_NETIF_ETH_LINK_STATE_UP);
}

static int ethApplyIPConfig(void)
{
    t_ip_info ip_info;
    struct ip4_addr ipaddr, netmask, gw, dns;
    const struct ip4_addr *dns_curr;
    int result;

    if ((result = ps2ip_getconfig("sm0", &ip_info)) >= 0) {
        IP4_ADDR(&ipaddr, ps2_ip[0], ps2_ip[1], ps2_ip[2], ps2_ip[3]);
        IP4_ADDR(&netmask, ps2_netmask[0], ps2_netmask[1], ps2_netmask[2], ps2_netmask[3]);
        IP4_ADDR(&gw, ps2_gateway[0], ps2_gateway[1], ps2_gateway[2], ps2_gateway[3]);
        IP4_ADDR(&dns, ps2_dns[0], ps2_dns[1], ps2_dns[2], ps2_dns[3]);
        dns_curr = dns_getserver(0);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
        if ((ps2_ip_use_dhcp != ip_info.dhcp_enabled) || (!ps2_ip_use_dhcp &&
                                                          (!ip_addr_cmp(&ipaddr, (struct ip4_addr *)&ip_info.ipaddr) ||
                                                           !ip_addr_cmp(&netmask, (struct ip4_addr *)&ip_info.netmask) ||
                                                           !ip_addr_cmp(&gw, (struct ip4_addr *)&ip_info.gw) ||
                                                           !ip_addr_cmp(&dns, dns_curr)))) {
            if (ps2_ip_use_dhcp) {
                ip4_addr_set_zero((struct ip4_addr *)&ip_info.ipaddr);
                ip4_addr_set_zero((struct ip4_addr *)&ip_info.netmask);
                ip4_addr_set_zero((struct ip4_addr *)&ip_info.gw);
                ip4_addr_set_zero(&dns);
                ip_info.dhcp_enabled = 1;
            } else {
                ip_addr_set((struct ip4_addr *)&ip_info.ipaddr, &ipaddr);
                ip_addr_set((struct ip4_addr *)&ip_info.netmask, &netmask);
                ip_addr_set((struct ip4_addr *)&ip_info.gw, &gw);
                ip_info.dhcp_enabled = 0;
            }

            result = ps2ip_setconfig(&ip_info);
            if (!ps2_ip_use_dhcp)
                dns_setserver(0, &dns);
        } else {
            result = 0;
        }
#pragma GCC diagnostic pop
    }

    return result;
}

int ethGetDHCPStatus(void)
{
    t_ip_info ip_info;
    int result;

    if ((result = ps2ip_getconfig("sm0", &ip_info)) >= 0) {
        if (ip_info.dhcp_enabled)
            result = (ip_info.dhcp_status == DHCP_STATE_BOUND || (ip_info.dhcp_status == DHCP_STATE_OFF));
        else
            result = -1;
    }

    return result;
}

int ethCheckInternet(void)
{
    int socket;

    if (ethLoadInitModules() != 0)
        return -1;

    socket = HttpEstabConnection("1.1.1.1", 80);
    if (socket < 0)
        return -1;

    HttpCloseConnection(socket);
    return 0;
}

int ethHasUsableConfig(void)
{
    t_ip_info ip_info;
    struct ip4_addr *ipaddr;

    if (!ethModulesLoaded)
        return 0;

    if (ps2ip_getconfig("sm0", &ip_info) < 0)
        return 0;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
    ipaddr = (struct ip4_addr *)&ip_info.ipaddr;
    lastIP = *(struct ip4_addr *)&ip_info.ipaddr;
    lastNM = *(struct ip4_addr *)&ip_info.netmask;
    lastGW = *(struct ip4_addr *)&ip_info.gw;
#pragma GCC diagnostic pop

    return !(ip4_addr1(ipaddr) == 0 && ip4_addr2(ipaddr) == 0 && ip4_addr3(ipaddr) == 0 && ip4_addr4(ipaddr) == 0);
}

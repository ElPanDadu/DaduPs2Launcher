#ifndef __UDPFS_SUPPORT_H
#define __UDPFS_SUPPORT_H

#include "include/iosupport.h"
#include "include/mcemu.h"

#define UDPFS_MODE_UPDATE_DELAY 120

#define UDPFS_DEVCTL_IP_CONFLICT   0x55460001
#define UDPFS_DEVCTL_SET_IP        0x55460002
#define UDPFS_DEVCTL_GET_STATUS    0x55460003
#define UDPFS_DEVCTL_PROBE         0x55460004
#define UDPFS_DEVCTL_GET_PEER_INFO 0x55460005

typedef struct
{
    int active;       /* Activation flag */
    int fd;           /* UDPFS VMC server handle */
    int flags;        /* Card flag */
    vmc_spec_t specs; /* Card specifications */
} udpfs_vmc_infos_t;

void udpfsInit(item_list_t *itemList);
int udpfsIsNicClaimed(void);
int udpfsIsLoaded(void);
int udpfsIsConnected(void);
int udpfsCheckIpConflict(unsigned char macOut[6]);
int udpfsGetServerIp(unsigned char ipOut[4]);
void udpfsGetActivePs2Ip(unsigned char ipOut[4]);
int udpfsApplyIpOrLoad(void);
int udpfsProbeAndRefresh(void);
void udpfsClearGameList(void);
item_list_t *udpfsGetObject(int initOnly);

#endif

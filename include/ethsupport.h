#ifndef __ETH_SUPPORT_H
#define __ETH_SUPPORT_H

#include "include/iosupport.h"

void ethDeinitModules(void);      // Module-only deinitialization for HTTP/PS2IP stack.
int ethLoadInitModules(void);     // Initializes on-demand Ethernet/HTTP stack (fails cleanly if UDPFS owns SMAP).
void ethDisplayErrorStatus(void); // Displays/logs current network error status.
int ethGetNetConfig(u8 *ip_address, u8 *netmask, u8 *gateway);
int ethApplyConfig(void);
int ethGetDHCPStatus(void);
int ethCheckInternet(void);
int ethHasUsableConfig(void);
int ethIsLoaded(void);

#endif

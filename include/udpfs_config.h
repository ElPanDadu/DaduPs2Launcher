#ifndef _UDPFS_CONFIG_H_
#define _UDPFS_CONFIG_H_

#ifndef _IOP
#include <stdio.h>
#endif
#include <string.h>

#define UDPFS_DEFAULT_IP_0 192
#define UDPFS_DEFAULT_IP_1 168
#define UDPFS_DEFAULT_IP_2 1
#define UDPFS_DEFAULT_IP_3 10

static inline int udpfsValidateIpOctets(int a, int b, int c, int d)
{
    if (a < 0 || a > 255 || b < 0 || b > 255 || c < 0 || c > 255 || d < 0 || d > 255)
        return 0;
    if (a == 0 && b == 0 && c == 0 && d == 0)
        return 0;
    if (a == 255 && b == 255 && c == 255 && d == 255)
        return 0;
    if (a == 127)
        return 0;
    if (a == 0)
        return 0;
    return 1;
}

/*
 * Computes a PS2 IPv4 address matching serverIp's /24 LAN subnet.
 * - Returns 0 if serverIp is invalid or currentIp already shares serverIp's /24
 *   without colliding on the host octet (outIp receives the effective currentIp).
 * - Returns 1 if outIp was updated to match serverIp's /24 (preserving currentIp[3]
 *   unless it is 0, 255, or collides with serverIp[3], in which case .210/.211 is used).
 */
static inline int udpfsComputeMatchedIp(const unsigned char currentIp[4], const unsigned char serverIp[4], unsigned char outIp[4])
{
    unsigned char cur[4];
    unsigned char host;

    if (currentIp != NULL && udpfsValidateIpOctets(currentIp[0], currentIp[1], currentIp[2], currentIp[3])) {
        cur[0] = currentIp[0];
        cur[1] = currentIp[1];
        cur[2] = currentIp[2];
        cur[3] = currentIp[3];
    } else {
        cur[0] = UDPFS_DEFAULT_IP_0;
        cur[1] = UDPFS_DEFAULT_IP_1;
        cur[2] = UDPFS_DEFAULT_IP_2;
        cur[3] = UDPFS_DEFAULT_IP_3;
    }

    if (outIp != NULL) {
        outIp[0] = cur[0];
        outIp[1] = cur[1];
        outIp[2] = cur[2];
        outIp[3] = cur[3];
    }

    if (serverIp == NULL || outIp == NULL)
        return 0;
    if (!udpfsValidateIpOctets(serverIp[0], serverIp[1], serverIp[2], serverIp[3]))
        return 0;

    if (cur[0] == serverIp[0] && cur[1] == serverIp[1] && cur[2] == serverIp[2] && cur[3] != serverIp[3])
        return 0;

    host = cur[3];
    if (host == 0 || host == 255 || host == serverIp[3])
        host = (serverIp[3] == 210) ? 211 : 210;

    outIp[0] = serverIp[0];
    outIp[1] = serverIp[1];
    outIp[2] = serverIp[2];
    outIp[3] = host;
    return 1;
}

#ifndef _IOP

static inline int udpfsParseIp(const char *str, unsigned char out[4])
{
    int parts[4] = {0, 0, 0, 0};
    int partIdx = 0;
    int digitsInPart = 0;
    const char *p;

    if (str == NULL || out == NULL)
        return 0;

    p = str;
    while (*p == ' ' || *p == '\t')
        p++;

    while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (*p == '.') {
            if (digitsInPart == 0 || partIdx >= 3)
                return 0;
            partIdx++;
            digitsInPart = 0;
        } else if (*p >= '0' && *p <= '9') {
            parts[partIdx] = parts[partIdx] * 10 + (*p - '0');
            if (parts[partIdx] > 255)
                return 0;
            digitsInPart++;
            if (digitsInPart > 3)
                return 0;
        } else {
            return 0;
        }
        p++;
    }

    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != '\0')
        return 0;

    if (partIdx != 3 || digitsInPart == 0)
        return 0;
    if (!udpfsValidateIpOctets(parts[0], parts[1], parts[2], parts[3]))
        return 0;

    out[0] = (unsigned char)parts[0];
    out[1] = (unsigned char)parts[1];
    out[2] = (unsigned char)parts[2];
    out[3] = (unsigned char)parts[3];
    return 1;
}

static inline void udpfsFormatIp(const unsigned char ip[4], char *dst, int dstSize)
{
    unsigned char a = UDPFS_DEFAULT_IP_0;
    unsigned char b = UDPFS_DEFAULT_IP_1;
    unsigned char c = UDPFS_DEFAULT_IP_2;
    unsigned char d = UDPFS_DEFAULT_IP_3;

    if (dst == NULL || dstSize <= 0)
        return;

    if (ip != NULL && udpfsValidateIpOctets(ip[0], ip[1], ip[2], ip[3])) {
        a = ip[0];
        b = ip[1];
        c = ip[2];
        d = ip[3];
    }

    snprintf(dst, (size_t)dstSize, "%u.%u.%u.%u", a, b, c, d);
}

/*
 * Builds "ip=A.B.C.D" module argument for udpfs_ministack.irx.
 * Returns total arg length INCLUDING trailing NUL byte, or 0 on error.
 */
static inline int udpfsFormatModuleArg(const unsigned char ip[4], char *dst, int dstSize)
{
    char ipStr[16];
    int n;

    if (dst == NULL || dstSize < 12)
        return 0;

    udpfsFormatIp(ip, ipStr, sizeof(ipStr));
    n = snprintf(dst, (size_t)dstSize, "ip=%s", ipStr);
    if (n <= 0 || n >= dstSize)
        return 0;

    return n + 1;
}

/*
 * Builds normalized UDPFS root/prefix path:
 *   "" or "/"           -> "udpfs:/"
 *   "PS2" or "/PS2/"    -> "udpfs:/PS2/"
 *   "\\OPL\\Games\\"    -> "udpfs:/OPL/Games/"
 */
static inline void udpfsBuildPrefix(const char *subPrefix, char *dst, int dstSize)
{
    char clean[64];
    int len = 0;
    const char *p;

    if (dst == NULL || dstSize < 8)
        return;

    if (subPrefix != NULL) {
        p = subPrefix;
        while (*p == '/' || *p == '\\' || *p == ' ' || *p == '\t')
            p++;
        while (*p != '\0' && len < (int)sizeof(clean) - 1) {
            char c = (*p == '\\') ? '/' : *p;
            if (c == '/' && len > 0 && clean[len - 1] == '/') {
                p++;
                continue;
            }
            clean[len++] = c;
            p++;
        }
        while (len > 0 && (clean[len - 1] == '/' || clean[len - 1] == ' ' || clean[len - 1] == '\t'))
            len--;
    }
    clean[len] = '\0';

    if (len > 0)
        snprintf(dst, (size_t)dstSize, "udpfs:/%s/", clean);
    else
        snprintf(dst, (size_t)dstSize, "udpfs:/");
}
#endif /* !_IOP */

#endif /* _UDPFS_CONFIG_H_ */

#ifndef _FMCB_CNF_H_
#define _FMCB_CNF_H_

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static inline int fmcbStrCaseEq(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;

    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static inline int fmcbStrCasePrefix(const char *s, const char *prefix)
{
    if (s == NULL || prefix == NULL)
        return 0;

    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
            return 0;
        s++;
        prefix++;
    }
    return 1;
}

static inline int fmcbEndsWithElf(const char *path)
{
    size_t len;

    if (path == NULL)
        return 0;

    len = strlen(path);
    if (len < 4)
        return 0;

    return fmcbStrCaseEq(path + len - 4, ".elf");
}

/*
 * Normalizes a runtime boot path (gBootPath / argv[0]) into a FreeMcBoot FREEMCB.CNF path:
 *  - mass:/..., mass0:/..., mass1:/..., mass0:... -> mass:/<rel>  (*isUsbOut = 1)
 *  - mc0:/..., mc0:..., mc1:/..., mc?:/...        -> mc<slot>:/<rel> (*isUsbOut = 0)
 * Returns 1 if valid and bootable by FMCB, 0 otherwise.
 */
static inline int fmcbNormalizeBootPath(const char *bootPath, char *dst, int dstSize, int *isUsbOut)
{
    char clean[256];
    const char *p;
    const char *rel;
    int len = 0;
    int n;

    if (isUsbOut != NULL)
        *isUsbOut = 0;
    if (dst != NULL && dstSize > 0)
        dst[0] = '\0';
    if (bootPath == NULL || dst == NULL || dstSize < 12)
        return 0;

    p = bootPath;
    while (*p == ' ' || *p == '\t')
        p++;

    while (*p != '\0' && len < (int)sizeof(clean) - 1) {
        char c = *p++;
        if (c == '\\')
            c = '/';
        clean[len++] = c;
    }
    while (len > 0 && (clean[len - 1] == ' ' || clean[len - 1] == '\t' || clean[len - 1] == '\r' || clean[len - 1] == '\n'))
        len--;
    clean[len] = '\0';

    if (len == 0 || !fmcbEndsWithElf(clean))
        return 0;

    if (fmcbStrCasePrefix(clean, "mass")) {
        const char *after = clean + 4;
        if (*after >= '0' && *after <= '9')
            after++;
        if (*after != ':')
            return 0;
        rel = after + 1;
        while (*rel == '/')
            rel++;
        if (*rel == '\0' || !fmcbEndsWithElf(rel))
            return 0;
        n = snprintf(dst, (size_t)dstSize, "mass:/%s", rel);
        if (n <= 0 || n >= dstSize)
            return 0;
        if (isUsbOut != NULL)
            *isUsbOut = 1;
        return 1;
    }

    if (fmcbStrCasePrefix(clean, "mc")) {
        char slot = clean[2];
        if ((slot == '0' || slot == '1' || slot == '?') && clean[3] == ':') {
            rel = clean + 4;
            while (*rel == '/')
                rel++;
            if (*rel == '\0' || !fmcbEndsWithElf(rel))
                return 0;
            n = snprintf(dst, (size_t)dstSize, "mc%c:/%s", slot, rel);
            if (n <= 0 || n >= dstSize)
                return 0;
            if (isUsbOut != NULL)
                *isUsbOut = 0;
            return 1;
        }
    }

    return 0;
}

static inline int fmcbMatchLineKey(const char *line, int lineLen, const char *key, const char **valStartOut, int *valLenOut)
{
    int pos = 0;
    size_t keyLen;

    while (pos < lineLen && (line[pos] == ' ' || line[pos] == '\t'))
        pos++;
    if (pos >= lineLen || line[pos] == '#' || line[pos] == ';')
        return 0;

    keyLen = strlen(key);
    if (pos + (int)keyLen >= lineLen)
        return 0;
    if (strncmp(line + pos, key, keyLen) != 0)
        return 0;

    pos += (int)keyLen;
    while (pos < lineLen && (line[pos] == ' ' || line[pos] == '\t'))
        pos++;
    if (pos >= lineLen || line[pos] != '=')
        return 0;

    pos++;
    while (pos < lineLen && (line[pos] == ' ' || line[pos] == '\t'))
        pos++;

    {
        int end = lineLen;
        while (end > pos && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r' || line[end - 1] == '\n'))
            end--;
        if (valStartOut != NULL)
            *valStartOut = line + pos;
        if (valLenOut != NULL)
            *valLenOut = end - pos;
    }
    return 1;
}

static inline int fmcbExtractKeyValue(const char *cnfText, const char *key, char *dst, int dstSize)
{
    const char *p;

    if (dst != NULL && dstSize > 0)
        dst[0] = '\0';
    if (cnfText == NULL || key == NULL || dst == NULL || dstSize <= 0)
        return 0;

    p = cnfText;
    while (*p != '\0') {
        const char *lineStart = p;
        const char *valStart = NULL;
        int valLen = 0;
        int lineLen;

        while (*p != '\0' && *p != '\n')
            p++;
        lineLen = (int)(p - lineStart);
        if (*p == '\n')
            p++;

        if (fmcbMatchLineKey(lineStart, lineLen, key, &valStart, &valLen)) {
            int copyLen = valLen < (dstSize - 1) ? valLen : (dstSize - 1);
            if (copyLen > 0)
                memcpy(dst, valStart, (size_t)copyLen);
            dst[copyLen] = '\0';
            return 1;
        }
    }

    return 0;
}

static inline int fmcbAppendRaw(char *dst, int dstSize, int *pos, const char *src, int len)
{
    if (len < 0 || *pos + len >= dstSize)
        return 0;
    if (len > 0)
        memcpy(dst + *pos, src, (size_t)len);
    *pos += len;
    dst[*pos] = '\0';
    return 1;
}

static inline int fmcbAppendKeyLine(char *dst, int dstSize, int *pos, const char *key, const char *val, const char *eol)
{
    char line[320];
    int n = snprintf(line, sizeof(line), "%s = %s%s", key, val ? val : "", eol);
    if (n <= 0 || n >= (int)sizeof(line))
        return 0;
    return fmcbAppendRaw(dst, dstSize, pos, line, n);
}

/*
 * Non-destructively updates LK_Auto_E1 / LK_Auto_E2 (and preserves a prior custom non-OSDSYS E1 in E3)
 * while preserving every other line, comment, key order, and CRLF/LF line endings byte-for-byte.
 * Returns written byte count (> 0) on success, or -1 on error / buffer overflow.
 */
static inline int fmcbBuildUpdatedCnf(
    const char *srcCnf,
    int enableAutoboot,
    const char *targetElfPath,
    char *dstBuf,
    int dstSize)
{
    const char *eol;
    char origE1[256];
    char origE2[256];
    char origE3[256];
    int hasE1, hasE2, hasE3;
    char newE1[256];
    char newE2[256];
    char newE3[256];
    int updateE2 = 0;
    int updateE3 = 0;
    int wroteE1 = 0, wroteE2 = 0, wroteE3 = 0;
    int outPos = 0;
    const char *p;

    if (srcCnf == NULL || dstBuf == NULL || dstSize < 64)
        return -1;
    if (enableAutoboot && (targetElfPath == NULL || targetElfPath[0] == '\0'))
        return -1;

    dstBuf[0] = '\0';
    eol = (strstr(srcCnf, "\r\n") != NULL) ? "\r\n" : "\n";

    hasE1 = fmcbExtractKeyValue(srcCnf, "LK_Auto_E1", origE1, sizeof(origE1));
    hasE2 = fmcbExtractKeyValue(srcCnf, "LK_Auto_E2", origE2, sizeof(origE2));
    hasE3 = fmcbExtractKeyValue(srcCnf, "LK_Auto_E3", origE3, sizeof(origE3));

    if (enableAutoboot) {
        snprintf(newE1, sizeof(newE1), "%s", targetElfPath);
        snprintf(newE2, sizeof(newE2), "OSDSYS");
        updateE2 = 1;

        /* Preserve a prior custom non-OSDSYS ELF from E1 into E3 if E3 is empty */
        if (hasE1 && origE1[0] != '\0' &&
            !fmcbStrCaseEq(origE1, "OSDSYS") &&
            !fmcbStrCaseEq(origE1, targetElfPath) &&
            origE3[0] == '\0') {
            snprintf(newE3, sizeof(newE3), "%s", origE1);
            updateE3 = 1;
        }
    } else {
        snprintf(newE1, sizeof(newE1), "OSDSYS");
        if (hasE2 && (fmcbStrCaseEq(origE2, "OSDSYS") ||
                      (targetElfPath != NULL && targetElfPath[0] != '\0' && fmcbStrCaseEq(origE2, targetElfPath)))) {
            newE2[0] = '\0';
            updateE2 = 1;
        }
    }

    p = srcCnf;
    while (*p != '\0') {
        const char *lineStart = p;
        const char *lineEnd;
        const char *nextLine;
        int contentLen;
        int rawLen;

        while (*p != '\0' && *p != '\n')
            p++;
        lineEnd = p;
        nextLine = (*p == '\n') ? (p + 1) : p;
        rawLen = (int)(nextLine - lineStart);
        contentLen = (int)(lineEnd - lineStart);
        if (contentLen > 0 && lineStart[contentLen - 1] == '\r')
            contentLen--;

        if (fmcbMatchLineKey(lineStart, contentLen, "LK_Auto_E1", NULL, NULL)) {
            if (!wroteE1) {
                if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E1", newE1, eol))
                    return -1;
                wroteE1 = 1;
                if (updateE2 && !hasE2 && !wroteE2) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E2", newE2, eol))
                        return -1;
                    wroteE2 = 1;
                }
                if (updateE3 && !hasE2 && !hasE3 && !wroteE3) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E3", newE3, eol))
                        return -1;
                    wroteE3 = 1;
                }
            }
        } else if (updateE2 && fmcbMatchLineKey(lineStart, contentLen, "LK_Auto_E2", NULL, NULL)) {
            if (!wroteE2) {
                if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E2", newE2, eol))
                    return -1;
                wroteE2 = 1;
                if (updateE3 && !hasE3 && !wroteE3) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E3", newE3, eol))
                        return -1;
                    wroteE3 = 1;
                }
            }
        } else if (updateE3 && fmcbMatchLineKey(lineStart, contentLen, "LK_Auto_E3", NULL, NULL)) {
            if (!wroteE3) {
                if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E3", newE3, eol))
                    return -1;
                wroteE3 = 1;
            }
        } else {
            if (!fmcbAppendRaw(dstBuf, dstSize, &outPos, lineStart, rawLen))
                return -1;

            /* If LK_Auto_E1 is absent from the file, insert auto-boot block right after CNF_version */
            if (!hasE1 && fmcbMatchLineKey(lineStart, contentLen, "CNF_version", NULL, NULL)) {
                if (rawLen == 0 || lineStart[rawLen - 1] != '\n') {
                    if (!fmcbAppendRaw(dstBuf, dstSize, &outPos, eol, (int)strlen(eol)))
                        return -1;
                }
                if (!wroteE1) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E1", newE1, eol))
                        return -1;
                    wroteE1 = 1;
                }
                if (updateE2 && !hasE2 && !wroteE2) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E2", newE2, eol))
                        return -1;
                    wroteE2 = 1;
                }
                if (updateE3 && !hasE3 && !wroteE3) {
                    if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E3", newE3, eol))
                        return -1;
                    wroteE3 = 1;
                }
            }
        }

        p = nextLine;
    }

    if (!wroteE1 || (updateE2 && !wroteE2) || (updateE3 && !wroteE3)) {
        if (outPos > 0 && dstBuf[outPos - 1] != '\n') {
            if (!fmcbAppendRaw(dstBuf, dstSize, &outPos, eol, (int)strlen(eol)))
                return -1;
        }
        if (!wroteE1) {
            if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E1", newE1, eol))
                return -1;
        }
        if (updateE2 && !wroteE2) {
            if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E2", newE2, eol))
                return -1;
        }
        if (updateE3 && !wroteE3) {
            if (!fmcbAppendKeyLine(dstBuf, dstSize, &outPos, "LK_Auto_E3", newE3, eol))
                return -1;
        }
    }

    return outPos;
}

#endif

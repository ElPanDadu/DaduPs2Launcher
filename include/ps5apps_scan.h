#ifndef _PS5APPS_SCAN_H_
#define _PS5APPS_SCAN_H_

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Memory Card subdirectory attribute bit (libmc MC_ATTR_SUBDIR / sceMcFileAttrSubdir) */
#define PS5_APPS_MC_ATTR_SUBDIR 0x0020U

static inline int ps5AppsNameEndsWithElf(const char *name)
{
    size_t len;

    if (name == NULL)
        return 0;

    len = strlen(name);
    if (len < 4)
        return 0;

    name += len - 4;
    return name[0] == '.' &&
           (name[1] == 'e' || name[1] == 'E') &&
           (name[2] == 'l' || name[2] == 'L') &&
           (name[3] == 'f' || name[3] == 'F');
}

static inline const char *ps5AppsBaseName(const char *path)
{
    const char *base = path;
    const char *p;

    if (path == NULL)
        return "";

    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;
    }

    return base;
}

static inline void ps5AppsFormatDisplayName(char *dst, int dstSize, const char *fullPath)
{
    const char *rel;
    const char *colon;

    if (dst == NULL || dstSize <= 0)
        return;

    dst[0] = '\0';
    if (fullPath == NULL || fullPath[0] == '\0')
        return;

    rel = fullPath;
    colon = strchr(fullPath, ':');
    if (colon != NULL) {
        rel = colon + 1;
        while (*rel == '/' || *rel == '\\')
            rel++;
    }

    if (*rel == '\0')
        rel = ps5AppsBaseName(fullPath);

    if ((int)strlen(rel) < dstSize) {
        snprintf(dst, (size_t)dstSize, "%s", rel);
    } else {
        snprintf(dst, (size_t)dstSize, "%s", ps5AppsBaseName(fullPath));
    }
}

static inline void ps5AppsJoinPath(char *dst, int dstSize, const char *dir, const char *name)
{
    size_t len;

    if (dst == NULL || dstSize <= 0 || dir == NULL || name == NULL)
        return;

    len = strlen(dir);
    if (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\' || (dir[len - 1] == ':' && strncmp(dir, "pfs", 3) == 0)))
        snprintf(dst, (size_t)dstSize, "%s%s", dir, name);
    else
        snprintf(dst, (size_t)dstSize, "%s/%s", dir, name);
}

static inline int ps5AppsMcIsSubdir(uint16_t attrFile)
{
    return (attrFile & PS5_APPS_MC_ATTR_SUBDIR) != 0;
}

static inline void ps5AppsMcCopyEntryName(char dst[33], const unsigned char entryName[32])
{
    int i;

    for (i = 0; i < 32 && entryName[i] != '\0'; i++)
        dst[i] = (char)entryName[i];
    dst[i] = '\0';
}

static inline int ps5AppsMcBuildPattern(char *dst, int dstSize, const char *relDir)
{
    int n;

    if (dst == NULL || dstSize <= 0)
        return 0;

    if (relDir == NULL || relDir[0] == '\0' || (relDir[0] == '/' && relDir[1] == '\0'))
        n = snprintf(dst, (size_t)dstSize, "/*");
    else if (relDir[0] == '/')
        n = snprintf(dst, (size_t)dstSize, "%s/*", relDir);
    else
        n = snprintf(dst, (size_t)dstSize, "/%s/*", relDir);

    return n > 0 && n < dstSize;
}

static inline int ps5AppsMcBuildChildRelPath(char *dst, int dstSize, const char *relDir, const char *entryName)
{
    int n;

    if (dst == NULL || dstSize <= 0 || entryName == NULL || entryName[0] == '\0')
        return 0;

    if (relDir == NULL || relDir[0] == '\0' || (relDir[0] == '/' && relDir[1] == '\0'))
        n = snprintf(dst, (size_t)dstSize, "/%s", entryName);
    else if (relDir[0] == '/')
        n = snprintf(dst, (size_t)dstSize, "%s/%s", relDir, entryName);
    else
        n = snprintf(dst, (size_t)dstSize, "/%s/%s", relDir, entryName);

    return n > 0 && n < dstSize;
}

static inline int ps5AppsMcBuildFullPath(char *dst, int dstSize, int port, const char *relPath)
{
    int n;

    if (dst == NULL || dstSize <= 0 || port < 0 || port > 1 || relPath == NULL || relPath[0] == '\0')
        return 0;

    if (relPath[0] == '/')
        n = snprintf(dst, (size_t)dstSize, "mc%d:%s", port, relPath);
    else
        n = snprintf(dst, (size_t)dstSize, "mc%d:/%s", port, relPath);

    return n > 0 && n < dstSize;
}

#endif

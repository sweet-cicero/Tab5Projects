#pragma once

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

namespace accessories {
inline bool copyFiles(const char *src, const char *dst, char *buffer, size_t capacity, bool top) {
    DIR *dir = opendir(src);
    if (!dir) return false;
    bool ok = true, log = false;
    while (ok) {
        errno = 0;
        auto entry = readdir(dir);
        if (!entry) { ok = !errno; break; }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char from[112], to[112];
        if (strpbrk(name, "/\\:") || snprintf(from, sizeof(from), "%s/%s", src, name) >= int(sizeof(from)) ||
            snprintf(to, sizeof(to), "%s/%s", dst, name) >= int(sizeof(to))) { ok = false; break; }
        struct stat st{};
        if (stat(from, &st)) { ok = false; break; }
        if (S_ISDIR(st.st_mode)) {
            ok = top && name[0] == 'M' && !mkdir(to, 0755) && copyFiles(from, to, buffer, capacity, false);
            continue;
        }
        if (!S_ISREG(st.st_mode)) { ok = false; break; }
        FILE *input = fopen(from, "rb");
        if (!input) { ok = false; break; }
        FILE *output = fopen(to, "wb");
        if (!output) { fclose(input); ok = false; break; }
        off_t bytes = 0;
        while (size_t n = fread(buffer, 1, capacity, input)) {
            if (fwrite(buffer, 1, n, output) != n) { ok = false; break; }
            bytes += n;
        }
        if (ferror(input) || bytes != st.st_size || ferror(output)) ok = false;
        if (fclose(input)) ok = false;
        if (fclose(output)) ok = false;
        if (!strcmp(name, "LOG.CSV")) log = true;
    }
    return !closedir(dir) && ok && (!top || log);
}

// Publish the folder only after all files close. Keep incomplete copies separate.
inline const char *exportSession(const char *src, const char *root, unsigned id, char *buffer, size_t capacity) {
    char dst[80], temp[80];
    snprintf(dst, sizeof(dst), "%s/%08u", root, id);
    snprintf(temp, sizeof(temp), "%s/%08u.TMP", root, id);
    struct stat st{};
    if (mkdir(root, 0755) && errno != EEXIST) return "Cannot create the GT folder.";
    if (!stat(dst, &st)) return "This session is already on the drive.";
    if (errno != ENOENT || mkdir(temp, 0755)) return "Check drive space and existing TMP folders.";
    if (!copyFiles(src, temp, buffer, capacity, true) || rename(temp, dst))
        return "Copy failed. Check the TMP folder.";
    return nullptr;
}
}

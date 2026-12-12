// SPDX-License-Identifier: GPL-2.0-or-later
#include "rom_loader.h"
#include "libs/miniz/miniz.h"
#include <stdlib.h>
#include <strings.h>
#include <string.h>

#define CACHE_DIR RG_BASE_PATH_CACHE "/gba"
#define ROM_LIMIT (32u * 1024 * 1024)
#define CHUNK 32768

static bool valid_gba(const char *path, size_t expected)
{
    rg_stat_t st = rg_storage_stat(path);
    if (!st.is_file || st.size < 192 || st.size > ROM_LIMIT || (expected && st.size != expected))
        return false;
    unsigned char h[192];
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    bool ok = fread(h, 1, sizeof(h), fp) == sizeof(h);
    fclose(fp);
    // Homebrew and translated games may change the logo and header checksum.
    return ok && h[0xb2] == 0x96 && memcmp(h, "PK\003\004", 4) != 0;
}

static bool extract_rom(mz_zip_archive *zip, mz_uint index, const char *path, size_t size)
{
    char tmp[RG_PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    if (!rg_storage_mkdir(CACHE_DIR)) return false;
    mz_zip_reader_extract_iter_state *it = mz_zip_reader_extract_iter_new(zip, index, 0);
    if (!it) return false;
    unsigned char *buf = malloc(CHUNK);
    FILE *out = buf ? fopen(tmp, "wb") : NULL;
    size_t total = 0;
    while (out && total < size) {
        size_t n = mz_zip_reader_extract_iter_read(it, buf, CHUNK);
        if (!n || n > size - total || fwrite(buf, 1, n, out) != n) break;
        total += n;
        if ((total % (1024 * 1024)) == 0) {
            RG_LOGI("GBA unzip %u%%", (unsigned)(total * 100u / size));
            rg_gui_draw_message("Unpacking GBA... %u%%", (unsigned)(total * 100u / size));
        }
    }
    // The iterator checks the uncompressed size and CRC when closed.
    bool ok = mz_zip_reader_extract_iter_free(it) && total == size;
    free(buf);
    if (!out) return false;
    if (fclose(out)) ok = false;
    // FAT cannot rename over an existing file. Replace only an invalid
    // generated cache entry, after the replacement passes both checks.
    if (ok && valid_gba(tmp, size)) {
        if (rg_storage_stat(path).is_file) remove(path);
        if (rename(tmp, path) == 0) return true;
    }
    remove(tmp);
    return false;
}

static const char *unpack(mz_zip_archive *zip, char *path)
{
    mz_zip_archive_file_stat entry;
    int found = -1;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(zip); ++i) {
        if (!mz_zip_reader_file_stat(zip, i, &entry)) return "Invalid ZIP directory";
        const char *base = strrchr(entry.m_filename, '/');
        base = base ? base + 1 : entry.m_filename;
        const char *ext = strrchr(base, '.');
        if (entry.m_is_directory || !ext || strcasecmp(ext, ".gba")) continue;
        RG_LOGI("ZIP entry %u size=%u %.90s", (unsigned)i, (unsigned)entry.m_uncomp_size, base);
        if (*base == '.' || !strncmp(entry.m_filename, "__MACOSX/", 9)) continue;
        if (found >= 0) return "Multiple GBA files. Extract one first.";
        found = i;
    }
    if (found < 0 || !mz_zip_reader_file_stat(zip, found, &entry)) return "No .gba file in ZIP";
    if (!entry.m_is_supported || entry.m_is_encrypted) return "Unsupported or encrypted ZIP";
    if (entry.m_uncomp_size < 192 || entry.m_uncomp_size > ROM_LIMIT) return "Invalid GBA ROM size";
    size_t size = entry.m_uncomp_size;
    // Never use archive-controlled filenames for SD writes.
    snprintf(path, RG_PATH_MAX, CACHE_DIR "/%08x-%08x.gba", (unsigned)entry.m_crc32, (unsigned)size);
    if (valid_gba(path, size)) {
        RG_LOGI("GBA cache hit: %s", path);
        return NULL;
    }
    RG_LOGI("GBA ZIP: %u bytes -> %s", (unsigned)size, path);
    rg_gui_draw_message("Unpacking GBA...");
    if (!extract_rom(zip, found, path, size)) return "Unpack failed. Check ZIP and SD space.";
    return NULL;
}

// Resolve the runtime path only. Saves and launcher history use the original name.
const char *gba_prepare_rom(const char *source, char path[RG_PATH_MAX])
{
    if (!source || !*source) return "Select a GBA game first";
    unsigned char magic[4];
    FILE *fp = fopen(source, "rb");
    if (!fp) return "Cannot open ROM";
    size_t n = fread(magic, 1, sizeof(magic), fp);
    fclose(fp);
    if (n != 4) return "Cannot read ROM";
    if (memcmp(magic, "PK\003\004", 4)) {
        if (!valid_gba(source, 0)) return "Invalid GBA header or size";
        if (strlen(source) >= RG_PATH_MAX) return "ROM path too long";
        strcpy(path, source);
        return NULL;
    }
    mz_zip_archive zip = {0};
    if (!mz_zip_reader_init_file(&zip, source, 0)) return "Invalid ZIP archive";
    const char *error = unpack(&zip, path);
    mz_zip_reader_end(&zip);
    return error;
}

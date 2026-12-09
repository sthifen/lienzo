#include "album.hpp"

#include <dirent.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

static bool g_caps = false;

static std::string fmt_date(int y, int mo, int d, int h, int mi) {
    char b[48];
    snprintf(b, sizeof(b), "%02d/%02d/%04d %02d:%02d", d, mo, y, h, mi);
    return b;
}

static void scan_sd(const std::string& dir, std::vector<AlbumShot>& out, int depth) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string p = dir + "/" + e->d_name;
        if (e->d_type == DT_DIR) {
            if (depth < 4) scan_sd(p, out, depth + 1);
            continue;
        }
        std::string n = e->d_name;
        if (n.size() < 5 || strcasecmp(n.c_str() + n.size() - 4, ".jpg") != 0) continue;
        // Nombre típico: 2024010112300000-<id>.jpg (AAAAMMDDhhmmss..)
        AlbumShot s;
        s.path = p;
        int y = 0, mo = 0, da = 0, h = 0, mi = 0;
        if (sscanf(n.c_str(), "%4d%2d%2d%2d%2d", &y, &mo, &da, &h, &mi) == 5) {
            s.label = fmt_date(y, mo, da, h, mi);
            s.sort_key = (((uint64_t)y * 100 + mo) * 100 + da) * 10000 + h * 100 + mi;
        } else {
            s.label = n;
        }
        out.push_back(std::move(s));
    }
    closedir(d);
}

std::vector<AlbumShot> album_list(std::string& note) {
    std::vector<AlbumShot> out;
#ifdef __SWITCH__
    if (!g_caps && R_SUCCEEDED(capsaInitialize())) g_caps = true;
    if (g_caps) {
        for (CapsAlbumStorage st : {CapsAlbumStorage_Nand, CapsAlbumStorage_Sd}) {
            u64 count = 0;
            if (R_FAILED(capsaGetAlbumFileCount(st, &count)) || count == 0) continue;
            std::vector<CapsAlbumEntry> ents(count);
            u64 got = 0;
            if (R_FAILED(capsaGetAlbumFileList(st, &got, ents.data(), count))) continue;
            for (u64 i = 0; i < got; i++) {
                auto& id = ents[i].file_id;
                if (id.content != CapsAlbumFileContents_ScreenShot) continue;
                AlbumShot s;
                s.caps = true;
                s.id = id;
                auto& dt = id.datetime;
                s.label = fmt_date(dt.year, dt.month, dt.day, dt.hour, dt.minute);
                s.sort_key = ((((((uint64_t)dt.year * 100 + dt.month) * 100 + dt.day) * 100 + dt.hour) * 100 +
                               dt.minute) * 100 + dt.second) * 100 + dt.id;
                out.push_back(std::move(s));
            }
        }
    }
#endif
    if (out.empty()) {
        scan_sd("sdmc:/Nintendo/Album", out, 0);
        if (!g_caps) note = "Leyendo las capturas guardadas en la tarjeta SD.";
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.sort_key > b.sort_key; });
    return out;
}

bool album_load(const AlbumShot& s, bool thumbnail, std::vector<uint8_t>& out) {
#ifdef __SWITCH__
    if (s.caps) {
        out.resize(thumbnail ? 0x10000 * 4 : 0x100000 * 2);
        u64 size = 0;
        Result rc = thumbnail ? capsaLoadAlbumFileThumbnail(&s.id, &size, out.data(), out.size())
                              : capsaLoadAlbumFile(&s.id, &size, out.data(), out.size());
        if (R_FAILED(rc) || size == 0) return false;
        out.resize(size);
        return true;
    }
#endif
    FILE* f = fopen(s.path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? n : 0);
    bool ok = n > 0 && fread(out.data(), 1, n, f) == (size_t)n;
    fclose(f);
    return ok;
}

void album_exit() {
#ifdef __SWITCH__
    if (g_caps) capsaExit();
#endif
    g_caps = false;
}

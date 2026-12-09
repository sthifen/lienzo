#include "theme.hpp"

#include <sys/stat.h>
#include <zlib.h>

#include <cctype>
#include <cstdio>
#include <ctime>

#include "json.hpp"

const ThemeTarget kTargets[] = {
    {"home", "Menú HOME", "La pantalla principal con tus programas."},
    {"lock", "Pantalla de bloqueo", "Lo que ves al encender la consola."},
    {"apps", "Todos los programas", "La lista completa de programas instalados."},
    {"set", "Configuración", "El fondo de la configuración de la consola."},
    {"user", "Página de usuario", "Tu perfil de usuario."},
    {"news", "Noticias", "El apartado de noticias."},
    {"psl", "Selección de usuario", "La ventana para elegir usuario."},
};
const int kTargetCount = sizeof(kTargets) / sizeof(kTargets[0]);

bool write_file(const std::string& path, const std::vector<uint8_t>& data) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (fclose(f) == 0) && ok;
    return ok;
}

void make_dirs(const std::string& path) {
    size_t start = path.find(":/");
    start = (start == std::string::npos) ? 1 : start + 2;
    for (size_t i = start; i < path.size(); i++)
        if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0777);
}

std::string safe_filename(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c >= 0x80 || isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')') o += (char)c;
        else o += '_';
    }
    while (!o.empty() && (o.back() == ' ' || o.back() == '.')) o.pop_back();
    if (o.empty()) o = "Mi tema";
    if (o.size() > 80) o.resize(80);
    return o;
}

// ---- ZIP mínimo (método "stored") ----
namespace {
struct ZipEntry {
    std::string name;
    uint32_t crc, size, offset;
};
void put16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); }
void put32(std::vector<uint8_t>& v, uint32_t x) { put16(v, x & 0xFFFF); put16(v, x >> 16); }

void dos_time(uint16_t& t, uint16_t& d) {
    time_t now = time(nullptr);
    struct tm* tm = localtime(&now);
    t = (tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2);
    d = ((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday;
}

std::vector<uint8_t> make_zip(const FileList& files) {
    std::vector<uint8_t> z;
    std::vector<ZipEntry> ents;
    uint16_t t, d;
    dos_time(t, d);
    for (auto& [name, data] : files) {
        ZipEntry e{name, (uint32_t)crc32(0, data.data(), data.size()), (uint32_t)data.size(), (uint32_t)z.size()};
        put32(z, 0x04034b50); put16(z, 10); put16(z, 0); put16(z, 0);
        put16(z, t); put16(z, d);
        put32(z, e.crc); put32(z, e.size); put32(z, e.size);
        put16(z, name.size()); put16(z, 0);
        z.insert(z.end(), name.begin(), name.end());
        z.insert(z.end(), data.begin(), data.end());
        ents.push_back(e);
    }
    uint32_t cd = z.size();
    for (auto& e : ents) {
        put32(z, 0x02014b50); put16(z, 20); put16(z, 10); put16(z, 0); put16(z, 0);
        put16(z, t); put16(z, d);
        put32(z, e.crc); put32(z, e.size); put32(z, e.size);
        put16(z, e.name.size()); put16(z, 0); put16(z, 0); put16(z, 0); put16(z, 0);
        put32(z, 0); put32(z, e.offset);
        z.insert(z.end(), e.name.begin(), e.name.end());
    }
    uint32_t cdsize = z.size() - cd;
    put32(z, 0x06054b50); put16(z, 0); put16(z, 0);
    put16(z, ents.size()); put16(z, ents.size());
    put32(z, cdsize); put32(z, cd); put16(z, 0);
    return z;
}
} // namespace

bool write_nxtheme(const std::string& path, const std::string& name, const std::string& author, const char* target,
                   const std::vector<uint8_t>& jpg, const FileList& extra, std::string& err) {
    nlohmann::json m;
    m["Version"] = 17;
    m["Target"] = target;
    m["ThemeName"] = name;
    m["Author"] = author;
    std::string js = m.dump();
    FileList files = {{"info.json", std::vector<uint8_t>(js.begin(), js.end())}};
    if (!jpg.empty()) files.push_back({"image.jpg", jpg}); // un tema puede ser solo un diseño
    files.insert(files.end(), extra.begin(), extra.end());
    make_dirs(path);
    if (!write_file(path, make_zip(files))) {
        err = "No se pudo escribir en la tarjeta SD.";
        return false;
    }
    return true;
}

bool save_nxtheme(const std::string& name, const std::string& author, const char* target,
                  const std::vector<uint8_t>& jpg, std::string& out_path, std::string& err) {
    nlohmann::json m;
    m["Version"] = 17; // formato zip, soportado por NXThemes Installer actual
    m["Target"] = target;
    m["ThemeName"] = name;
    m["Author"] = author;
    std::string js = m.dump();
    std::vector<uint8_t> info(js.begin(), js.end());

    auto zip = make_zip({{"info.json", info}, {"image.jpg", jpg}});

    make_dirs("sdmc:/themes/");
    std::string base = "sdmc:/themes/" + safe_filename(name);
    std::string path = base + ".nxtheme";
    struct stat st;
    for (int i = 2; stat(path.c_str(), &st) == 0 && i < 1000; i++)
        path = base + " (" + std::to_string(i) + ").nxtheme";
    if (!write_file(path, zip)) {
        err = "No se pudo escribir en la tarjeta SD.";
        return false;
    }
    out_path = path;
    return true;
}

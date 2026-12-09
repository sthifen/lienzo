#include "project.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <ctime>

#include "json.hpp"

static bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static std::string read_text(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return "";
    std::string s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}

std::string Project::source_path(int part) const { return dir() + "fondo_" + kTargets[part].id + ".jpg"; }

static std::vector<uint8_t> read_bytes(const std::string& path) {
    std::string s = read_text(path);
    return std::vector<uint8_t>(s.begin(), s.end());
}

bool Project::part_used(int i) const {
    if (parts[i].has) return true;
    if (i == 0) return !home.is_default() || icon_style != IS_ORIGINAL; // diseño o íconos sin fondo
    if (i == 1) return icon_style != IS_ORIGINAL;                         // ícono de bloqueo
    return false;
}

// CardsNX (u otro HOME alternativo) se instala como exefs de qlaunch: si está activo, el tema no se vería.
static const char* kHomeExefs = "sdmc:/atmosphere/contents/0100000000001000/exefs.nsp";
static const char* kHomeExefsOff = "sdmc:/atmosphere/contents/0100000000001000/exefs.nsp.disabled";
bool alt_home_active() { return exists(kHomeExefs); }
bool disable_alt_home() {
    if (!exists(kHomeExefs)) return true;
    remove(kHomeExefsOff);
    return rename(kHomeExefs, kHomeExefsOff) == 0;
}

int Project::configured() const {
    int n = 0;
    for (auto& p : parts) n += p.has;
    return n;
}

void Project::free_gpu() {
    for (auto& p : parts) {
        rd::destroy(p.tex);
        rd::destroy(p.blur);
    }
    for (auto& t : icon_tex) rd::destroy(t);
    built_style = built_color = -1;
}

void Project::ensure_icons() {
    if (built_style == icon_style && built_color == icon_color) return;
    for (int i = 0; i < kIconSlotCount; i++) {
        rd::destroy(icon_tex[i]);
        if (icon_style == IS_ORIGINAL) continue;
        int w = kIconSlots[i].w * 2, h = kIconSlots[i].h * 2;
        if (w > 256) { w = kIconSlots[i].w; h = kIconSlots[i].h; }
        auto px = draw_icon(i, (IconStyle)icon_style, icon_color, w, h);
        icon_tex[i] = rd::upload_rgba(w, h, px.data());
    }
    built_style = icon_style;
    built_color = icon_color;
}

void make_part_pixels(const Image& src, PartPixels& out) {
    int m = std::max(src.w, src.h);
    if (m > 1600) {
        float k = 1600.0f / m;
        out.preview = resample(src, std::max(1, (int)(src.w * k)), std::max(1, (int)(src.h * k)));
    } else out.preview = src;
    out.blur = blurred_cover(src, 320, 180);
}

void upload_part(Part& p, PartPixels& px) {
    rd::destroy(p.tex);
    rd::destroy(p.blur);
    p.tex = rd::upload_rgb(px.preview);
    p.blur = rd::upload_rgb(px.blur);
    p.version++;
    px = PartPixels();
}

static nlohmann::json to_json(const Project& p) {
    nlohmann::json j;
    j["nombre"] = p.name;
    j["autor"] = p.author;
    j["iconos"] = {{"estilo", p.icon_style}, {"color", p.icon_color}};
    const HomeLook& h = p.home;
    j["home"] = {{"tamano", h.size},       {"esquinas", h.corners}, {"fila", h.row},    {"cursor", h.cursor},
                 {"botones", h.btn_pos},   {"botones_tamano", h.btn_size},          {"botones_cuales", h.online},
                 {"al_enfocar", h.focus},  {"al_abrir", h.enter},   {"forma", h.shape},     {"distribucion", h.arrange}};
    nlohmann::json parts = nlohmann::json::object();
    for (int i = 0; i < kParts; i++) {
        const Part& pt = p.parts[i];
        if (!pt.has) continue;
        nlohmann::json o = {{"ajustar", pt.fr.fit}, {"zoom", pt.fr.zoom}, {"cx", pt.fr.cx}, {"cy", pt.fr.cy},
                            {"w", pt.iw},           {"h", pt.ih},          {"desenfoque", pt.fr.blur}};
        parts[kTargets[i].id] = o;
    }
    j["partes"] = parts;
    return j;
}

bool load_project_json(const std::string& id, Project& p) {
    p.id = id;
    auto j = nlohmann::json::parse(read_text(p.dir() + "proyecto.json"), nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    p.name = j.value("nombre", std::string("Sin nombre"));
    p.author = j.value("autor", std::string(""));
    if (j.contains("iconos") && j["iconos"].is_object()) {
        p.icon_style = std::clamp(j["iconos"].value("estilo", 0), 0, (int)IS_COUNT - 1);
        p.icon_color = std::clamp(j["iconos"].value("color", 0), 0, kIconColorCount - 1);
    }
    if (j.contains("partes") && j["partes"].is_object()) {
        for (int i = 0; i < kParts; i++) {
            if (!j["partes"].contains(kTargets[i].id)) continue;
            auto& o = j["partes"][kTargets[i].id];
            Part& pt = p.parts[i];
            pt.has = exists(p.source_path(i));
            pt.fr.fit = o.value("ajustar", false);
            pt.fr.zoom = o.value("zoom", 1.0f);
            pt.fr.cx = o.value("cx", 0.5f);
            pt.fr.cy = o.value("cy", 0.5f);
            pt.fr.blur = std::clamp(o.value("desenfoque", 0), 0, 100);
            pt.iw = o.value("w", 0);
            pt.ih = o.value("h", 0);
        }
    }
    if (j.contains("home") && j["home"].is_object()) {
        auto& o = j["home"];
        HomeLook& h = p.home;
        auto get = [&](const char* k, int n) { return std::clamp(o.value(k, 0), 0, n - 1); };
        h.size = std::clamp(o.value("tamano", 1), 0, kSizes - 1);
        h.corners = get("esquinas", kCorners);
        h.row = get("fila", kRows);
        h.cursor = get("cursor", kCursors);
        h.btn_pos = get("botones", kBtnPos);
        h.btn_size = get("botones_tamano", kBtnSizes);
        h.online = get("botones_cuales", kOnline);
        h.focus = get("al_enfocar", kFocus);
        h.enter = get("al_abrir", kEnter);
        h.shape = get("forma", kShapes);
        h.arrange = get("distribucion", kArranges);
    }
    return true;
}

std::vector<ProjectInfo> list_projects() {
    std::vector<std::pair<time_t, ProjectInfo>> v;
    DIR* d = opendir("sdmc:/lienzo/proyectos");
    if (d) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            Project p;
            if (!load_project_json(e->d_name, p)) continue;
            ProjectInfo info;
            info.id = p.id;
            info.name = p.name;
            info.parts = p.configured();
            std::string err;
            load_image_file(p.dir() + "miniatura.jpg", info.thumb, 480, err);
            struct stat st;
            stat((p.dir() + "proyecto.json").c_str(), &st);
            v.push_back({st.st_mtime, std::move(info)});
        }
        closedir(d);
    }
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::vector<ProjectInfo> out;
    for (auto& x : v) out.push_back(std::move(x.second));
    return out;
}

std::shared_ptr<Project> new_project() {
    auto p = std::make_shared<Project>();
    char id[32];
    snprintf(id, sizeof(id), "t%lld", (long long)time(nullptr));
    p->id = id;
    int n = (int)list_projects().size() + 1;
    p->name = "Mi tema " + std::to_string(n);
    return p;
}

bool save_project(Project& p) {
    make_dirs(p.dir());
    std::string s = to_json(p).dump(2);
    if (!write_file(p.dir() + "proyecto.json", std::vector<uint8_t>(s.begin(), s.end()))) return false;
    // Miniatura: la parte principal configurada (HOME primero).
    for (int i = 0; i < kParts; i++) {
        if (!p.parts[i].has) continue;
        Image src;
        std::string err;
        if (!load_image_file(p.source_path(i), src, 1280, err)) break;
        Image th = compose(src, p.parts[i].fr, 480, 270);
        write_file(p.dir() + "miniatura.jpg", encode_jpg(th, 88));
        return true;
    }
    remove((p.dir() + "miniatura.jpg").c_str());
    return true;
}

void delete_project(const std::string& id) {
    std::string dir = "sdmc:/lienzo/proyectos/" + id;
    DIR* d = opendir(dir.c_str());
    if (d) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            remove((dir + "/" + e->d_name).c_str());
        }
        closedir(d);
    }
    rmdir(dir.c_str());
}

bool store_part_image(const Project& p, int part, const Image& src, Image& stored, std::string& err) {
    int m = std::max(src.w, src.h);
    if (m > 2560) {
        float k = 2560.0f / m;
        stored = resample(src, std::max(1, (int)(src.w * k)), std::max(1, (int)(src.h * k)));
    } else stored = src;
    make_dirs(p.dir());
    if (!write_file(p.source_path(part), encode_jpg(stored, 92))) {
        err = "No se pudo guardar la imagen en la tarjeta SD.";
        return false;
    }
    return true;
}

void remove_part_image(Project& p, int part) {
    remove(p.source_path(part).c_str());
    Part& pt = p.parts[part];
    pt.has = false;
    rd::destroy(pt.tex);
    rd::destroy(pt.blur);
    pt.fr = Framing();
    pt.version++;
}

// Nombre de archivo solo ASCII (las rutas se pasan como argumentos a NXThemes Installer).
static std::string clean_name(const std::string& s) {
    static const char* from[] = {"á", "é", "í", "ó", "ú", "ñ", "Á", "É", "Í", "Ó", "Ú", "Ñ", "ü", "Ü"};
    static const char* to[] = {"a", "e", "i", "o", "u", "n", "A", "E", "I", "O", "U", "N", "u", "U"};
    std::string t = s;
    for (int i = 0; i < 14; i++)
        for (size_t pos; (pos = t.find(from[i])) != std::string::npos;) t.replace(pos, strlen(from[i]), to[i]);
    std::string o;
    for (unsigned char c : t)
        if (isalnum(c) || c == ' ' || c == '-' || c == '_') o += (char)c;
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o.empty() ? std::string("Tema") : o;
}

bool export_project(const Project& p, int fw, std::vector<std::string>& paths, std::vector<int>& parts,
                    std::string& err) {
    paths.clear();
    parts.clear();
    std::string folder = "sdmc:/themes/Lienzo/" + clean_name(p.name) + "/";
    std::string author = p.author.empty() ? std::string("Lienzo") : p.author;
    for (int i = 0; i < kParts; i++) {
        if (!p.part_used(i)) continue;
        const Part& pt = p.parts[i];
        std::vector<uint8_t> jpg;
        if (pt.has) {
            Image src;
            if (!load_image_file(p.source_path(i), src, 4096, err)) return false;
            jpg = encode_jpg(compose(src, pt.fr, 1280, 720), 95);
        }
        FileList extra;
        if (i == 0) {
            std::string lay = build_home_layout(p.home, fw);
            if (!lay.empty()) extra.push_back({"layout.json", std::vector<uint8_t>(lay.begin(), lay.end())});
        }
        if (p.icon_style != IS_ORIGINAL) {
            for (int k = 0; k < kIconSlotCount; k++) {
                bool lock_icon = std::string(kIconSlots[k].id) == "lock";
                // El ícono de bloqueo va en el tema de la pantalla de bloqueo; el resto en HOME.
                if ((i == 0 && !lock_icon) || (i == 1 && lock_icon)) {
                    auto px = draw_icon(k, (IconStyle)p.icon_style, p.icon_color, kIconSlots[k].w, kIconSlots[k].h);
                    extra.push_back({std::string(kIconSlots[k].id) + ".png", encode_png(px, kIconSlots[k].w, kIconSlots[k].h)});
                }
            }
        }
        char num[8];
        snprintf(num, sizeof(num), "%d ", i + 1);
        std::string path = folder + num + kTargets[i].id + ".nxtheme";
        std::string nm = p.name + " - " + kTargets[i].label;
        if (!write_nxtheme(path, nm, author, kTargets[i].id, jpg, extra, err)) return false;
        paths.push_back(path);
        parts.push_back(i);
    }
    if (paths.empty()) {
        err = "Este tema todavía no tiene nada que aplicar.";
        return false;
    }
    return true;
}

std::vector<uint8_t> read_file_bytes(const std::string& path) { return read_bytes(path); }

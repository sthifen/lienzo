// Pantallas de Lienzo.
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#include "album.hpp"
#include "app.hpp"
#include "icons.hpp"
#include "lienzo_install.hpp"
#include "mock.hpp"
#include "net.hpp"
#include "project.hpp"
#include "qrcodegen.h"
#include "server.hpp"

using rd::Color;
using rd::hex;
using ui::T;

static bool g_console_dark = false; // la vista previa imita el tema de la consola
static bool g_projects_dirty = false;

static bool file_exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static std::string save_download(const std::vector<uint8_t>& data, const std::string& name) {
    make_dirs("sdmc:/lienzo/descargas/");
    std::string base = "sdmc:/lienzo/descargas/" + name, p = base;
    for (int i = 2; file_exists(p) && i < 1000; i++) {
        size_t dot = base.find_last_of('.');
        p = (dot == std::string::npos ? base : base.substr(0, dot)) + " (" + std::to_string(i) + ")" +
            (dot == std::string::npos ? "" : base.substr(dot));
    }
    write_file(p, data);
    return p;
}

// Decodifica en segundo plano y entrega la imagen al selector que la pidió.
static void deliver_bytes(std::shared_ptr<std::vector<uint8_t>> bytes, const std::string& name, app::PickFn pick,
                          int pops) {
    auto img = std::make_shared<Image>();
    auto err = std::make_shared<std::string>();
    app::run_busy("Abriendo la imagen…",
        [=](const std::atomic<bool>&) {
            if (!decode_image(*bytes, *img, app::max_side(), *err)) img->w = 0;
            bytes->clear();
        },
        [=] {
            if (img->empty()) { app::dialog("No se pudo abrir", *err); return; }
            app::pop(pops);
            pick(img, name);
        });
}

static void deliver_file(const std::string& path, app::PickFn pick, int pops) {
    auto img = std::make_shared<Image>();
    auto err = std::make_shared<std::string>();
    app::run_busy("Abriendo la imagen…",
        [=](const std::atomic<bool>&) {
            if (!load_image_file(path, *img, app::max_side(), *err)) img->w = 0;
        },
        [=] {
            if (img->empty()) { app::dialog("No se pudo abrir", *err); return; }
            app::pop(pops);
            pick(img, path.substr(path.find_last_of('/') + 1));
        });
}

// ═════════════════════════ Cuadrícula de miniaturas ═════════════════════════
struct GridItem {
    std::string label;
    std::function<bool(std::vector<uint8_t>&, const std::atomic<bool>&)> thumb;
    std::function<bool(Image&, const std::atomic<bool>&)> make; // alternativa: genera la miniatura directo
    int state = 0; // 0 pendiente, 1 cargando, 2 lista, 3 error
    Image img;
    rd::Tex tex;
    float appear = 0, lift = 0;
};

struct GridModel {
    std::vector<GridItem> items;
    std::mutex m;
    std::atomic<bool> stop{false};
    std::atomic<int> want{0};
    std::thread th;
    void start() {
        th = std::thread([this] {
            while (!stop) {
                int idx = -1;
                {
                    std::lock_guard<std::mutex> lk(m);
                    int n = items.size(), w = std::clamp(want.load(), 0, std::max(0, n - 1));
                    for (int k = 0; k < n && idx < 0; k++) {
                        int i = (w + k) % n;
                        if (items[i].state == 0) idx = i;
                    }
                    if (idx >= 0) items[idx].state = 1;
                }
                if (idx < 0) { plat::sleep_ms(30); continue; }
                std::vector<uint8_t> bytes;
                Image im;
                std::string err;
                bool ok = items[idx].make ? items[idx].make(im, stop)
                                          : items[idx].thumb(bytes, stop) && decode_image(bytes, im, 420, err);
                std::lock_guard<std::mutex> lk(m);
                items[idx].img = std::move(im);
                items[idx].state = ok ? 2 : 3;
            }
        });
    }
    ~GridModel() {
        stop = true;
        if (th.joinable()) th.join();
        for (auto& it : items) rd::destroy(it.tex);
    }
};

struct GridScreen : Screen {
    std::string title, subtitle, empty_msg = "No hay imágenes.";
    std::unique_ptr<GridModel> model;
    app::PickFn pick;
    int sel = 0;
    float scroll = 0, drag_scroll = 0;
    ui::Focus focus;
    static constexpr float COLS = 4, CW = 266, CH = 150, GX = 24, ROW = 210, X0 = 72;
    virtual float top() { return 132; }

    void set_items(std::vector<GridItem> items) {
        model.reset();
        model = std::make_unique<GridModel>();
        model->items = std::move(items);
        model->start();
        sel = 0;
        scroll = 0;
    }
    int count() const { return model ? (int)model->items.size() : 0; }
    virtual void open(int i) = 0;
    virtual void extra(const Input&) {}
    virtual void draw_top(float) {}
    Hints hints() override { return {{"B", "Atrás"}, {"A", "Elegir"}}; }

    void cell(int i, float& x, float& y) {
        x = X0 + (i % (int)COLS) * (CW + GX);
        y = top() + (i / (int)COLS) * ROW - scroll;
    }

    void update(const Input& in) override {
        int n = count();
        if (n) {
            if (in.rep & B_RIGHT) sel = std::min(n - 1, sel + 1);
            if (in.rep & B_LEFT) sel = std::max(0, sel - 1);
            if (in.rep & B_DOWN) sel = std::min(n - 1, sel + (int)COLS);
            if (in.rep & B_UP) sel = std::max(0, sel - (int)COLS);
            if (in.down & B_A) { open(sel); return; }
            model->want = sel;
        }
        if (in.touch_start) drag_scroll = scroll;
        if (in.dragging) scroll = drag_scroll - (in.ty - in.sy);
        else if (in.tap && n) {
            for (int i = 0; i < n; i++) {
                float x, y;
                cell(i, x, y);
                if (ui::hit(in, x, y, CW, CH + 30) && in.ty > top() - 10) {
                    if (sel == i) { open(i); return; }
                    sel = i;
                }
            }
        }
        if (!in.touching) {
            float row = (sel / (int)COLS) * ROW, view = plat::H - 90 - top();
            float target = scroll;
            if (row < scroll) target = row;
            if (row + ROW > scroll + view) target = row + ROW - view;
            float maxs = std::max(0.f, ((n + COLS - 1) / (int)COLS) * ROW - view);
            target = std::clamp(target, 0.f, maxs);
            scroll = ui::approach(scroll, target, 14, in.dt);
        }
        if (in.down & B_B) { app::pop(); return; }
        extra(in);
    }

    void draw(float) override {
        rd::text(title, 72, 34, 36, T.text, rd::Left, 700, true);
        if (!subtitle.empty()) rd::text(subtitle, 74, 84, 19, T.sub, rd::Left, 720);
        draw_top(1);
        int n = count();
        float dt = 1 / 60.0f;
        rd::clip_push(0, top() - 16, plat::W, plat::H - (top() - 16));
        if (n) {
            std::lock_guard<std::mutex> lk(model->m);
            for (int i = 0; i < n; i++) {
                float x, y;
                cell(i, x, y);
                if (y + ROW < top() - 20 || y > plat::H) continue;
                auto& it = model->items[i];
                if (it.state == 2 && !it.tex && !it.img.empty()) {
                    it.tex = rd::upload_rgb(it.img);
                    it.img = Image();
                }
                if (it.tex) it.appear = ui::approach(it.appear, 1, 10, dt);
                bool s = i == sel;
                it.lift = ui::approach(it.lift, s ? 1 : 0, 14, dt);
                float lift = it.lift;
                rd::push(0, 0, 1 + 0.04f * lift, 1, x + CW / 2, y + CH / 2);
                ui::card_shadow(x, y, CW, CH, 14, lift);
                rd::rect(x, y, CW, CH, 14, T.field);
                rd::glass(x, y, CW, CH, 14, T.glass);
                if (it.tex) rd::image(it.tex, x, y, CW, CH, 14, it.appear);
                else if (it.state == 3) rd::text("Sin vista previa", x + CW / 2, y + CH / 2 - 12, 16, T.sub, rd::Center);
                else {
                    // Brillo animado mientras carga.
                    float sh = fmodf(ui::g_time * 0.8f + i * 0.13f, 1.6f) - 0.3f;
                    rd::rect(x, y, CW, CH, 14, rd::alpha(T.edge, 0.4f + 0.3f * sinf(sh * 3.14f)));
                }
                rd::pop();
                if (s) focus.to_scaled(x, y, CW, CH, 14, 1.04f, 0, dt);
                rd::text(it.label, x + 4, y + CH + 12, 17, s ? T.text : T.sub, rd::Left, CW - 8, s);
            }
            focus.draw();
        } else {
            rd::text_wrap(empty_msg, plat::W / 2.0f, plat::H / 2.0f - 20, 22, T.sub, 800, 0, rd::Center);
        }
        rd::clip_pop();
    }
};

// ─── Wallhaven ───
struct WallhavenScreen : GridScreen {
    std::string query;
    int page = 1, last_page = 1;
    bool only169 = true;
    std::vector<WallItem> results;
    WallhavenScreen(app::PickFn p) {
        pick = std::move(p);
        title = "Wallhaven";
        subtitle = "Los fondos más populares del mes";
        empty_msg = "Pulsa Y para buscar fondos de pantalla.";
        search();
    }
    void search() {
        auto res = std::make_shared<std::vector<WallItem>>();
        auto lp = std::make_shared<int>(1);
        auto err = std::make_shared<std::string>();
        auto ok = std::make_shared<bool>(false);
        std::string q = query;
        int pg = page;
        bool r169 = only169;
        app::run_busy(q.empty() ? "Cargando los fondos populares…" : "Buscando «" + q + "»…",
            [=](const std::atomic<bool>&) { *ok = wallhaven_search(q, pg, r169, *res, *lp, *err); },
            [this, res, lp, err, ok] {
                if (!*ok) {
                    app::dialog("No se pudo buscar", *err + "\n\nRevisa que la consola tenga internet.");
                    return;
                }
                results = *res;
                last_page = *lp;
                std::vector<GridItem> items;
                for (auto& w : results) {
                    GridItem gi;
                    gi.label = w.resolution;
                    std::string u = w.thumb_url;
                    gi.thumb = [u](std::vector<uint8_t>& out, const std::atomic<bool>& stop) {
                        HttpResult r = http_get(u, &stop, 20);
                        if (!r.ok) return false;
                        out = std::move(r.body);
                        return true;
                    };
                    items.push_back(std::move(gi));
                }
                subtitle = query.empty() ? "Los fondos más populares del mes" : "Resultados para «" + query + "»";
                subtitle += "  ·  página " + std::to_string(page) + " de " + std::to_string(last_page);
                empty_msg = "No encontré nada. Prueba con palabras en inglés.";
                set_items(std::move(items));
            });
    }
    void open(int i) override {
        WallItem w = results[i];
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto err = std::make_shared<std::string>();
        app::PickFn pk = pick;
        app::run_busy("Descargando el fondo (" + w.resolution + ")…",
            [=](const std::atomic<bool>& cancel) {
                HttpResult r = http_get(w.full_url, &cancel, 120);
                if (r.ok) *bytes = std::move(r.body);
                else *err = r.error;
            },
            [=] {
                if (bytes->empty()) { app::dialog("No se pudo descargar", *err); return; }
                std::string name = w.full_url.substr(w.full_url.find_last_of('/') + 1);
                save_download(*bytes, name);
                deliver_bytes(bytes, name, pk, 1);
            });
    }
    void extra(const Input& in) override {
        bool search_tap = in.tap && ui::hit(in, plat::W - 72 - 360, 36, 360, 48);
        if ((in.down & B_Y) || search_tap) {
            std::string q;
            if (plat::keyboard("Buscar fondos", "Ej.: paisaje, anime, espacio, minimalista", query, q, 60)) {
                query = q;
                page = 1;
                search();
            }
        }
        if (in.down & B_X) { only169 = !only169; page = 1; search(); }
        if ((in.down & B_R) && page < last_page) { page++; search(); }
        if ((in.down & B_L) && page > 1) { page--; search(); }
    }
    void draw_top(float) override {
        float x = plat::W - 72 - 360, y = 36;
        rd::glass(x, y, 360, 48, 24, T.glass_hi);
        rd::stroke(x, y, 360, 48, 24, 1, T.edge);
        ui::icon(UG_SEARCH, x + 28, y + 24, 22, T.sub);
        rd::text(query.empty() ? "Buscar fondos…" : query, x + 50, y + 11, 20, query.empty() ? T.sub : T.text, rd::Left, 250);
        ui::btn_badge(x + 360 - 40, y + 11, "Y", 26);
    }
    Hints hints() override {
        return {{"L R", "Página"}, {"X", only169 ? "Todas" : "Solo 16:9"}, {"Y", "Buscar"}, {"B", "Atrás"}, {"A", "Elegir"}};
    }
};

// ─── Álbum ───
struct AlbumScreen : GridScreen {
    std::vector<AlbumShot> shots;
    AlbumScreen(app::PickFn p) {
        pick = std::move(p);
        title = "Álbum";
        std::string note;
        shots = album_list(note);
        subtitle = note.empty() ? "Tus capturas de pantalla" : note;
        empty_msg = "No encontré capturas.\nToma una con el botón de captura y vuelve aquí.";
        std::vector<GridItem> items;
        for (auto& s : shots) {
            GridItem gi;
            gi.label = s.label;
            AlbumShot c = s;
            gi.thumb = [c](std::vector<uint8_t>& out, const std::atomic<bool>&) { return album_load(c, true, out); };
            items.push_back(std::move(gi));
        }
        set_items(std::move(items));
    }
    void open(int i) override {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        if (!album_load(shots[i], false, *bytes)) { app::dialog("No se pudo abrir", "No pude leer esa captura."); return; }
        deliver_bytes(bytes, "captura", pick, 1);
    }
};

// ─── Recibir por Wi-Fi ───
struct ReceiveScreen : GridScreen {
    std::string ip, err;
    bool ok = false;
    rd::Tex qr;
    std::vector<std::string> files;
    ReceiveScreen(app::PickFn p) {
        pick = std::move(p);
        title = "Desde el celular o la PC";
        subtitle = "Envía fotos por Wi-Fi desde cualquier navegador";
        empty_msg = "Todavía no has recibido imágenes.";
        ip = local_ip();
        if (ip.empty()) err = "La consola no está conectada a internet.";
        else if (server::start(err)) ok = true;
        if (ok) make_qr();
        reload();
    }
    ~ReceiveScreen() override {
        server::stop();
        rd::destroy(qr);
    }
    float top() override { return 330; }
    std::string url() const { return "http://" + ip + ":" + std::to_string(server::kPort); }
    void make_qr() {
        uint8_t q[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
        if (!qrcodegen_encodeText(url().c_str(), tmp, q, qrcodegen_Ecc_MEDIUM, 1, 10, qrcodegen_Mask_AUTO, true)) return;
        int n = qrcodegen_getSize(q), b = 2, s = n + b * 2, k = 8;
        std::vector<uint8_t> px((size_t)s * k * s * k * 4, 255);
        for (int y = 0; y < s * k; y++)
            for (int x = 0; x < s * k; x++) {
                int mx = x / k - b, my = y / k - b;
                if (mx >= 0 && my >= 0 && mx < n && my < n && qrcodegen_getModule(q, mx, my)) {
                    uint8_t* o = &px[((size_t)y * s * k + x) * 4];
                    o[0] = 0x11; o[1] = 0x18; o[2] = 0x27;
                }
            }
        qr = rd::upload_rgba(s * k, s * k, px.data());
    }
    void reload() {
        files.clear();
        std::vector<std::pair<time_t, std::string>> v;
        if (DIR* d = opendir("sdmc:/lienzo/recibidas")) {
            while (dirent* e = readdir(d)) {
                if (e->d_name[0] == '.') continue;
                std::string p = std::string("sdmc:/lienzo/recibidas/") + e->d_name;
                struct stat st;
                if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode)) v.push_back({st.st_mtime, p});
            }
            closedir(d);
        }
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; });
        std::vector<GridItem> items;
        for (auto& [t, p] : v) {
            files.push_back(p);
            GridItem gi;
            gi.label = p.substr(p.find_last_of('/') + 1);
            gi.thumb = [p](std::vector<uint8_t>& out, const std::atomic<bool>&) {
                FILE* f = fopen(p.c_str(), "rb");
                if (!f) return false;
                fseek(f, 0, SEEK_END);
                long n = ftell(f);
                fseek(f, 0, SEEK_SET);
                if (n <= 0 || n > 40 * 1024 * 1024) { fclose(f); return false; }
                out.resize(n);
                bool r = fread(out.data(), 1, n, f) == (size_t)n;
                fclose(f);
                return r;
            };
            items.push_back(std::move(gi));
        }
        set_items(std::move(items));
    }
    void extra(const Input& in) override {
        auto got = server::take_received();
        if (!got.empty()) {
            reload();
            app::toast(got.size() == 1 ? "Imagen recibida" : std::to_string(got.size()) + " imágenes recibidas");
        }
        if ((in.down & B_X) && !files.empty()) {
            std::string p = files[sel];
            app::dialog("Borrar imagen", "¿Borrar «" + p.substr(p.find_last_of('/') + 1) + "»?", {"Cancelar", "Borrar"},
                        [this, p](int b) {
                            if (b == 1) { remove(p.c_str()); reload(); }
                        });
        }
    }
    void open(int i) override { deliver_file(files[i], pick, 1); }
    void draw_top(float) override {
        float x = 72, y = 124, w = 1136, h = 176;
        ui::panel(x, y, w, h, 24);
        if (ok) {
            if (qr) {
                rd::rect(x + 16, y + 16, 144, 144, 14, hex(0xFFFFFF));
                rd::image(qr, x + 22, y + 22, 132, 132, 6, 1, false);
            }
            float tx = x + 190;
            rd::text("Escanea el código con el celular o abre en el navegador:", tx, y + 24, 20, T.sub);
            rd::text(url(), tx, y + 56, 40, T.accent, rd::Left, 0, true);
            rd::text("El celular o la PC deben estar en la misma red Wi-Fi que la consola.", tx, y + 120, 18, T.sub);
        } else {
            rd::text("No se pudo activar la recepción", x + 30, y + 46, 26, T.text, rd::Left, 0, true);
            rd::text(err, x + 30, y + 92, 20, T.sub);
        }
    }
    Hints hints() override { return {{"X", "Borrar"}, {"B", "Atrás"}, {"A", "Elegir"}}; }
};

// ─── Tarjeta SD ───
static bool is_image_name(const std::string& n) {
    for (const char* e : {".jpg", ".jpeg", ".png", ".webp", ".bmp", ".gif"}) {
        size_t l = strlen(e);
        if (n.size() > l && strcasecmp(n.c_str() + n.size() - l, e) == 0) return true;
    }
    return false;
}

struct BrowserScreen : Screen {
    struct Entry {
        std::string name;
        bool dir;
    };
    app::PickFn pick;
    std::string dir = "sdmc:/";
    std::vector<Entry> entries;
    int sel = 0;
    float scroll = 0;
    ui::Focus focus;
    std::thread th;
    std::mutex m;
    std::string want, ready_path, prev_path;
    Image ready;
    std::atomic<bool> stop{false};
    rd::Tex prev;
    float since = 0, prev_a = 0;
    static constexpr float RH = 54, LX = 56, LY = 120, LW = 600, LH = 520;

    BrowserScreen(app::PickFn p) : pick(std::move(p)) {
        if (file_exists("sdmc:/lienzo/recibidas")) dir = "sdmc:/";
        list();
        th = std::thread([this] {
            std::string done;
            while (!stop) {
                std::string p;
                {
                    std::lock_guard<std::mutex> lk(m);
                    p = want;
                }
                if (p.empty() || p == done) { plat::sleep_ms(30); continue; }
                Image im;
                std::string err;
                load_image_file(p, im, 900, err);
                done = p;
                std::lock_guard<std::mutex> lk(m);
                ready = std::move(im);
                ready_path = p;
            }
        });
    }
    ~BrowserScreen() override {
        stop = true;
        th.join();
        rd::destroy(prev);
    }
    void list() {
        entries.clear();
        if (DIR* d = opendir(dir.c_str())) {
            while (dirent* e = readdir(d)) {
                if (e->d_name[0] == '.') continue;
                std::string full = dir + (dir.back() == '/' ? "" : "/") + e->d_name;
                struct stat st;
                bool isdir = stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
                if (!isdir && !is_image_name(e->d_name)) continue;
                entries.push_back({e->d_name, isdir});
            }
            closedir(d);
        }
        std::sort(entries.begin(), entries.end(), [](auto& a, auto& b) {
            if (a.dir != b.dir) return a.dir;
            return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
        });
        sel = 0;
        scroll = 0;
    }
    std::string path_of(int i) const { return dir + (dir.back() == '/' ? "" : "/") + entries[i].name; }
    void up() {
        if (dir == "sdmc:/") { app::pop(); return; }
        std::string d = dir;
        if (d.back() == '/') d.pop_back();
        std::string child = d.substr(d.find_last_of('/') + 1);
        d = d.substr(0, d.find_last_of('/'));
        if (d == "sdmc:") d = "sdmc:/";
        dir = d;
        list();
        for (int i = 0; i < (int)entries.size(); i++)
            if (entries[i].name == child) sel = i;
    }
    void open(int i) {
        if (entries[i].dir) { dir = path_of(i); list(); }
        else deliver_file(path_of(i), pick, 1);
    }
    void update(const Input& in) override {
        int n = entries.size(), old = sel;
        if (n) {
            if (in.rep & B_DOWN) sel = std::min(n - 1, sel + 1);
            if (in.rep & B_UP) sel = std::max(0, sel - 1);
            if (in.rep & B_RIGHT) sel = std::min(n - 1, sel + 8);
            if (in.rep & B_LEFT) sel = std::max(0, sel - 8);
            if (in.down & B_A) { open(sel); return; }
            if (in.tap)
                for (int i = 0; i < n; i++) {
                    float y = LY + 16 + i * RH - scroll;
                    if (ui::hit(in, LX, y, LW, RH) && in.ty > LY && in.ty < LY + LH) {
                        if (sel == i) { open(i); return; }
                        sel = i;
                    }
                }
        }
        if (in.down & B_B) { up(); return; }
        if (in.down & B_Y) { make_dirs("sdmc:/lienzo/"); dir = "sdmc:/lienzo"; list(); }
        if (in.down & B_X) { dir = "sdmc:/Nintendo/Album"; list(); }
        float view = LH - 32, rowy = sel * RH;
        float target = scroll;
        if (rowy < scroll) target = rowy;
        if (rowy + RH > scroll + view) target = rowy + RH - view;
        scroll = ui::approach(scroll, target, 16, in.dt);
        if (sel != old) since = ui::g_time;
        std::lock_guard<std::mutex> lk(m);
        if (n && !entries[sel].dir && ui::g_time - since > 0.2f) want = path_of(sel);
        if (!ready_path.empty()) {
            rd::destroy(prev);
            prev = rd::upload_rgb(ready);
            prev_path = ready_path;
            prev_a = 0;
            ready = Image();
            ready_path.clear();
        }
        prev_a = ui::approach(prev_a, 1, 10, in.dt);
    }
    void draw(float) override {
        rd::text("Tarjeta SD", 72, 34, 36, T.text, rd::Left, 0, true);
        rd::text(dir.substr(5), 74, 84, 19, T.sub, rd::Left, 1100);
        ui::panel(LX, LY, LW, LH, 24);
        int n = entries.size();
        rd::clip_push(LX, LY + 8, LW, LH - 16);
        if (!n) rd::text("No hay imágenes ni carpetas aquí.", LX + 30, LY + 30, 20, T.sub);
        for (int i = 0; i < n; i++) {
            float y = LY + 16 + i * RH - scroll;
            if (y < LY - RH || y > LY + LH) continue;
            auto& e = entries[i];
            bool s = i == sel;
            if (s) focus.to(LX + 12, y, LW - 24, RH - 6, 14, 1 / 60.0f);
            ui::icon(e.dir ? UG_FOLDER : UG_PHOTO, LX + 44, y + RH / 2 - 3, 28, e.dir ? T.accent : T.sub, e.dir);
            rd::text(e.name, LX + 72, y + 12, 20, T.text, rd::Left, LW - 110, s);
        }
        focus.draw();
        rd::clip_pop();
        float px = 690, py = LY, pw = 534, ph = 300;
        ui::panel(px, py, pw, ph, 24);
        if (n && !entries[sel].dir) {
            if (prev && prev_path == path_of(sel)) {
                float k = std::min((pw - 24) / prev.w, (ph - 24) / prev.h);
                float w = prev.w * k, h = prev.h * k;
                rd::image(prev, px + (pw - w) / 2, py + (ph - h) / 2, w, h, 12, prev_a, false);
            } else ui::spinner(px + pw / 2, py + ph / 2, 16, T.accent);
            rd::text(entries[sel].name, px + 4, py + ph + 18, 20, T.text, rd::Left, pw, true);
        } else {
            ui::icon(UG_PHOTO, px + pw / 2, py + ph / 2 - 16, 56, T.faint);
            rd::text("Elige una imagen para verla aquí", px + pw / 2, py + ph / 2 + 26, 18, T.sub, rd::Center);
        }
    }
    Hints hints() override { return {{"X", "Capturas"}, {"Y", "Carpeta Lienzo"}, {"B", "Atrás"}, {"A", "Abrir"}}; }
};

// ─── Enlace (Pinterest u otra página) ───
static void pick_from_link(app::PickFn pick, int pops) {
    std::string link;
    if (!plat::keyboard("Enlace de la imagen", "Ej.: pin.it/abc123 o la dirección de una imagen", "", link, 300) ||
        link.empty())
        return;
    auto bytes = std::make_shared<std::vector<uint8_t>>();
    auto name = std::make_shared<std::string>();
    auto err = std::make_shared<std::string>();
    app::run_busy("Buscando la imagen del enlace…",
        [=](const std::atomic<bool>&) {
            if (!fetch_image_from_link(link, *bytes, *name, *err)) bytes->clear();
        },
        [=] {
            if (bytes->empty()) {
                app::dialog("No se pudo obtener la imagen",
                            *err + "\n\nEn Pinterest toca Compartir → Copiar enlace y escribe el pin.it/… que te da.");
                return;
            }
            save_download(*bytes, *name);
            deliver_bytes(bytes, *name, pick, pops);
        });
}

// ═════════════════════════ Hoja: elegir de dónde sale la imagen ═════════════════════════
struct SourceSheet : Screen {
    app::PickFn pick;
    int sel = 0;
    ui::Focus focus;
    float t = 0;
    struct Src {
        const char* title;
        const char* desc;
        int glyph;
        uint32_t c0, c1;
    };
    std::vector<Src> srcs = {
        {"Wallhaven", "Miles de fondos", UG_SEARCH, 0x5EEAD4, 0x0F766E},
        {"Pinterest", "Pega un enlace", UG_LINK, 0xFDA4AF, 0xE11D48},
        {"Celular o PC", "Envía por Wi-Fi", UG_PHONE, 0xC4B5FD, 0x7C3AED},
        {"Álbum", "Tus capturas", UG_PHOTO, 0xFDE68A, 0xD97706},
        {"Tarjeta SD", "Cualquier imagen", UG_FOLDER, 0x93C5FD, 0x2563EB},
    };
    float lift[5] = {0};
    SourceSheet(app::PickFn p) : pick(std::move(p)) {}
    bool modal() const override { return true; }
    static constexpr float SW = 1040, SH = 330, TW = 184, TH = 196;
    float sx() const { return (plat::W - SW) / 2; }
    float sy(float a) const { return plat::H - (SH + 30) * a; }
    void choose(int i) {
        switch (i) {
            case 0: app::push(new WallhavenScreen(pick)); break;
            case 1: pick_from_link(pick, 0); break;
            case 2: app::push(new ReceiveScreen(pick)); break;
            case 3: app::push(new AlbumScreen(pick)); break;
            case 4: app::push(new BrowserScreen(pick)); break;
        }
    }
    void update(const Input& in) override {
        int n = srcs.size();
        if (in.rep & B_RIGHT) sel = std::min(n - 1, sel + 1);
        if (in.rep & B_LEFT) sel = std::max(0, sel - 1);
        if (in.down & B_A) choose(sel);
        if (in.down & B_B) app::pop();
        if (in.tap) {
            if (in.ty < sy(1)) { app::pop(); return; }
            for (int i = 0; i < n; i++)
                if (ui::hit(in, sx() + 28 + i * (TW + 12), sy(1) + 100, TW, TH)) { sel = i; choose(i); }
        }
    }
    void draw(float a) override {
        rd::rect(0, 0, plat::W, plat::H, 0, hex(0x000000, 0.30f * a));
        float x = sx(), y = sy(a);
        ui::panel(x, y, SW, SH + 60, 32, 1, true);
        rd::rect(x + SW / 2 - 28, y + 12, 56, 5, 3, T.faint);
        rd::text("Elegir imagen", x + 32, y + 32, 30, T.text, rd::Left, 0, true);
        rd::text("¿De dónde quieres sacar el fondo?", x + 34, y + 72, 18, T.sub);
        for (int i = 0; i < (int)srcs.size(); i++) {
            float tx = x + 28 + i * (TW + 12), ty = y + 112;
            bool s = i == sel;
            lift[i] = ui::approach(lift[i], s ? 1 : 0, 14, 1 / 60.0f);
            rd::push(0, 0, 1 + 0.04f * lift[i], 1, tx + TW / 2, ty + TH / 2);
            rd::rect(tx, ty, TW, TH, 22, T.field);
            rd::stroke(tx, ty, TW, TH, 22, 1, T.line);
            rd::shadow(tx + TW / 2 - 34, ty + 26, 68, 68, 34, 12, rd::alpha(hex(srcs[i].c1), 0.35f), 6);
            rd::rect_grad(tx + TW / 2 - 34, ty + 26, 68, 68, 34, hex(srcs[i].c0), hex(srcs[i].c1));
            ui::icon(srcs[i].glyph, tx + TW / 2, ty + 60, 34, hex(0xFFFFFF), srcs[i].glyph == UG_FOLDER);
            rd::text(srcs[i].title, tx + TW / 2, ty + 112, 21, T.text, rd::Center, TW - 16, true);
            rd::text(srcs[i].desc, tx + TW / 2, ty + 144, 16, T.sub, rd::Center, TW - 16);
            rd::pop();
            if (s) focus.to_scaled(tx, ty, TW, TH, 22, 1.04f, 0, 1 / 60.0f);
        }
        focus.draw(a);
    }
    Hints hints() override { return {{"B", "Cerrar"}, {"A", "Elegir"}}; }
};

// ═════════════════════════ Encuadre ═════════════════════════
struct FramingScreen : Screen {
    std::shared_ptr<Project> proj;
    int part;
    Framing orig;
    bool mock = true;
    bool dragging = false;
    float dsx = 0, dsy = 0, dcx = 0, dcy = 0;
    static constexpr float CX = 80, CY = 40, CW = 1120, CH = 630;
    FramingScreen(std::shared_ptr<Project> p, int pt) : proj(std::move(p)), part(pt) { orig = proj->parts[part].fr; }
    bool draw_backdrop() override {
        draw_wallpaper(proj->parts[part], 0, 0, plat::W, plat::H, 0, g_console_dark);
        rd::rect(0, 0, plat::W, plat::H, 0, T.dark ? hex(0x000000, 0.4f) : hex(0xFFFFFF, 0.3f));
        return true;
    }
    void clamp() {
        Part& pt = proj->parts[part];
        Image dummy;
        dummy.w = pt.iw; dummy.h = pt.ih;
        clamp_framing(dummy, pt.fr);
    }
    void update(const Input& in) override {
        Part& pt = proj->parts[part];
        Framing& fr = pt.fr;
        float base = fr.fit ? std::min(1280.f / pt.iw, 720.f / pt.ih) : std::max(1280.f / pt.iw, 720.f / pt.ih);
        float sc = base * fr.zoom;
        float dx = in.lx * 14 * 60 * in.dt, dy = -in.ly * 14 * 60 * in.dt;
        if (in.held & B_LEFT) dx -= 10 * 60 * in.dt;
        if (in.held & B_RIGHT) dx += 10 * 60 * in.dt;
        if (in.held & B_UP) dy -= 10 * 60 * in.dt;
        if (in.held & B_DOWN) dy += 10 * 60 * in.dt;
        fr.cx += dx / (sc * pt.iw);
        fr.cy += dy / (sc * pt.ih);
        float zf = 1;
        if (in.held & (B_R | B_ZR)) zf *= 1 + 1.2f * in.dt;
        if (in.held & (B_L | B_ZL)) zf /= 1 + 1.2f * in.dt;
        zf *= 1 + in.ry * 1.5f * in.dt;
        fr.zoom *= zf;
        if (in.down & B_Y) { fr.fit = !fr.fit; fr.zoom = 1; fr.cx = fr.cy = 0.5f; }
        if (in.down & B_X) mock = !mock;
        if (in.down & B_MINUS) { fr.zoom = 1; fr.cx = fr.cy = 0.5f; }
        if (in.touch_start && ui::hit(in, CX, CY, CW, CH)) {
            dragging = true;
            dsx = in.tx; dsy = in.ty; dcx = fr.cx; dcy = fr.cy;
        }
        if (dragging && in.touching) {
            float k = 1280.0f / CW;
            fr.cx = dcx - (in.tx - dsx) * k / (sc * pt.iw);
            fr.cy = dcy - (in.ty - dsy) * k / (sc * pt.ih);
        }
        if (!in.touching) dragging = false;
        clamp();
        if (in.down & B_A) {
            save_project(*proj);
            app::toast("Encuadre guardado");
            app::pop();
        }
        if (in.down & B_B) {
            fr = orig;
            app::pop();
        }
    }
    void draw(float) override {
        ui::card_shadow(CX, CY, CW, CH, 22, 1);
        if (mock) draw_part_preview(part, *proj, CX, CY, CW, CH, 22, g_console_dark);
        else draw_wallpaper(proj->parts[part], CX, CY, CW, CH, 22, g_console_dark);
        rd::stroke(CX, CY, CW, CH, 22, 1, T.edge);
        // Barra flotante con el modo y el zoom
        Part& pt = proj->parts[part];
        float bx = CX + 24, by = CY + CH - 76, bw = 520, bh = 52;
        ui::panel(bx, by, bw, bh, 26, 1, true);
        float seg = 120;
        rd::rect(bx + 8 + (pt.fr.fit ? seg : 0), by + 8, seg, 36, 18, T.accent);
        rd::text("Llenar", bx + 8 + seg / 2, by + 13, 18, pt.fr.fit ? T.text : T.on_accent, rd::Center, 0, !pt.fr.fit);
        rd::text("Ajustar", bx + 8 + seg * 1.5f, by + 13, 18, pt.fr.fit ? T.on_accent : T.text, rd::Center, 0, pt.fr.fit);
        char z[32];
        snprintf(z, sizeof(z), "Zoom %d %%", (int)lroundf(pt.fr.zoom * 100));
        rd::text(z, bx + 2 * seg + 34, by + 13, 18, T.text);
        rd::text(mock ? "Con menú" : "Solo fondo", bx + bw - 24, by + 13, 18, T.sub, rd::Right);
    }
    Hints hints() override {
        return {{"L R", "Zoom"}, {"Y", "Llenar/Ajustar"}, {"X", "Menú"}, {"B", "Cancelar"}, {"A", "Listo"}};
    }
};

// ═════════════════════════ Editor del tema ═════════════════════════

// ═════════════════════════ Desenfoque del fondo (barra + número) ═════════════════════════
struct BlurSheet : Screen {
    std::shared_ptr<Project> proj;
    int part, before;
    BlurSheet(std::shared_ptr<Project> p, int pt) : proj(std::move(p)), part(pt), before(proj->parts[pt].fr.blur) {}
    bool modal() const override { return true; }
    static constexpr float X = 352, Y = 474, W = 884, H = 96, BX = X + 230, BW = 480;
    int& val() { return proj->parts[part].fr.blur; }
    void set(int v) { val() = std::clamp(v, 0, 100); }
    void done() {
        save_project(*proj);
        app::pop();
    }
    void update(const Input& in) override {
        if (in.rep & B_RIGHT) set(val() + 1);
        if (in.rep & B_LEFT) set(val() - 1);
        if (in.down & B_R) set(val() + 10);
        if (in.down & B_L) set(val() - 10);
        if (in.down & B_Y) type_number();
        if (in.down & B_A) { done(); return; }
        if (in.down & B_B) { set(before); app::pop(); return; }
        if ((in.touching || in.tap) && in.ty > Y && in.ty < Y + H) {
            if (in.tx >= BX - 20 && in.tx <= BX + BW + 20) set((int)lroundf((in.tx - BX) / BW * 100));
            if (in.tap && ui::hit(in, X + W - 150, Y + 22, 130, 52)) type_number();
        } else if (in.tap && in.ty < Y) {
            done();
        }
    }
    void type_number() {
        std::string s;
        if (plat::keyboard("Desenfoque", "Un número del 0 al 100", std::to_string(val()), s, 3)) {
            int v = 0;
            bool any = false;
            for (char c : s)
                if (c >= '0' && c <= '9') v = v * 10 + (c - '0'), any = true;
            if (any) set(v);
        }
    }
    void draw(float a) override {
        float y = Y + (1 - a) * 40;
        rd::push(0, 0, 1, a);
        ui::panel(X, y, W, H, 28, 1, true);
        ui::icon(UG_SPARK, X + 40, y + H / 2, 26, T.accent);
        rd::text("Desenfoque", X + 66, y + 22, 21, T.text, rd::Left, 0, true);
        rd::text(kTargets[part].label, X + 66, y + 52, 15, T.sub, rd::Left, 150);
        // Barra
        float t = val() / 100.0f, by = y + H / 2;
        rd::rect(BX, by - 4, BW, 8, 4, T.field);
        rd::rect(BX, by - 4, BW * t, 8, 4, T.accent);
        for (int i = 0; i <= 10; i++) rd::rect(BX + BW * i / 10.0f - 0.75f, by + 10, 1.5f, i % 5 ? 5 : 9, 0, T.faint);
        rd::shadow(BX + BW * t - 14, by - 14, 28, 28, 14, 8, hex(0x000000, 0.25f), 2);
        rd::circle(BX + BW * t, by, 14, hex(0xFFFFFF));
        rd::ring(BX + BW * t, by, 14, 2, T.accent);
        // Número editable
        float nx = X + W - 150;
        rd::rect(nx, y + 22, 130, 52, 16, T.field);
        rd::stroke(nx, y + 22, 130, 52, 16, 1.5f, T.accent);
        rd::text(std::to_string(val()), nx + 60, y + 31, 28, T.text, rd::Center, 0, true);
        ui::btn_badge(nx + 96, y + 35, "Y", 24);
        rd::pop();
    }
    Hints hints() override { return {{"‹ ›", "±1"}, {"L R", "±10"}, {"Y", "Escribir"}, {"B", "Cancelar"}, {"A", "Listo"}}; }
};

struct EditorScreen : Screen {
    std::shared_ptr<Project> proj;
    int sel = 1;          // 0 nombre, 1..7 fondos, 8 íconos, 9 cards, 10 botones, 11 animaciones, 12 aplicar
    int opt[13] = {};     // opción elegida en cada sección
    int shown = 0;        // parte que se ve en la vista previa
    int prev_shown = 0;
    float fade = 1;
    float anim_t0 = 0;    // inicio de la demostración de animaciones
    ui::Focus focus;
    static constexpr float SX = 24, SY = 24, SW = 284, SH = 672;
    static constexpr float CX = 332, CY = 66, CW = 924, CH = 520;
    static constexpr float RY0 = 108, RH = 42;
    static constexpr int S_ICONS = 8, S_CARDS = 9, S_BTNS = 10, S_ANIM = 11, S_APPLY = 12;

    EditorScreen(std::shared_ptr<Project> p) : proj(std::move(p)) {}
    ~EditorScreen() override {
        proj->free_gpu();
        g_projects_dirty = true;
    }

    static bool is_home_section(int s) { return s >= S_ICONS && s <= S_ANIM; }
    int part_of(int s) const { return s >= 1 && s <= kParts ? s - 1 : -1; }
    int view_part() const {
        if (is_home_section(sel)) return 0;
        int p = part_of(sel);
        return p >= 0 ? p : shown;
    }

    bool draw_backdrop() override {
        int p = view_part();
        if (proj->parts[p].has) {
            draw_wallpaper(proj->parts[p], 0, 0, plat::W, plat::H, 0, g_console_dark);
            rd::rect(0, 0, plat::W, plat::H, 0, T.dark ? hex(0x000000, 0.35f) : hex(0xFFFFFF, 0.30f));
        } else app::draw_aurora();
        return true;
    }

    void pick_for(int part) {
        auto pr = proj;
        app::push(new SourceSheet([pr, part](std::shared_ptr<Image> img, const std::string&) {
            auto px = std::make_shared<PartPixels>();
            auto err = std::make_shared<std::string>();
            auto ok = std::make_shared<bool>(false);
            auto dims = std::make_shared<std::pair<int, int>>();
            app::run_busy("Preparando la imagen…",
                [=](const std::atomic<bool>&) {
                    Image stored;
                    *ok = store_part_image(*pr, part, *img, stored, *err);
                    if (*ok) {
                        make_part_pixels(stored, *px);
                        *dims = {stored.w, stored.h};
                    }
                },
                [=] {
                    if (!*ok) { app::dialog("No se pudo guardar", *err); return; }
                    Part& pt = pr->parts[part];
                    upload_part(pt, *px);
                    pt.has = true;
                    pt.iw = dims->first;
                    pt.ih = dims->second;
                    pt.fr = Framing();
                    pt.fr.fit = pt.ih > pt.iw; // las verticales quedan mejor ajustadas
                    save_project(*pr);
                    app::pop(); // cierra la hoja
                    app::push(new FramingScreen(pr, part));
                });
        }));
    }

    void rename() {
        app::dialog("Datos del tema", "Nombre: " + proj->name + "\nAutor: " + (proj->author.empty() ? "Lienzo" : proj->author),
                    {"Cambiar autor", "Cambiar nombre"}, [this](int b) {
                        std::string s;
                        if (b == 1 && plat::keyboard("Nombre del tema", "Escribe un nombre", proj->name, s, 40) && !s.empty())
                            proj->name = s;
                        if (b == 0 && plat::keyboard("Autor", "Tu nombre o apodo", proj->author, s, 32))
                            proj->author = s;
                        save_project(*proj);
                    });
    }

    // ─── Aplicar: instala todo dentro de Lienzo y reinicia ───
    std::string home_summary() const {
        std::vector<std::string> v;
        if (proj->parts[0].has) v.push_back("fondo");
        const HomeLook& h = proj->home;
        HomeLook d;
        if (h.size != d.size || h.corners != d.corners || h.row != d.row || h.cursor != d.cursor || h.shape != d.shape || h.arrange != d.arrange) v.push_back("cards");
        if (h.btn_pos != d.btn_pos || h.btn_size != d.btn_size || h.online != d.online) v.push_back("botones");
        if (h.focus || h.enter) v.push_back("animaciones");
        if (proj->icon_style != IS_ORIGINAL) v.push_back("íconos");
        std::string s;
        for (size_t i = 0; i < v.size(); i++) s += (i ? (i + 1 == v.size() ? " y " : ", ") : "") + v[i];
        return s;
    }

    void apply() {
        std::string list;
        int n = 0;
        for (int i = 0; i < kParts; i++) {
            if (!proj->part_used(i)) continue;
            n++;
            list += std::string("\n• ") + kTargets[i].label;
            if (i == 0) list += " (" + home_summary() + ")";
            else if (i == 1 && proj->icon_style != IS_ORIGINAL) list += proj->parts[1].has ? " (fondo e ícono)" : " (ícono)";
        }
        if (!n) {
            app::dialog("Nada que aplicar", "Elige un fondo, cambia las cards o los íconos para alguna parte.");
            return;
        }
        std::string msg = "Se instala:" + list + "\n\nLo que no tocaste vuelve al original de Nintendo.";
        if (alt_home_active()) msg += "\nSe apaga CardsNX para que se vea tu tema en el HOME.";
        msg += "\nLa consola se reiniciará.";
        app::dialog("Aplicar tema", msg, {"Cancelar", "Aplicar y reiniciar"}, [this](int b) {
            if (b != 1) return;
            auto pr = proj;
            auto err = std::make_shared<std::string>();
            auto warn = std::make_shared<std::vector<std::string>>();
            auto ok = std::make_shared<bool>(false);
            app::run_busy("Preparando el tema…",
                [=](const std::atomic<bool>&) { *ok = install_all(*pr, *err, *warn); },
                [=] {
                    nxi::set_status(nullptr);
                    if (!*ok) { app::dialog("No se pudo aplicar", *err); return; }
                    auto reboot = [] {
                        plat::request_reboot();
                        app::quit();
                    };
                    if (warn->empty()) { reboot(); return; }
                    std::string w;
                    for (auto& s : *warn) w += "• " + s + "\n";
                    app::dialog("Tema instalado con avisos", w, {"Reiniciar"}, [reboot](int) { reboot(); });
                });
        });
    }

    // En el hilo de trabajo.
    static bool install_all(const Project& p, std::string& err, std::vector<std::string>& warn) {
        nxi::set_status([](const std::string& s) { app::set_busy_msg(s); });
        if (!nxi::init(err)) return false;
        std::vector<std::string> paths;
        std::vector<int> parts;
        app::set_busy_msg("Creando el tema…");
        if (!export_project(p, nxi::firmware_major(), paths, parts, err)) return false;
        bool installed[kParts] = {};
        for (size_t k = 0; k < paths.size(); k++) {
            int i = parts[k];
            app::set_busy_msg(std::string("Instalando ") + kTargets[i].label + "…");
            auto r = nxi::install(read_file_bytes(paths[k]));
            if (!r.ok) {
                err = std::string(kTargets[i].label) + ": " + r.error;
                return false;
            }
            for (auto& w : r.warnings) warn.push_back(std::string(kTargets[i].label) + ": " + w);
            installed[i] = true;
        }
        if (installed[1]) {
            std::string e;
            if (!nxi::ensure_lock_patches(e)) warn.push_back("Bloqueo: " + e + " Puede que la pantalla de bloqueo no cambie.");
        }
        for (int i = 0; i < kParts; i++)
            if (!installed[i]) nxi::uninstall_part(kTargets[i].id);
        if (alt_home_active() && !disable_alt_home()) warn.push_back("No se pudo apagar CardsNX: tu HOME seguirá siendo ese.");
        return true;
    }

    // ─── Opciones de cada sección (chips bajo la vista previa) ───
    struct Opt {
        const char* name;
        int* v;  // nullptr = estilo (preset)
        int n;
        const char* const* labels;
    };
    std::vector<Opt> options(int s) {
        HomeLook& h = proj->home;
        if (s == S_CARDS)
            return {{"Estilo", nullptr, kPresets, kPresetNames},
                    {"Forma", &h.shape, kShapes, kShapeNames},
                    {"Distribución", &h.arrange, kArranges, kArrangeNames},
                    {"Tamaño", &h.size, kSizes, kSizeNames},
                    {"Esquinas", &h.corners, kCorners, kCornerNames},
                    {"Posición", &h.row, kRows, kRowNames},
                    {"Cursor", &h.cursor, kCursors, kCursorNames}};
        if (s == S_BTNS)
            return {{"Posición", &h.btn_pos, kBtnPos, kBtnPosNames},
                    {"Tamaño", &h.btn_size, kBtnSizes, kBtnSizeNames},
                    {"Cuáles", &h.online, kOnline, kOnlineNames}};
        if (s == S_ANIM)
            return {{"Al elegir un juego", &h.focus, kFocus, kFocusNames},
                    {"Al abrir el HOME", &h.enter, kEnter, kEnterNames}};
        return {};
    }
    std::string opt_label(const Opt& o) {
        if (!o.v) {
            int p = home_preset_of(proj->home);
            return p < 0 ? "Propio" : kPresetNames[p];
        }
        return o.labels[*o.v];
    }
    void opt_step(int s, int i, int d) {
        auto ops = options(s);
        if (i < 0 || i >= (int)ops.size()) return;
        Opt& o = ops[i];
        if (!o.v) {
            int p = home_preset_of(proj->home);
            p = p < 0 ? (d > 0 ? 1 : 0) : (p + d + kPresets) % kPresets;
            proj->home = home_preset(p);
        } else {
            *o.v = (*o.v + d + o.n) % o.n;
        }
        anim_t0 = ui::g_time; // vuelve a mostrar la animación desde el principio
        save_project(*proj);
    }
    float chip_x(int s, int i) { return CX + i * (CW + 10) / options(s).size(); }
    float chip_w(int s) { return (CW + 10) / options(s).size() - 10; }

    void activate() {
        if (sel == 0) rename();
        else if (sel == S_APPLY) apply();
        else if (sel == S_ICONS) proj->icon_style = (proj->icon_style + 1) % IS_COUNT, save_project(*proj);
        else if (is_home_section(sel)) opt_step(sel, opt[sel], 1);
        else pick_for(part_of(sel));
    }

    float row_y(int s) const {
        if (s == 0) return SY + 18;
        if (s >= S_ICONS) return RY0 + (s - 1) * RH + 12;
        return RY0 + (s - 1) * RH;
    }

    void update(const Input& in) override {
        int old = sel;
        if (in.rep & B_DOWN) sel = std::min((int)S_APPLY, sel + 1);
        if (in.rep & B_UP) sel = std::max(0, sel - 1);
        if (sel != old && (sel == S_ANIM)) anim_t0 = ui::g_time;
        if (in.down & B_A) activate();
        if (in.down & B_PLUS) apply();
        if (in.down & B_B) { app::pop(); return; }
        int p = part_of(sel);
        if (p >= 0) {
            if (in.down & B_Y) pick_for(p);
            if ((in.down & B_X) && proj->parts[p].has) app::push(new FramingScreen(proj, p));
            if ((in.down & B_ZR) && proj->parts[p].has) app::push(new BlurSheet(proj, p));
            if ((in.down & B_MINUS) && proj->parts[p].has) {
                app::dialog("Quitar fondo", std::string("¿Quitar el fondo de ") + kTargets[p].label + "?", {"Cancelar", "Quitar"},
                            [this, p](int b) {
                                if (b == 1) { remove_part_image(*proj, p); save_project(*proj); }
                            });
            }
        }
        if (sel >= S_CARDS && sel <= S_ANIM) {
            int n = (int)options(sel).size();
            if (in.rep & B_RIGHT) opt[sel] = std::min(n - 1, opt[sel] + 1);
            if (in.rep & B_LEFT) opt[sel] = std::max(0, opt[sel] - 1);
            if (in.down & B_R) opt_step(sel, opt[sel], 1);
            if (in.down & B_L) opt_step(sel, opt[sel], -1);
        }
        if (sel == S_ICONS) {
            int st = proj->icon_style, co = proj->icon_color;
            if (in.down & B_R) proj->icon_style = (proj->icon_style + 1) % IS_COUNT;
            if (in.down & B_L) proj->icon_style = (proj->icon_style + IS_COUNT - 1) % IS_COUNT;
            if ((in.rep & B_RIGHT) || (in.down & B_ZR)) proj->icon_color = (proj->icon_color + 1) % kIconColorCount;
            if ((in.rep & B_LEFT) || (in.down & B_ZL)) proj->icon_color = (proj->icon_color + kIconColorCount - 1) % kIconColorCount;
            if (co != proj->icon_color && proj->icon_style == IS_ORIGINAL) proj->icon_style = IS_RELLENO;
            if (st != proj->icon_style || co != proj->icon_color) save_project(*proj);
        }
        // Toques
        if (in.tap) {
            for (int s = 0; s <= S_APPLY; s++) {
                float y = s == S_APPLY ? SY + SH - 76 : row_y(s), h = s == 0 ? 64 : s == S_APPLY ? 56 : RH - 4;
                if (ui::hit(in, SX + 12, y, SW - 24, h)) {
                    if (sel == s) activate();
                    else {
                        sel = s;
                        if (s == S_ANIM) anim_t0 = ui::g_time;
                    }
                }
            }
            tap_toolbar(in);
        }
        int v = view_part();
        if (v != shown) {
            prev_shown = shown;
            shown = v;
            fade = 0;
        }
        fade = ui::approach(fade, 1, 10, in.dt);
    }

    // Barra de acciones bajo la vista previa (fondos)
    struct Btn {
        float x, w;
        const char* badge;
        std::string label;
        int act;
    };
    static std::string blur_label(const Part& pt) {
        return pt.fr.blur ? "Desenfoque " + std::to_string(pt.fr.blur) : std::string("Desenfoque");
    }
    std::vector<Btn> toolbar_buttons() {
        std::vector<Btn> v;
        int p = part_of(sel);
        float x = CX;
        auto add = [&](const char* b, const std::string& l, int act) {
            float w = rd::text_w(l, 19, true) + 76;
            v.push_back({x, w, b, l, act});
            x += w + 12;
        };
        if (p >= 0) {
            const Part& pt = proj->parts[p];
            add("Y", pt.has ? "Cambiar fondo" : "Elegir fondo", 0);
            if (pt.has) add("X", "Encuadre", 1);
            if (pt.has) add("ZR", blur_label(pt).c_str(), 3);
            if (pt.has) add("−", "Quitar", 2);
        }
        return v;
    }
    void tap_toolbar(const Input& in) {
        int p = part_of(sel);
        for (auto& b : toolbar_buttons())
            if (ui::hit(in, b.x, CY + CH + 22, b.w, 52)) {
                if (b.act == 0) pick_for(p);
                if (b.act == 1) app::push(new FramingScreen(proj, p));
                if (b.act == 2) { remove_part_image(*proj, p); save_project(*proj); }
                if (b.act == 3) app::push(new BlurSheet(proj, p));
            }
        if (sel >= S_CARDS && sel <= S_ANIM) {
            int n = (int)options(sel).size();
            for (int c = 0; c < n; c++)
                if (ui::hit(in, chip_x(sel, c), CY + CH + 14, chip_w(sel), 52)) {
                    if (opt[sel] == c) opt_step(sel, c, 1);
                    else opt[sel] = c;
                }
        }
        if (sel == S_ICONS) {
            float y = CY + CH + 22;
            for (int i = 0; i < IS_COUNT; i++)
                if (ui::hit(in, CX + i * 112, y, 104, 52)) { proj->icon_style = i; save_project(*proj); }
            for (int i = 0; i < kIconColorCount; i++)
                if (ui::hit(in, CX + 470 + i * 46, y + 6, 40, 40)) {
                    proj->icon_color = i;
                    if (proj->icon_style == IS_ORIGINAL) proj->icon_style = IS_RELLENO;
                    save_project(*proj);
                }
        }
    }

    std::string section_value(int s) {
        const HomeLook& h = proj->home;
        switch (s) {
            case S_ICONS: return kIconStyleNames[proj->icon_style];
            case S_CARDS: {
                int p = home_preset_of(h);
                return p < 0 ? "Propio" : kPresetNames[p];
            }
            case S_BTNS: return h.online ? "Esenciales" : kBtnPosNames[h.btn_pos];
            case S_ANIM: return h.focus || h.enter ? "Activas" : "Original";
        }
        return "";
    }

    void row(int s, int glyph, const char* label, const std::string& value, float dt) {
        float y = row_y(s);
        bool on = sel == s;
        if (on) {
            rd::rect(SX + 12, y, SW - 24, RH - 4, 14, rd::alpha(T.accent, T.dark ? 0.22f : 0.12f));
            focus.to(SX + 12, y, SW - 24, RH - 4, 14, dt);
        }
        ui::icon(glyph, SX + 42, y + (RH - 4) / 2, 22, on ? T.accent : T.sub);
        rd::text(label, SX + 66, y + 10, 18, T.text, rd::Left, 140, on);
        if (!value.empty()) rd::text(value, SX + SW - 30, y + 11, 15, value == "Original" ? T.sub : T.accent, rd::Right, 100);
    }

    void draw_sidebar(float dt) {
        ui::panel(SX, SY, SW, SH, 28);
        rd::text(proj->name, SX + 26, SY + 22, 25, T.text, rd::Left, SW - 52, true);
        rd::text("Fondos y Menú HOME", SX + 26, SY + 56, 15, T.sub);
        if (sel == 0) focus.to(SX + 12, row_y(0) - 4, SW - 24, 66, 16, dt);
        rd::rect(SX + 20, RY0 - 8, SW - 40, 1, 0, T.line);
        static const int glyphs[kParts] = {UG_HOME, UG_LOCK, UG_GRID, UG_GEAR, UG_USER, UG_NEWS, UG_USERS};
        static const char* names[kParts] = {"Menú HOME", "Bloqueo", "Programas", "Configuración", "Usuario", "Noticias",
                                            "Elegir usuario"};
        for (int i = 0; i < kParts; i++) {
            int s = i + 1;
            row(s, glyphs[i], names[i], "", dt);
            float y = row_y(s);
            const Part& pt = proj->parts[i];
            if (pt.has && pt.tex) {
                rd::image(pt.tex, SX + SW - 74, y + 8, 46, 26, 6);
                rd::stroke(SX + SW - 74, y + 8, 46, 26, 6, 1, T.line);
            } else {
                rd::ring(SX + SW - 40, y + (RH - 4) / 2, 6, 1.5f, T.faint);
            }
        }
        rd::rect(SX + 20, row_y(S_ICONS) - 7, SW - 40, 1, 0, T.line);
        row(S_ICONS, UG_PALETTE, "Íconos", section_value(S_ICONS), dt);
        row(S_CARDS, UG_GRID, "Cards", section_value(S_CARDS), dt);
        row(S_BTNS, UG_HOME, "Botones", section_value(S_BTNS), dt);
        row(S_ANIM, UG_SPARK, "Animaciones", section_value(S_ANIM), dt);
        float by = SY + SH - 76;
        ui::button(SX + 18, by, SW - 36, 56, "Aplicar tema", UG_SPARK, true);
        if (sel == S_APPLY) focus.to(SX + 18, by, SW - 36, 56, 28, dt);
    }

    void draw(float) override {
        float dt = 1 / 60.0f;
        draw_sidebar(dt);
        int v = shown;
        std::string ttl = kTargets[v].label, sub = "Vista previa";
        switch (sel) {
            case S_ICONS: ttl = "Íconos"; sub = "El HOME pinta la forma con su color; el color elegido es para el de bloqueo"; break;
            case S_CARDS: ttl = "Cards"; sub = "Tamaño, forma y lugar de los juegos en el HOME"; break;
            case S_BTNS: ttl = "Botones"; sub = "Los botones redondos del HOME"; break;
            case S_ANIM: ttl = "Animaciones"; sub = "Se repite para que la veas · abrir un juego no se puede cambiar"; break;
            default: break;
        }
        rd::text(ttl, CX + 4, 22, 26, T.text, rd::Left, 300, true);
        rd::text(sub, CX + CW, 28, 17, T.sub, rd::Right, 600);
        ui::card_shadow(CX, CY, CW, CH, 22, 1);
        float anim = sel == S_ANIM ? ui::g_time - anim_t0 : -1;
        if (fade < 0.999f) draw_part_preview(prev_shown, *proj, CX, CY, CW, CH, 22, g_console_dark);
        rd::push(0, 0, 1, fade);
        draw_part_preview(v, *proj, CX, CY, CW, CH, 22, g_console_dark, sel == S_ICONS, anim);
        rd::pop();
        rd::stroke(CX, CY, CW, CH, 22, 1, T.edge);
        int p = part_of(sel);
        if (p >= 0 && !proj->parts[p].has) {
            float w = 360, h = 64, x = CX + (CW - w) / 2, y = CY + CH / 2 - h / 2;
            ui::panel(x, y, w, h, 32, 1, true);
            ui::icon(UG_PLUS, x + 36, y + h / 2, 24, T.accent);
            rd::text("Pulsa A para elegir un fondo", x + 62, y + 19, 20, T.text, rd::Left, 0, true);
        }
        float ty = CY + CH + 22;
        if (sel >= S_CARDS && sel <= S_ANIM) {
            auto ops = options(sel);
            float y = CY + CH + 14, w = chip_w(sel);
            for (int c = 0; c < (int)ops.size(); c++) {
                float x = chip_x(sel, c);
                bool s = opt[sel] == c;
                rd::glass(x, y, w, 52, 18, s ? T.glass_hi : T.glass);
                if (s) rd::rect(x, y, w, 52, 18, rd::alpha(T.accent, T.dark ? 0.28f : 0.16f));
                rd::stroke(x, y, w, 52, 18, s ? 2 : 1, s ? T.accent : T.edge);
                rd::text(ops[c].name, x + w / 2, y + 5, 13, T.sub, rd::Center, w - 16);
                std::string lb = opt_label(ops[c]);
                if (s) {
                    rd::text("‹", x + 9, y + 21, 18, T.accent, rd::Center);
                    rd::text("›", x + w - 9, y + 21, 18, T.accent, rd::Center);
                }
                rd::text(lb, x + w / 2, y + 24, 16, T.text, rd::Center, w - 28, true);
            }
        } else if (sel == S_ICONS) {
            for (int i = 0; i < IS_COUNT; i++) ui::chip(CX + i * 112, ty, 104, 52, kIconStyleNames[i], proj->icon_style == i);
            for (int i = 0; i < kIconColorCount; i++) {
                float cx = CX + 490 + i * 46, cy = ty + 26;
                bool s = proj->icon_color == i;
                rd::shadow(cx - 17, cy - 17, 34, 34, 17, 6, hex(0x000000, 0.2f), 2);
                rd::rect_grad(cx - 17, cy - 17, 34, 34, 17, hex(kIconColors[i].a), hex(kIconColors[i].b));
                rd::stroke(cx - 17, cy - 17, 34, 34, 17, 1, hex(0x000000, 0.12f));
                if (s) rd::ring(cx, cy, 23, 3, T.accent);
            }
        } else {
            for (auto& b : toolbar_buttons()) {
                rd::glass(b.x, ty, b.w, 52, 26, T.glass_hi);
                rd::stroke(b.x, ty, b.w, 52, 26, 1, T.edge);
                ui::btn_badge(b.x + 14, ty + 13, b.badge, 26);
                rd::text(b.label, b.x + 52, ty + 13, 19, T.text, rd::Left, 0, true);
            }
        }
        focus.draw();
    }
    Hints hints() override {
        if (sel == S_ICONS) return {{"L R", "Estilo"}, {"‹ ›", "Color"}, {"+", "Aplicar"}, {"B", "Salir"}};
        if (sel >= S_CARDS && sel <= S_ANIM) return {{"‹ ›", "Opción"}, {"L R", "Cambiar"}, {"+", "Aplicar"}, {"B", "Salir"}};
        return {{"+", "Aplicar"}, {"B", "Salir"}};
    }
};

// ═════════════════════════ Inicio: tus temas ═════════════════════════
struct HomeScreen : Screen {
    std::vector<ProjectInfo> projects;
    int sel = 0;
    float scroll = 0, drag_scroll = 0;
    ui::Focus focus;
    bool loaded = false;
    std::vector<float> lift;
    static constexpr float CW = 340, CH = 292, GX = 28, X0 = 64, Y0 = 196;

    HomeScreen() { reload(); }
    ~HomeScreen() override {
        for (auto& p : projects) rd::destroy(p.tex);
    }
    void reload() {
        auto list = std::make_shared<std::vector<ProjectInfo>>();
        for (auto& p : projects) rd::destroy(p.tex);
        projects.clear();
        loaded = false;
        app::run_busy("Cargando tus temas…", [list](const std::atomic<bool>&) { *list = list_projects(); },
                      [this, list] {
                          projects = std::move(*list);
                          for (auto& p : projects) {
                              p.tex = rd::upload_rgb(p.thumb);
                              p.thumb = Image();
                          }
                          sel = std::min(sel, (int)projects.size());
                          loaded = true;
                      });
    }
    int count() const { return (int)projects.size() + 1; }
    void open(int i) {
        std::shared_ptr<Project> pr;
        if (i == 0) {
            pr = new_project();
            save_project(*pr);
            app::push(new EditorScreen(pr));
            return;
        }
        pr = std::make_shared<Project>();
        if (!load_project_json(projects[i - 1].id, *pr)) { app::dialog("No se pudo abrir", "El tema está dañado."); return; }
        // Decodifica los fondos en segundo plano y los sube a la GPU al terminar.
        auto px = std::make_shared<std::vector<PartPixels>>(kParts);
        app::run_busy("Abriendo el tema…",
            [pr, px](const std::atomic<bool>&) {
                for (int k = 0; k < kParts; k++) {
                    if (!pr->parts[k].has) continue;
                    Image src;
                    std::string err;
                    if (load_image_file(pr->source_path(k), src, 1600, err)) make_part_pixels(src, (*px)[k]);
                }
            },
            [pr, px] {
                for (int k = 0; k < kParts; k++)
                    if (pr->parts[k].has) upload_part(pr->parts[k], (*px)[k]);
                app::push(new EditorScreen(pr));
            });
    }
    void cell(int i, float& x, float& y) {
        x = X0 + i * (CW + GX) - scroll;
        y = Y0;
    }
    void update(const Input& in) override {
        if (g_projects_dirty) {
            g_projects_dirty = false;
            reload();
            return;
        }
        int n = count();
        if (in.rep & B_RIGHT) sel = std::min(n - 1, sel + 1);
        if (in.rep & B_LEFT) sel = std::max(0, sel - 1);
        if (in.down & B_A) open(sel);
        if (in.down & B_PLUS) app::quit();
        if (in.down & B_Y) {
            app::dialog("Tema original", "Se quita el tema instalado en todas las partes y la consola se reinicia.",
                        {"Cancelar", "Quitar y reiniciar"}, [](int b) {
                            if (b != 1) return;
                            app::run_busy("Quitando el tema…",
                                [](const std::atomic<bool>&) {
                                    for (int i = 0; i < kParts; i++) nxi::uninstall_part(kTargets[i].id);
                                },
                                [] {
                                    plat::request_reboot();
                                    app::quit();
                                });
                        });
        }
        if ((in.down & B_X) && sel > 0) {
            std::string id = projects[sel - 1].id, nm = projects[sel - 1].name;
            app::dialog("Borrar tema", "¿Borrar «" + nm + "»? Los temas ya instalados no se tocan.", {"Cancelar", "Borrar"},
                        [this, id](int b) {
                            if (b == 1) { delete_project(id); reload(); }
                        });
        }
        if (in.touch_start) drag_scroll = scroll;
        if (in.dragging) scroll = drag_scroll - (in.tx - in.sx);
        else if (in.tap) {
            for (int i = 0; i < n; i++) {
                float x, y;
                cell(i, x, y);
                if (ui::hit(in, x, y, CW, CH)) {
                    sel = i;
                    open(i);
                }
            }
        }
        if (!in.touching) {
            float x = sel * (CW + GX), view = plat::W - 2 * X0;
            float target = scroll;
            if (x < scroll) target = x;
            if (x + CW > scroll + view) target = x + CW - view;
            target = std::clamp(target, 0.f, std::max(0.f, n * (CW + GX) - GX - view));
            scroll = ui::approach(scroll, target, 12, in.dt);
        }
    }
    void draw(float) override {
        float dt = 1 / 60.0f;
        rd::text("Lienzo", 64, 44, 58, T.text, rd::Left, 0, true);
        rd::text("Diseña cómo se ve tu consola: fondos, íconos y más.", 68, 118, 22, T.sub);
        int n = count();
        for (int i = 0; i < n; i++) {
            float x, y;
            cell(i, x, y);
            if (x > plat::W || x + CW < 0) continue;
            bool s = i == sel;
            if ((int)lift.size() < n) lift.resize(n, 0);
            float& L = lift[i];
            L = ui::approach(L, s ? 1 : 0, 12, dt);
            rd::push(0, -8 * L, 1 + 0.03f * L, 1, x + CW / 2, y + CH / 2);
            ui::card_shadow(x, y, CW, CH, 26, 0.3f + 0.7f * L);
            rd::glass(x, y, CW, CH, 26, T.glass_hi);
            rd::stroke(x, y, CW, CH, 26, 1, T.edge);
            if (i == 0) {
                rd::shadow(x + CW / 2 - 46, y + 62, 92, 92, 46, 18, rd::alpha(T.accent, 0.4f), 8);
                rd::rect_grad(x + CW / 2 - 46, y + 62, 92, 92, 46, hex(0x5EEAD4), hex(0x0F766E));
                ui::icon(UG_PLUS, x + CW / 2, y + 108, 40, hex(0xFFFFFF));
                rd::text("Nuevo tema", x + CW / 2, y + 186, 26, T.text, rd::Center, 0, true);
                rd::text("Empieza desde cero", x + CW / 2, y + 226, 18, T.sub, rd::Center);
            } else {
                auto& p = projects[i - 1];
                float th = CW * 9 / 16;
                if (p.tex) rd::image_uv(p.tex, x + 10, y + 10, CW - 20, th - 10, 18, 0, 0, 1, 1);
                else {
                    rd::rect(x + 10, y + 10, CW - 20, th - 10, 18, T.field);
                    ui::icon(UG_PHOTO, x + CW / 2, y + th / 2 + 5, 48, T.faint);
                }
                rd::text(p.name, x + 22, y + th + 18, 23, T.text, rd::Left, CW - 44, true);
                rd::text(std::to_string(p.parts) + (p.parts == 1 ? " parte" : " partes"), x + 22, y + th + 54, 17, T.sub);
            }
            rd::pop();
            if (s) focus.to_scaled(x, y, CW, CH, 26, 1.03f, -8, dt);
        }
        focus.draw();
        if (loaded && projects.empty()) {
            rd::text_wrap("Crea tu primer tema: elige fondos para el menú, la pantalla de bloqueo y más, y cambia los íconos.",
                          64 + CW + GX + 10, Y0 + 90, 21, T.sub, 600, 32);
        }
    }
    Hints hints() override {
        if (sel > 0) return {{"X", "Borrar"}, {"Y", "Tema original"}, {"+", "Salir"}, {"A", "Abrir"}};
        return {{"Y", "Tema original"}, {"+", "Salir"}, {"A", "Crear"}};
    }
};

Screen* make_home_screen() {
    g_console_dark = plat::dark_theme();
    return new HomeScreen();
}

#include "homelook.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "json.hpp"

using nlohmann::json;

const char* const kSizeNames[] = {"Pequeñas", "Normales", "Grandes", "Enormes"};
const char* const kCornerNames[] = {"Original", "Suaves", "Redondas", "Muy redond.", "Círculo"};
const char* const kRowNames[] = {"Centro", "Arriba", "Abajo"};
const char* const kCursorNames[] = {"Original", "Fino", "Grueso"};
const char* const kShapeNames[] = {"Cuadradas", "Carta", "Carta negra", "Vidrio"};
const char* const kArrangeNames[] = {"Fila", "2 filas", "3DS", "Cuadros", "Lista"};
const char* const kBtnPosNames[] = {"Abajo", "Arriba", "Derecha", "Izquierda", "Esquina", "A los lados"};
const char* const kBtnSizeNames[] = {"Normales", "Pequeños"};
const char* const kOnlineNames[] = {"Todos", "Esenciales"};
const char* const kFocusNames[] = {"Original", "Sutil", "Rebote", "Flotar", "Pop", "Saltar", "Inclinar"};
const char* const kEnterNames[] = {"Original", "Suave", "Subir", "Zoom", "Cascada", "Desde abajo", "Desde la derecha",
                                   "Explosión"};
const char* const kPresetNames[] = {"Original", "Compacto", "Grande", "Galería", "Burbuja", "Dock",
                                    "Minimal",  "Rieles",   "3DS",    "Lista",   "Esquina", "Estante"};

namespace {
const float kScale[] = {0.7f, 1.0f, 1.15f, 1.25f};
const float kRadius[] = {-1, 16, 40, 72, 128}; // en unidades de la card (256)
const float kBorder[] = {6, 3, 10};
constexpr float kStockCardY = 322;  // centro de la fila original (pantalla)
constexpr float kStockBtnY = 546;   // botones originales (pantalla)
constexpr float kCardW = 224, kCardH = 320; // card tipo carta (vertical, como CardsNX)
constexpr float kFramePad = 10;              // borde de la carta elegida
constexpr float kTipY = 152;
// El globo del nombre se dibuja a escala 0.8 en pantalla; estos desfases salen del render del HOME.
constexpr float kTipDX = 91, kTipDY = 65.6f;

// Botones redondos del HOME 20.0 en su orden (los que no existen en tu versión se ignoran).
struct BtnDef {
    const char* pane;
    int slot;
    bool essential;
};
const BtnDef kBtns[] = {{"L_BtnLR", 6, false},   {"L_BtnNoti", 1, false}, {"L_BtnShop", 2, false},
                        {"L_BtnPvr", 0, true},   {"L_BtnSplay", 8, false}, {"L_BtnCtrl", 3, true},
                        {"L_BtnVgc", 7, false},  {"L_BtnSet", 4, true},   {"L_BtnPow", 5, true}};
} // namespace

bool HomeLook::is_default() const { return *this == HomeLook(); }

HomeLook home_preset(int i) {
    HomeLook l;
    switch (i) {
        case 1: l.size = 0; l.corners = 1; l.btn_size = 1; l.focus = 1; l.enter = 1; break;                // Compacto
        case 2: l.size = 2; l.corners = 2; l.focus = 2; l.enter = 2; break;                                 // Grande
        case 3: l.size = 3; l.corners = 1; l.btn_size = 1; l.online = 1; l.focus = 1; l.enter = 3; break;   // Galería
        case 4: l.size = 0; l.corners = 4; l.cursor = 2; l.focus = 4; l.enter = 4; break;                   // Burbuja
        case 5: l.corners = 2; l.row = 2; l.btn_pos = 1; l.btn_size = 1; l.focus = 3; l.enter = 2; break;   // Dock
        case 6: l.corners = 3; l.cursor = 1; l.btn_size = 1; l.online = 1; l.focus = 1; l.enter = 1; break; // Minimal
        case 7: l.shape = 1; l.corners = 2; l.btn_pos = 5; l.focus = 2; l.enter = 2; break;                 // Rieles
        case 8: l.arrange = 2; l.corners = 1; l.btn_size = 1; l.focus = 5; l.enter = 7; break;              // 3DS
        case 9: l.arrange = 4; l.corners = 2; l.btn_pos = 2; l.focus = 5; l.enter = 4; break;               // Lista
        case 10: l.size = 2; l.corners = 2; l.btn_pos = 4; l.online = 1; l.focus = 6; l.enter = 5; break;   // Esquina
        case 11: l.arrange = 1; l.shape = 3; l.corners = 2; l.btn_size = 1; l.focus = 2; l.enter = 4; break; // Estante
        default: break;
    }
    return l;
}

int home_preset_of(const HomeLook& l) {
    for (int i = 0; i < kPresets; i++)
        if (home_preset(i) == l) return i;
    return -1;
}

HomeGeo home_geo(const HomeLook& l) {
    HomeGeo g{};
    g.frame = l.shape;
    g.cursor_w = kBorder[l.cursor];
    g.btn_moved = !(l.btn_pos == 0 && l.btn_size == 0 && l.online == 0);

    // ─ Botones ─
    std::vector<const BtnDef*> vis;
    for (auto& b : kBtns)
        if (!l.online || b.essential) vis.push_back(&b);
    int n = (int)vis.size();
    float bs = l.btn_size ? 0.8f : 1.0f;
    std::vector<std::pair<float, float>> pos(n);
    auto row_at = [&](float y, float sp, float cx) {
        for (int i = 0; i < n; i++) pos[i] = {cx + (i - (n - 1) / 2.0f) * sp, y};
    };
    auto column = [&](int from, int to, float x) {
        int m = to - from;
        float sp = std::min(90 * g.btn_s, 480.0f / std::max(1, m - 1));
        for (int i = from; i < to; i++) pos[i] = {x, 370 + (i - from - (m - 1) / 2.0f) * sp};
    };
    switch (l.btn_pos) {
        case 1: g.btn_s = bs * 0.72f; row_at(68, (l.online ? 108 : 90) * g.btn_s, 640); break;
        case 2: g.btn_s = bs * 0.78f; column(0, n, 1222); break;
        case 3: g.btn_s = bs * 0.78f; column(0, n, 58); break;
        case 4: { // Esquina: fila chica arriba a la derecha, bajo el reloj
            g.btn_s = bs * 0.55f;
            float sp = 100 * g.btn_s;
            for (int i = 0; i < n; i++) pos[i] = {1232 - (n - 1 - i) * sp, 106};
            break;
        }
        case 5: { // A los lados: una mitad a la izquierda y otra a la derecha
            g.btn_s = bs * 0.78f;
            int half = (n + 1) / 2;
            column(0, half, 58);
            column(half, n, 1222);
            break;
        }
        default:
            g.btn_s = bs;
            row_at(l.btn_size ? 556 : kStockBtnY, (l.online ? 108 : 90) * g.btn_s, 640);
            break;
    }
    for (auto& b : kBtns) {
        BtnPos p{b.pane, b.slot, 0, 0, false};
        for (int i = 0; i < n; i++)
            if (vis[i] == &b) p = {b.pane, b.slot, pos[i].first, pos[i].second, true};
        g.btns.push_back(p);
    }

    // ─ Zona libre para los juegos ─
    bool left_col = l.btn_pos == 3 || l.btn_pos == 5, right_col = l.btn_pos == 2 || l.btn_pos == 5;
    float bottom = l.btn_pos == 0 ? pos[0].second - 38 * g.btn_s - 14 : 610;
    g.card_w = g.frame ? kCardW : 256;
    g.card_h = g.frame ? kCardH : 256;
    g.names = l.arrange == 4;
    g.tip_custom = g.frame || g.names;
    g.lift_k = 1;
    g.card_k = 1;
    g.vertical = false;
    g.pill_w = 0;
    g.card_shift = 0;
    const float aspect = g.card_h / g.card_w;

    if (l.arrange == 0) {
        // Fila con desplazamiento (el HOME separa las cards 268 unidades)
        g.s = kScale[l.size] * (g.frame ? 0.8f : 1);
        float cy;
        if (g.frame) {
            // La carta elegida crece 1.15 y el nombre va debajo: que nada choque con los botones.
            float half = g.card_h / 2 * 1.15f, below = 24 + 17 + 6;
            g.s = std::min(g.s, (bottom - below - 120) / (2 * half));
            float cy_min = 120 + half * g.s, cy_max = bottom - half * g.s - below;
            if (cy_min >= cy_max) cy = cy_min;
            else if (l.row == 1) cy = cy_min;
            else if (l.row == 2) cy = cy_max;
            else cy = (cy_min + cy_max) / 2;
        } else {
            float h = 256 * g.s * 1.15f;
            float cy_min = 112 + 175 * g.s;
            float cy_max = bottom - h / 2;
            bool stock = l.size == 1 && l.row == 0 && l.btn_pos == 0 && l.btn_size == 0;
            if (stock) cy = kStockCardY;
            else if (cy_min >= cy_max) cy = cy_min;
            else if (l.row == 1) cy = cy_min;
            else if (l.row == 2) cy = cy_max;
            else cy = (cy_min + cy_max) / 2;
        }
        float x0 = (left_col ? 128 : 108) + 128 * g.s;
        for (int i = 0; i < 12; i++) g.cards.push_back({x0 + 268 * g.s * i, cy});
        g.more = {x0 + 268 * g.s * 12, cy};
        g.more_s = 1;
        g.root_s = g.s;
        g.root_x = x0 - 640 + 404 * g.s;
        g.root_y = 360 - cy;
    } else if (l.arrange == 4) {
        // Lista: la fila del HOME girada 90°, así baja hacia abajo y se desplaza con todos los juegos.
        // Las cards son cuadradas (la forma elige el color de la barra) y algo más chicas que el paso.
        g.vertical = true;
        g.frame = 0;
        g.card_w = g.card_h = 256;
        static const float kListScale[] = {0.8f, 1.0f, 1.12f, 1.25f};
        g.root_s = 0.42f * kListScale[l.size];
        g.card_k = 0.8f;
        g.s = g.root_s * g.card_k;
        float pitch = 268 * g.root_s;
        float cx = (left_col ? 170 : 70) + 128 * g.s + 24;
        float y0 = 132 + 128 * g.s * 1.1f;
        for (int i = 0; i < 12; i++) g.cards.push_back({cx, y0 + pitch * i});
        g.more = {cx, y0 + pitch * 12};
        g.more_s = 1;
        g.root_x = cx - 640;
        g.card_shift = g.root_x; // la fila queda centrada para el HOME; el dibujo se corre en cada card
        g.root_y = 360 - 404 * g.root_s - y0; // la card 0 está en x = −404 dentro de la fila
        float right = right_col ? 1150 : 1220;
        g.pill_w = std::min(560.0f, right - (cx + 128 * g.s) - 30);
        g.lift_k = std::max(1.0f, 0.55f / g.s);
    } else {
        // Cuadrícula fija: todos los juegos a la vista
        g.grid = true;
        int cols = l.arrange == 1 ? 6 : l.arrange == 2 ? 4 : 2;
        int rows = 12 / cols;
        float L = 60 + (left_col ? 110 : 0), R = 1220 - (right_col ? 110 : 0), T = 140, B = bottom;
        if (l.arrange == 3) R = std::min(R, L + 400);
        float more_w = 0.7f; // espacio para "Todos los programas", en celdas
        float title = g.frame ? 44 : 0; // con carta, el nombre va debajo de cada una
        float cell = std::min((R - L) / (cols + more_w), ((B - T) / rows - title) / aspect);
        float pitch_y = cell * aspect + title;
        g.s = cell * 0.82f / g.card_w;
        float gx0 = l.arrange == 3 ? L : (L + R) / 2 - (cols + more_w) * cell / 2;
        float gy0 = (T + B) / 2 - rows * pitch_y / 2;
        for (int i = 0; i < 12; i++)
            g.cards.push_back({gx0 + (i % cols + 0.5f) * cell, gy0 + (i / cols) * pitch_y + cell * aspect / 2});
        g.more = {gx0 + (cols + 0.35f) * cell, (T + B) / 2};
        g.more_s = std::min(0.5f, g.s * 0.6f);
        g.root_s = 1;
    }
    g.radius = kRadius[l.corners] < 0 ? (g.frame ? 20 * g.s : -1) : kRadius[l.corners] * g.s;
    return g;
}

void tip_screen(const HomeGeo& g, float sc, float lift, float& left, float& cy) {
    float up = lift * g.lift_k * g.s;
    if (g.names) {
        left = g.card_w / 2 * g.s * sc + 22 + up; // en la lista el salto es hacia la derecha
        cy = 0;
    } else {
        left = -g.card_w / 2 * g.s * sc;
        cy = g.card_h / 2 * g.s * sc + 24 - up;
    }
}

float eval_keys(const std::vector<Key>& k, float f) {
    if (k.empty()) return 0;
    if (f <= k.front().f) return k.front().v;
    for (size_t i = 1; i < k.size(); i++) {
        if (f <= k[i].f) {
            float t = (f - k[i - 1].f) / std::max(0.001f, k[i].f - k[i - 1].f);
            t = t * t * (3 - 2 * t); // Hermite con pendientes 0, igual que el bflan con Blend 0
            return k[i - 1].v + (k[i].v - k[i - 1].v) * t;
        }
    }
    return k.back().v;
}

FocusAnim focus_anim(int p) {
    FocusAnim a;
    switch (p) {
        case 1: a.scale_in = {{0, 1}, {8, 1.06f}}; a.scale_out = {{0, 1.06f}, {8, 1}}; break;
        case 2: a.scale_in = {{0, 1}, {7, 1.22f}, {14, 1.15f}}; a.scale_out = {{0, 1.15f}, {8, 1}}; break;
        case 3:
            a.scale_in = {{0, 1}, {10, 1.1f}}; a.scale_out = {{0, 1.1f}, {10, 1}};
            a.lift_in = {{0, 0}, {10, 18}}; a.lift_out = {{0, 18}, {10, 0}};
            break;
        case 4: a.scale_in = {{0, 0.92f}, {5, 1.24f}, {11, 1.15f}}; a.scale_out = {{0, 1.15f}, {6, 1}}; break;
        case 5:
            a.scale_in = {{0, 1}, {12, 1.12f}}; a.scale_out = {{0, 1.12f}, {8, 1}};
            a.lift_in = {{0, 0}, {6, 30}, {12, 12}}; a.lift_out = {{0, 12}, {8, 0}};
            break;
        case 6:
            a.scale_in = {{0, 1}, {8, 1.12f}}; a.scale_out = {{0, 1.12f}, {8, 1}};
            a.rot_in = {{0, 0}, {5, -6}, {10, 3}, {15, 0}};
            break;
        default: a.scale_in = {{0, 1}, {8, 1.15f}}; a.scale_out = {{0, 1.15f}, {8, 1}}; break; // como el HOME
    }
    return a;
}

float enter_length(int p) {
    static const float n[] = {0, 30, 36, 28, 40, 26, 30, 26};
    return n[p];
}

namespace {
// Curvas de "al abrir" en coordenadas de pantalla relativas (dy hacia abajo = positivo).
struct EnterCurves {
    std::vector<Key> all_a, all_k, top_a, hud_a, cards_a, cards_dx, cards_dy, cards_k, btn_a, btn_dy;
};
EnterCurves enter_curves(int p) {
    EnterCurves c;
    switch (p) {
        case 1: c.all_k = {{0, 0.96f}, {30, 1}}; c.all_a = {{0, 0}, {18, 1}}; break;
        case 2:
            c.top_a = {{0, 0}, {14, 1}};
            c.hud_a = {{4, 0}, {18, 1}};
            c.cards_a = {{8, 0}, {22, 1}};
            c.cards_dy = {{8, 60}, {26, -6}, {32, 0}};
            c.btn_a = {{16, 0}, {36, 1}};
            break;
        case 3:
            c.top_a = {{4, 0}, {16, 1}};
            c.hud_a = {{4, 0}, {16, 1}};
            c.cards_a = {{0, 0}, {16, 1}};
            c.cards_k = {{0, 1.5f}, {24, 1}};
            c.btn_a = {{10, 0}, {28, 1}};
            break;
        case 4:
            c.top_a = {{0, 0}, {12, 1}};
            c.hud_a = {{6, 0}, {18, 1}};
            c.cards_a = {{12, 0}, {26, 1}};
            c.cards_dx = {{12, 80}, {30, 0}};
            c.btn_a = {{22, 0}, {40, 1}};
            break;
        case 5:
            c.all_a = {{0, 0}, {14, 1}};
            c.cards_dy = {{0, 140}, {20, -8}, {26, 0}};
            c.btn_dy = {{0, 90}, {18, -6}, {24, 0}};
            break;
        case 6:
            c.top_a = {{0, 0}, {14, 1}};
            c.hud_a = {{0, 0}, {14, 1}};
            c.cards_a = {{0, 0}, {12, 1}};
            c.cards_dx = {{0, 420}, {22, -14}, {30, 0}};
            c.btn_a = {{10, 0}, {26, 1}};
            break;
        case 7:
            c.top_a = {{6, 0}, {18, 1}};
            c.hud_a = {{6, 0}, {18, 1}};
            c.cards_a = {{0, 0}, {10, 1}};
            c.cards_k = {{0, 0.4f}, {16, 1.08f}, {26, 1}};
            c.btn_a = {{12, 0}, {24, 1}};
            break;
        default: break;
    }
    return c;
}
float ev(const std::vector<Key>& k, float f, float def) { return k.empty() ? def : eval_keys(k, f); }
} // namespace

EnterState enter_state(const HomeLook& l, float f) {
    EnterCurves c = enter_curves(l.enter);
    EnterState s;
    s.all_a = ev(c.all_a, f, 1);
    s.all_k = ev(c.all_k, f, 1);
    s.top_a = ev(c.top_a, f, 1);
    s.hud_a = ev(c.hud_a, f, 1);
    s.cards_a = ev(c.cards_a, f, 1);
    s.cards_dx = ev(c.cards_dx, f, 0);
    s.cards_dy = ev(c.cards_dy, f, 0);
    s.cards_k = ev(c.cards_k, f, 1);
    s.btn_a = ev(c.btn_a, f, 1);
    s.btn_dy = ev(c.btn_dy, f, 0);
    return s;
}

// ─── layout.json ───
namespace {
json vec3(float x, float y) { return {{"X", x}, {"Y", y}, {"Z", 0}}; }
json vec2(float x, float y) { return {{"X", x}, {"Y", y}}; }
std::string num(float v) {
    char b[32];
    snprintf(b, sizeof(b), "%g", v);
    return b;
}
json usd(const char* name, float v, int type = 2) { return {{"PropName", name}, {"PropValues", {num(v)}}, {"type", type}}; }
json colors(json p, const char* c) {
    p["ColorTL"] = c;
    p["ColorTR"] = c;
    p["ColorBL"] = c;
    p["ColorBR"] = c;
    return p;
}

// Una pista de animación: pane + etiqueta (FLPA posición/rotación/escala, FLVC transparencia).
struct Track {
    std::string pane, tag;
    int target;
    std::vector<Key> keys;
};
std::string bflan(const char* name, int order, const char* hdr, const std::string& group, const std::vector<Track>& tracks) {
    json entries = json::array();
    float len = 1;
    for (const Track& t : tracks) {
        json keys = json::array();
        for (const Key& k : t.keys) {
            keys.push_back({{"Frame", k.f}, {"Value", k.v}, {"Blend", 0}});
            len = std::max(len, k.f);
        }
        json en = {{"Index", 0}, {"AnimationTarget", t.target}, {"DataType", 2}, {"KeyFrames", keys},
                   {"FLEUUnknownInt", 0}, {"FLEUEntryName", ""}};
        json* pane = nullptr;
        for (auto& e : entries)
            if (e["Name"] == t.pane) pane = &e;
        if (!pane) {
            entries.push_back({{"Name", t.pane}, {"Target", 0}, {"Tags", json::array()}, {"UnkwnownData", ""}});
            pane = &entries.back();
        }
        json* tag = nullptr;
        for (auto& g : (*pane)["Tags"])
            if (g["TagType"] == t.tag) tag = &g;
        if (!tag) {
            (*pane)["Tags"].push_back({{"Unknown", 0}, {"TagType", t.tag}, {"Entries", json::array()}});
            tag = &(*pane)["Tags"].back();
        }
        (*tag)["Entries"].push_back(en);
    }
    json j = {{"LittleEndian", true},
              {"Version", 150994944},
              {"pat1", {{"AnimationOrder", order}, {"Name", name}, {"ChildBinding", 0}, {"Groups", {group}},
                        {"Unk_StartOfFile", 0}, {"Unk_EndOfFile", 0}, {"Unk_EndOfHeader", hdr}}},
              {"pai1", {{"FrameSize", (int)std::ceil(len)}, {"Flags", 0}, {"Textures", json::array()}, {"Entries", entries}}}};
    return j.dump();
}

std::vector<Key> mapk(const std::vector<Key>& k, float mul, float add) {
    std::vector<Key> o;
    for (auto& x : k) o.push_back({x.f, x.v * mul + add});
    return o;
}
} // namespace

std::string build_home_layout(const HomeLook& l, int fw) {
    if (l.is_default()) return "";
    HomeGeo g = home_geo(l);
    const bool fw20 = fw >= 20;
    // Lista: corrimiento del dibujo de cada card (unidades de la card; ahí 1 u. = g.s px, sin giro neto).
    const float card_ox = g.card_shift / g.s;
    json base = json::array(), card = json::array(), cursor = json::array(), balloon = json::array(), anims = json::array();
    json base_groups = json::array(), card_groups = json::array(), card_mats = json::array();

    // ─ Juegos ─
    if (g.grid) {
        base.push_back({{"PaneName", "N_GameRoot"}, {"Position", vec3(0, 0)}, {"Scale", vec2(1, 1)}});
        base.push_back({{"PaneName", "N_Game"}, {"Position", vec3(0, 0)}, {"Scale", vec2(1, 1)}});
        // Sin zona de desplazamiento: la cuadrícula queda quieta.
        base.push_back({{"PaneName", "N_ScrollArea"}, {"Position", vec3(0, 58)}, {"Size", vec2(1210, 365)}, {"Visible", false}});
        base.push_back({{"PaneName", "N_ScrollWindow"}, {"Position", vec3(0, 58)}, {"Size", vec2(740, 365)}, {"Visible", false}});
        for (int i = 0; i < 12; i++) {
            char nm[16];
            snprintf(nm, sizeof(nm), "N_Icon_%02d", i);
            base.push_back({{"PaneName", nm}, {"Position", vec3(g.cards[i].cx - 640, 360 - g.cards[i].cy)}});
        }
        base.push_back({{"PaneName", "N_Icon_12"}, {"Position", vec3(g.more.cx - 640, 360 - g.more.cy)}, {"Scale", vec2(g.more_s, g.more_s)}});
        card.push_back({{"PaneName", "RootPane"}, {"Scale", vec2(g.s, g.s)}});
    } else {
        bool moved = g.vertical || std::fabs(g.root_s - 1) > 0.001f || std::fabs(g.root_y - (360 - kStockCardY)) > 0.5f ||
                     std::fabs(g.root_x) > 0.5f;
        if (moved) {
            // La zona de desplazamiento sigue a las cards (misma escala, giro y corrimiento), como en el original;
            // si no, el cursor se traba en la primera card que queda fuera de la ventana.
            for (const char* p : {"N_GameRoot", "N_ScrollArea", "N_ScrollWindow"}) {
                json q = {{"PaneName", p}, {"Position", vec3(g.root_x - g.card_shift, g.root_y)}, {"Scale", vec2(g.root_s, g.root_s)}};
                if (g.vertical) {
                    q["Rotation"] = {{"X", 0}, {"Y", 0}, {"Z", -90}};
                    // Girada, la ventana mide en X de pantalla su ALTO (322): el HOME la mide en X sin el giro,
                    // la ve angosta (±160 u.) y deja la card 0 (x = −405) "fuera" → no se puede ir a ella ni salir.
                    // Cuadrada, ese ancho vuelve a cubrir ±540 como el original.
                    std::string pn = p;
                    if (pn == "N_ScrollWindow") q["Size"] = vec2(1080, 1080);
                    else if (pn == "N_ScrollArea") q["Size"] = vec2(1300, 3000); // girada: cubre todo el ancho
                }
                base.push_back(q);
            }
            // El HOME calcula qué juego está en pantalla con x = fila.x + escala·icono.x, SIN el giro: con la fila
            // a la izquierda (x −503) la card 0 daba −673 (fuera de pantalla) y no se podía elegir ni tocar.
            // Por eso la fila va centrada y lo que se corre es el DIBUJO de la card (N_Root, N_Tip; ver
            // card_ox; B_Hit NO). El HOME ignora la Position del RootPane de la card, y mover los N_Icon rompe la cruceta.
            if (g.vertical) card.push_back({{"PaneName", "RootPane"}, {"Rotation", {{"X", 0}, {"Y", 0}, {"Z", 90}}}, {"Scale", vec2(g.card_k, g.card_k)}});
            if (g.vertical) card.push_back({{"PaneName", "N_Root"}, {"Position", vec3(card_ox, 0)}});
            // Área de enganche del cursor chica, como los temas que desplazan bien (Spotify Deck, Bounce):
            // si es grande, la cruceta no elige la card que queda a medias fuera y el cursor se traba.
            // B_Hit se queda donde el HOME cree que está la card (centro): la cruceta navega con su posición en
            // pantalla. Corrido con el dibujo, la lista se iba al dock y se trababa (8/12).
            card.push_back({{"PaneName", "B_Hit"}, {"Size", vec2(72, 80)}});
        }
    }

    // ─ Botones redondos: cada uno en su lugar ─
    if (g.btn_moved) {
        float k = g.btn_s;
        base.push_back({{"PaneName", "N_System"}, {"Position", vec3(0, 0)}, {"Scale", vec2(k, k)}});
        for (auto& b : g.btns) {
            if (b.visible) base.push_back({{"PaneName", b.pane}, {"Position", vec3((b.x - 640) / k, (360 - b.y) / k)}, {"Visible", true}});
            else base.push_back({{"PaneName", b.pane}, {"Visible", false}});
        }
        // Antes de la 20.0 una animación vuelve a colocar los botones: se anula.
        if (!fw20)
            anims.push_back({{"FileName", "anim/RdtBase_SystemAppletPos.bflan"},
                             {"AnimJson", R"({"LittleEndian":true,"Version":150994944,"pat1":{"AnimationOrder":6,"Name":"SystemAppletPos","ChildBinding":190,"Groups":["G_System"],"Unk_StartOfFile":0,"Unk_EndOfFile":0,"Unk_EndOfHeader":"AL8AAAAAAA=="},"pai1":{"FrameSize":1,"Flags":0,"Textures":[],"Entries":[]}})"}});
    }

    // ─ Esquinas (y el cursor con la misma forma) ─
    float r_units = g.radius < 0 ? -1 : g.radius / g.s;
    if (r_units >= 0) {
        for (const char* p : {"P_BtnBase", "P_IconGame", "P_Blank", "P_BtnDecideKey", "P_BtnTouch", "P_InnerCursor", "P_CardBack", "P_PresentBack"})
            card.push_back({{"PaneName", p}, {"UsdPatches", {usd("S_RoundRadius", r_units)}}});
    }
    if (r_units >= 0 || l.cursor) {
        for (const char* p : {"P_Main", "P_Grow"}) {
            json u = json::array();
            if (r_units >= 0) u.push_back(usd("S_RoundRadius", g.radius + 4));
            if (l.cursor) u.push_back(usd("S_BorderSize", g.cursor_w));
            cursor.push_back({{"PaneName", p}, {"UsdPatches", u}});
        }
    }

    // ─ Card tipo carta (vertical, estilo CardsNX): el ícono se recorta sin deformarse ─
    if (g.frame) {
        float W = g.card_w, H = g.card_h, r = r_units >= 0 ? r_units : 20;
        for (const char* p : {"P_IconGame", "P_Blank", "P_BtnDecideKey", "P_BtnTouch", "P_CardBack"})
            card.push_back({{"PaneName", p}, {"Size", vec2(W, H)}});
        for (const char* p : {"P_InnerCursor", "N_BtnFocusKey"})
            card.push_back({{"PaneName", p}, {"Size", vec2(W + 8, H + 8)}});
        card.push_back({{"PaneName", "P_EffectDecide"}, {"Size", vec2(W + 44, H + 44)}});
        card.push_back({{"PaneName", "N_Suspend"}, {"Position", vec3(0, H / 2 - 32)}});
        // Recorte: la imagen cuadrada llena el alto y se recortan los lados.
        card_mats.push_back({{"MaterialName", "P_IconGame"}, {"Transforms", {{{"Name", "White1x1^r"}, {"ScaleX", W / H}, {"ScaleY", 1}}}}});
        // Borde de la carta elegida (solo se ve con el foco).
        static const char* fill[] = {"", "FFFFFFFF", "FF1E1E1E", "90FFFFFF"}; // AABBGGRR
        card.erase(std::remove_if(card.begin(), card.end(), [](const json& p) { return p["PaneName"] == "P_BtnBase"; }), card.end());
        card.push_back(colors({{"PaneName", "P_BtnBase"},
                               {"Size", vec2(W + kFramePad * 2, H + kFramePad * 2)},
                               {"Visible", true},
                               {"UsdPatches", {usd("S_RoundRadius", r + kFramePad), {{"PropName", "C_W"}, {"PropValues", {"0", "0", "0", "0"}}, {"type", 2}}}}},
                              fill[g.frame]));
    }

    // ─ Lista: barra de color detrás del juego elegido y su nombre ─
    if (g.vertical) {
        static const char* pill[] = {"F05777D9", "50FFFFFF", "E0261E1E", "38FFFFFF"}; // terracota, blanco, negro, vidrio
        float pad = 16, H = g.card_h + pad * 2, extra = g.pill_w / g.s;
        card.erase(std::remove_if(card.begin(), card.end(), [](const json& p) { return p["PaneName"] == "P_BtnBase"; }), card.end());
        card.push_back(colors({{"PaneName", "P_BtnBase"},
                               {"Size", vec2(g.card_w + pad * 2 + extra, H)},
                               {"Position", vec3(extra / 2, 0)},
                               {"Visible", true},
                               {"UsdPatches", {usd("S_RoundRadius", r_units >= 0 ? r_units + pad : 36), {{"PropName", "C_W"}, {"PropValues", {"0", "0", "0", "0"}}, {"type", 2}}}}},
                              pill[l.shape]));
    }
    if (g.frame || g.vertical) {
        anims.push_back({{"FileName", "anim/RdtBtnIconGame_FocusKey.bflan"},
                         {"AnimJson", bflan("FocusKey", 4, "AAEAAAAAAA==", "G_BtnKey",
                                            {{"N_BtnFocusKey", "FLVC", 16, {{0, 0}, {1, 255}}}, {"P_BtnBase", "FLVC", 16, {{0, 0}, {4, 255}}}})}});
        anims.push_back({{"FileName", "anim/RdtBtnIconGame_UnfocusKey.bflan"},
                         {"AnimJson", bflan("UnfocusKey", 8, "ADUAAAAAAA==", "G_BtnKey",
                                            {{"N_BtnFocusKey", "FLVC", 16, {{0, 255}, {3, 0}}}, {"P_BtnBase", "FLVC", 16, {{0, 255}, {3, 0}}}})}});
    }

    // ─ Nombre del juego: debajo de la carta o a la derecha (lista), siempre a la misma escala ─
    auto tip_units = [&](float sc, float lift) {
        float left, cy;
        tip_screen(g, sc, lift, left, cy);
        return std::make_pair((left + kTipDX) / g.s + card_ox, -(cy + kTipDY) / g.s);
    };
    if (g.tip_custom) {
        float k = 0.8f / g.s;
        auto t = tip_units(1, 0);
        card.push_back({{"PaneName", "N_Tip"}, {"Position", vec3(t.first, t.second)}});
        card.push_back({{"PaneName", "L_Balloon"}, {"Position", vec3(0, 52 * k)}, {"Scale", vec2(k, k)}});
        balloon.push_back({{"PaneName", "P_Card"}, {"Position", vec3(9999, 9999)}, {"Visible", false}});
        balloon.push_back(colors({{"PaneName", "T_Main"}}, "FFFFFFFF"));
        balloon.push_back(colors({{"PaneName", "T_Sub"}}, "FFFFFFFF"));
    }
    if (g.names) {
        // El nombre no se esconde al pasar al siguiente juego.
        anims.push_back({{"FileName", "anim/RdtBalloon_Out.bflan"},
                         {"AnimJson", bflan("Out", 1, "AM4AAAAAAA==", "G_Root", {{"N_Root", "FLVC", 16, {{0, 255}, {6, 255}}}})}});
    }

    // ─ Al elegir un juego ─
    if (l.focus || g.tip_custom) {
        FocusAnim a = focus_anim(l.focus);
        card_groups.push_back({{"GroupName", "Lienzo_Active"}, {"Panes", {"N_Root", "N_Tip"}}});
        auto tracks = [&](const std::vector<Key>& sc, const std::vector<Key>& lift, const std::vector<Key>& rot) {
            std::vector<Track> t = {{"N_Root", "FLPA", 6, sc}, {"N_Root", "FLPA", 7, sc}};
            // Llaves del nombre en los mismos cuadros que la escala y el salto.
            std::vector<float> fr;
            for (auto& k : sc) fr.push_back(k.f);
            for (auto& k : lift) fr.push_back(k.f);
            std::sort(fr.begin(), fr.end());
            fr.erase(std::unique(fr.begin(), fr.end()), fr.end());
            std::vector<Key> tx, ty;
            for (float f : fr) {
                float s = eval_keys(sc, f), lf = lift.empty() ? 0 : eval_keys(lift, f);
                if (g.tip_custom) {
                    auto p = tip_units(s, lf);
                    tx.push_back({f, p.first});
                    ty.push_back({f, p.second});
                } else {
                    ty.push_back({f, kTipY * s + lf});
                }
            }
            if (g.tip_custom) t.push_back({"N_Tip", "FLPA", 0, tx});
            t.push_back({"N_Tip", "FLPA", 1, ty});
            if (!lift.empty()) t.push_back({"N_Root", "FLPA", g.names ? 0 : 1, mapk(lift, g.lift_k, g.names ? card_ox : 0)});
            if (!rot.empty()) t.push_back({"N_Root", "FLPA", 5, rot});
            return t;
        };
        anims.push_back({{"FileName", "anim/RdtBtnIconGame_Active.bflan"},
                         {"AnimJson", bflan("Active", 12, "ALUAAAAAAA==", "Lienzo_Active", tracks(a.scale_in, a.lift_in, a.rot_in))}});
        anims.push_back({{"FileName", "anim/RdtBtnIconGame_Inactive.bflan"},
                         {"AnimJson", bflan("Inactive", 13, "AWEBAAAAAA==", "Lienzo_Active", tracks(a.scale_out, a.lift_out, a.rot_out))}});
    }

    // ─ Al abrir el HOME ─
    if (l.enter) {
        EnterCurves c = enter_curves(l.enter);
        std::vector<Track> t;
        std::vector<std::string> panes;
        auto add = [&](const char* pane, const char* tag, int target, const std::vector<Key>& k) {
            if (k.empty()) return;
            t.push_back({pane, tag, target, k});
            if (std::find(panes.begin(), panes.end(), pane) == panes.end()) panes.push_back(pane);
        };
        float sys_y = g.btn_moved ? 0 : -186, sys_x = g.btn_moved ? 0 : 54;
        (void)sys_x;
        add("N_Root", "FLVC", 16, mapk(c.all_a, 255, 0));
        add("N_Root", "FLPA", 6, c.all_k);
        add("N_Root", "FLPA", 7, c.all_k);
        add("N_MyPage", "FLVC", 16, mapk(c.top_a, 255, 0));
        add("L_Hud", "FLVC", 16, mapk(c.hud_a, 255, 0));
        add("N_GameRoot", "FLVC", 16, mapk(c.cards_a, 255, 0));
        add("N_GameRoot", "FLPA", 0, mapk(c.cards_dx, 1, g.root_x - g.card_shift));  // en el diseño, x crece a la derecha
        add("N_GameRoot", "FLPA", 1, mapk(c.cards_dy, -1, g.root_y)); // y crece hacia arriba
        add("N_GameRoot", "FLPA", 6, mapk(c.cards_k, g.root_s, 0));
        add("N_GameRoot", "FLPA", 7, mapk(c.cards_k, g.root_s, 0));
        add("N_System", "FLVC", 16, mapk(c.btn_a, 255, 0));
        add("N_System", "FLPA", 1, mapk(c.btn_dy, -1, sys_y));
        base_groups.push_back({{"GroupName", "Lienzo_Root"}, {"Panes", panes}});
        anims.push_back({{"FileName", "anim/RdtBase_Enter.bflan"},
                         {"AnimJson", bflan("Enter", 0, "/wAAAAAAAA==", "Lienzo_Root", t)}});
    }

    json files = json::array();
    json none = json::array();
    auto file = [&](const char* name, json& patches, json& groups, json mats = json::array()) {
        if (patches.empty() && groups.empty()) return;
        json f = {{"FileName", name}, {"Patches", patches}};
        if (!groups.empty()) f["AddGroups"] = groups;
        if (!mats.empty()) f["Materials"] = mats;
        files.push_back(f);
    };
    file("blyt/RdtBase.bflyt", base, base_groups);
    file("blyt/RdtBtnIconGame.bflyt", card, card_groups, card_mats);
    file("blyt/Cursor3.bflyt", cursor, none);
    file("blyt/RdtBalloon.bflyt", balloon, none);
    json j = {{"PatchName", "Lienzo"},
              {"AuthorName", "Lienzo"},
              {"TargetName", "ResidentMenu.szs"},
              {"ID", "Lienzo:home"},
              {"HideOnlineBtn", false},
              {"TargetFirmware", fw20 ? 2000 : 1100},
              {"Files", files},
              {"Anims", anims}};
    return j.dump();
}

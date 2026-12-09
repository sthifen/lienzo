#include "mock.hpp"

#include <algorithm>
#include <cmath>

#include "ui.hpp"

using rd::Color;
using rd::hex;

void draw_wallpaper(const Part& pt, float x, float y, float w, float h, float r, bool dark) {
    if (!pt.has || !pt.tex) {
        rd::rect(x, y, w, h, r, dark ? hex(0x2D2D2D) : hex(0xEBEBEB));
        return;
    }
    if (pt.fr.fit) rd::image(pt.blur, x, y, w, h, r);
    float iw = pt.iw > 0 ? pt.iw : pt.tex.w, ih = pt.ih > 0 ? pt.ih : pt.tex.h;
    float base = pt.fr.fit ? std::min(w / iw, h / ih) : std::max(w / iw, h / ih);
    float R = pt.fr.blur > 0 ? blur_radius(pt.fr.blur, w) : 0;
    // Con desenfoque se agranda un poco para que las copias corridas no dejen bordes.
    float sc = base * pt.fr.zoom * (R > 0 && !pt.fr.fit ? 1 + 3 * R / w : 1);
    float dw = iw * sc, dh = ih * sc;
    auto draw_at = [&](float ox, float oy, float a) {
        float dx = x + w / 2 - pt.fr.cx * dw + ox, dy = y + h / 2 - pt.fr.cy * dh + oy;
        float x0 = std::max(x, dx), y0 = std::max(y, dy), x1 = std::min(x + w, dx + dw), y1 = std::min(y + h, dy + dh);
        if (x1 <= x0 || y1 <= y0) return;
        float u0 = (x0 - dx) / dw, v0 = (y0 - dy) / dh, u1 = (x1 - dx) / dw, v1 = (y1 - dy) / dh;
        rd::image_uv(pt.tex, x0, y0, x1 - x0, y1 - y0, pt.fr.fit ? std::min(r, 6.f) : r, u0, v0, u1, v1, a);
    };
    draw_at(0, 0, 1);
    if (R > 0) {
        // Promedio de copias en dos anillos: la k-ésima con alfa 1/k deja la media de todas.
        int k = 1;
        for (int ring = 1; ring <= 2; ring++) {
            int n = ring == 1 ? 6 : 12;
            float rr = R * (ring == 1 ? 0.6f : 1.25f);
            for (int i = 0; i < n; i++) {
                float ang = (i + 0.5f * ring) * 6.2831853f / n;
                draw_at(cosf(ang) * rr, sinf(ang) * rr, 1.0f / ++k);
            }
        }
    }
}

namespace {
struct Pal {
    Color panel, panel2, text, sub, line, btn;
};
Pal pal(bool dark) {
    if (dark) return {hex(0x2D2D2D, 0.92f), hex(0x3A3A3A, 0.95f), hex(0xFFFFFF), hex(0xBDBDBD), hex(0xFFFFFF, 0.5f), hex(0x4A4A4A)};
    return {hex(0xFFFFFF, 0.92f), hex(0xF4F4F4, 0.95f), hex(0x2D2D2D), hex(0x707070), hex(0x2D2D2D, 0.55f), hex(0xFFFFFF)};
}
const Color kCursor = hex(0x22D3EE);

// Colores de relleno para las "portadas" genéricas.
Color tile_color(int i) {
    static const uint32_t c[] = {0xF472B6, 0x60A5FA, 0x34D399, 0xFBBF24, 0xA78BFA, 0xF87171, 0x2DD4BF, 0xFB923C};
    return hex(c[i % 8]);
}

void game_tile(float x, float y, float s, int i) {
    Color a = tile_color(i), b = tile_color(i + 3);
    rd::rect_grad(x, y, s, s, 4, a, rd::mix(a, b, 0.6f));
    rd::circle(x + s * 0.7f, y + s * 0.35f, s * 0.16f, hex(0xFFFFFF, 0.35f));
    rd::rect(x + s * 0.12f, y + s * 0.72f, s * 0.5f, s * 0.08f, s * 0.04f, hex(0xFFFFFF, 0.55f));
}

void status_bar(const Pal& P) {
    rd::text("12:30", 1104, 38, 26, P.text, rd::Right);
    // wifi
    for (int i = 0; i < 3; i++) rd::rect(1122 + i * 9, 58 - i * 7, 6, 8 + i * 7, 2, P.text);
    // batería
    rd::stroke(1160, 44, 52, 26, 6, 2.5f, P.text);
    rd::rect(1165, 49, 34, 16, 3, P.text);
    rd::rect(1213, 51, 4, 12, 2, P.text);
}

void users_row(float x, float y, int n) {
    for (int i = 0; i < n; i++) {
        float cx = x + i * 72;
        rd::circle(cx, y, 28, hex(0xFFFFFF));
        rd::circle(cx, y, 24, tile_color(i * 2 + 1));
        ui::icon(UG_USER, cx, y + 2, 30, hex(0xFFFFFF, 0.9f), true);
    }
}

void bottom_bar(const Pal& P, const char* a_label) {
    rd::rect(30, 640, 1220, 1.5f, 0, P.line);
    float x = 1210;
    float w = rd::text(a_label, x, 662, 22, P.text, rd::Right);
    rd::circle(x - w - 22, 676, 15, P.text);
    rd::text("A", x - w - 22, 663, 18, P.panel, rd::Center, 0, true);
}

} // namespace

// Colores aproximados con que el HOME pinta cada botón redondo.
Color stock_icon_color(int slot, bool dark) {
    switch (slot) {
        case 0: return hex(0x2E9BF0);  // álbum
        case 1: return hex(0xF0503C);  // noticias
        case 2: return hex(0xF5821F);  // tienda
        case 6: return hex(0xE60012);  // en línea
        case 8: return hex(0x37B45A);  // compartir
        default: return dark ? hex(0xE6E6E6) : hex(0x5A5A5A);
    }
}

namespace {
// Botones redondos del HOME, cada uno donde lo pone el diseño.
void applet_buttons(Project& p, const Pal& P, bool dark, bool highlight, const HomeGeo& g) {
    p.ensure_icons();
    float k = g.btn_s, r = 38 * k;
    int i = 0;
    for (const BtnPos& b : g.btns) {
        if (!b.visible) continue;
        float cx = b.x, y = b.y;
        rd::shadow(cx - r, y - r, r * 2, r * 2, r, 8 * k, hex(0x000000, 0.18f), 3 * k);
        rd::circle(cx, y, r, P.btn);
        // El HOME usa solo la forma del ícono y lo pinta con el color del sistema de cada botón.
        Color tint = stock_icon_color(b.slot, dark);
        if (p.icon_style != IS_ORIGINAL && p.icon_tex[b.slot]) {
            float w = 60 * k, h = 52.5f * k;
            rd::mask(p.icon_tex[b.slot], cx - w / 2, y - h / 2, w, h, tint);
        } else {
            ui::icon(b.slot, cx, y, 46 * k, tint);
        }
        if (highlight) rd::ring(cx, y, r + 6, 3, rd::alpha(kCursor, 0.5f + 0.5f * sinf(ui::g_time * 4 + i * 0.4f)));
        i++;
    }
}

// Card de juego con las esquinas del diseño.
// Card de juego de w x h (si es más alta, es la imagen cuadrada recortada a los lados).
void game_card(float cx, float cy, float w, float h, float radius, int i) {
    float x = cx - w / 2, y = cy - h / 2, size = h;
    Color a = tile_color(i), b = tile_color(i + 3);
    rd::shadow(x, y, w, h, radius, size * 0.05f, hex(0x000000, 0.25f), size * 0.02f);
    rd::rect_grad(x, y, w, h, radius, a, rd::mix(a, b, 0.6f));
    float d = std::min(size * 0.16f, w * 0.3f);
    rd::circle(cx + std::min(size * 0.2f, w / 2 - d - 4), cy - size * 0.15f, d, hex(0xFFFFFF, 0.35f));
    rd::rect(x + w * 0.12f, y + h * 0.72f, w * 0.5f, size * 0.08f, size * 0.04f, hex(0xFFFFFF, 0.55f));
}
void game_card(float cx, float cy, float size, float radius, int i) { game_card(cx, cy, size, size, radius, i); }

const char* const kDemoNames[] = {"Aventura en el bosque", "Kart Grand Prix", "Fiesta de minijuegos", "Isla tranquila",
                                  "Leyenda del héroe",     "Liga de calamares", "Galaxia saltarina",   "Pelea estelar",
                                  "Granja feliz",          "Ritmo y baile",    "Mazmorra pixel",      "Carrera nocturna"};

// anim < 0: imagen fija. Si no, segundos desde que empezó la demostración (se repite).
void home(Project& p, const Pal& P, bool dark, bool hl, float anim) {
    const HomeLook& L = p.home;
    HomeGeo g = home_geo(L);
    // Demostración: abrir el HOME y después mover el cursor entre los dos primeros juegos.
    float frame = 1e6f, since = 1e6f;
    int focused = 0, prev = -1;
    if (anim >= 0) {
        float enter_s = L.enter ? enter_length(L.enter) / 60.0f + 0.5f : 0;
        float cyc = enter_s + 3.6f, t = fmodf(anim, cyc);
        frame = t * 60;
        if (t > enter_s) {
            float ft = t - enter_s;
            int step = (int)(ft / 1.2f);
            focused = step % 2;
            prev = step > 0 ? 1 - focused : -1;
            since = (ft - step * 1.2f) * 60;
        }
    }
    EnterState es = enter_state(L, frame);
    FocusAnim fa = focus_anim(L.focus);

    rd::push(0, 0, es.all_k, es.all_a, 640, 360);
    rd::push(0, 0, 1, es.top_a);
    users_row(80, 62, 3);
    rd::pop();
    rd::push(0, 0, 1, es.hud_a);
    status_bar(P);
    rd::pop();

    // Juegos (con su desplazamiento/zoom de entrada alrededor de N_GameRoot)
    rd::push(es.cards_dx, es.cards_dy, es.cards_k, es.cards_a, 640 + g.root_x, 360 - g.root_y);
    float cw = g.card_w * g.s, ch = g.card_h * g.s, rad = g.radius < 0 ? 6 * g.s : g.radius;
    auto curve = [&](int i, const std::vector<Key>& in, const std::vector<Key>& out, float def) {
        if (i == focused && !in.empty()) return eval_keys(in, since);
        if (i == prev && !out.empty()) return eval_keys(out, since);
        return def;
    };
    Color name_c = hex(0xFFFFFF);
    auto name = [&](int i, float cx, float cy, float sc, float lift, Color col) {
        float left, ty;
        tip_screen(g, sc, lift, left, ty);
        float ts = 22;
        float maxw = g.names ? g.pill_w - 30 : 1280 - (cx + left) - 20;
        rd::text(kDemoNames[i], cx + left, cy + ty - ts * 0.6f, ts, col, rd::Left, maxw);
    };
    for (int i = 11; i >= 0; i--) {
        const CardPos& c = g.cards[i];
        if (c.cx - cw > 1280 || c.cy - ch > 720 || i == focused) continue; // la elegida va encima
        float sc = curve(i, fa.scale_in, fa.scale_out, 1);
        float lift = curve(i, fa.lift_in, fa.lift_out, 0) * g.lift_k * g.s;
        game_card(c.cx + (g.names ? lift : 0), c.cy - (g.names ? 0 : lift), cw * sc, ch * sc, rad * sc, i);
        if (g.names) name(i, c.cx, c.cy, sc, lift, name_c);
    }
    // "Todos los programas"
    if (g.more.cx < 1300 && g.more.cy < 760) {
        float mr = (g.grid ? 70 * g.more_s : 50 * g.s);
        rd::circle(g.more.cx, g.more.cy, mr, P.btn);
        ui::icon(UG_GRID, g.more.cx, g.more.cy, mr, P.sub);
    }
    {
        const CardPos& c = g.cards[focused];
        float sc = curve(focused, fa.scale_in, fa.scale_out, 1);
        float lift = curve(focused, fa.lift_in, fa.lift_out, 0);
        float up = lift * g.lift_k * g.s;
        float cx = c.cx + (g.names ? up : 0), cy = c.cy - (g.names ? 0 : up);
        float w = cw * sc, h = ch * sc;
        float m = 6 * g.s * sc + g.cursor_w / 2;
        if (g.vertical) {
            // Barra de la lista detrás del juego y su nombre
            static const uint32_t pill[] = {0xD97757, 0xFFFFFF, 0x1E1E26, 0xFFFFFF};
            static const float pa[] = {0.94f, 0.31f, 0.88f, 0.22f};
            float pad = 16 * g.s * sc, ph = h + pad * 2;
            float px = cx - w / 2 - pad, pw = w + pad * 2 + g.pill_w * sc;
            float pr = g.radius < 0 ? 36 * g.s * sc : g.radius * sc + pad;
            rd::shadow(px, cy - ph / 2, pw, ph, pr, 16, hex(0x000000, 0.25f), 4);
            rd::rect(px, cy - ph / 2, pw, ph, pr, hex(pill[L.shape], pa[L.shape]));
        }
        if (g.frame) {
            // Borde de la carta elegida, como CardsNX
            static const uint32_t fill[] = {0, 0xFFFFFF, 0x1E1E1E, 0xFFFFFF};
            float pad = 10 * g.s * sc;
            rd::shadow(cx - w / 2 - pad, cy - h / 2 - pad, w + pad * 2, h + pad * 2, rad * sc + pad, 18 * g.s, hex(0x000000, 0.35f), 6 * g.s);
            rd::rect(cx - w / 2 - pad, cy - h / 2 - pad, w + pad * 2, h + pad * 2, rad * sc + pad,
                     hex(fill[g.frame], g.frame == 3 ? 0.56f : 1));
            m += pad;
        }
        game_card(cx, cy, w, h, rad * sc, focused);
        rd::stroke(cx - w / 2 - m, cy - h / 2 - m, w + m * 2, h + m * 2, (g.radius < 0 ? 9 : g.radius * sc + 4) + (g.frame ? 10 * g.s : 0),
                   g.cursor_w, kCursor);
        if (g.tip_custom) {
            name(focused, c.cx, c.cy, sc, lift, name_c);
        } else {
            float ts = 24 * std::max(0.8f, g.s);
            rd::text("Tu juego favorito", cx - w / 2 + 4, cy - h / 2 - m - ts * 1.4f, ts, kCursor);
        }
    }
    rd::pop();

    rd::push(0, es.btn_dy, 1, es.btn_a);
    applet_buttons(p, P, dark, hl, g);
    rd::pop();
    bottom_bar(P, "Iniciar");
    rd::pop();
}

void lock(Project& p, const Pal& P, bool dark) {
    (void)P;
    rd::text("12:30", 640, 150, 120, hex(0xFFFFFF), rd::Center);
    rd::text("lunes, 7 de diciembre", 640, 300, 28, hex(0xFFFFFF, 0.9f), rd::Center);
    p.ensure_icons();
    float cx = 640, cy = 500;
    rd::shadow(cx - 84, cy - 84, 168, 168, 84, 16, hex(0x000000, 0.25f), 4);
    rd::circle(cx, cy, 84, dark ? hex(0x3A3A3A, 0.9f) : hex(0xFFFFFF, 0.9f));
    if (p.icon_style != IS_ORIGINAL && p.icon_tex[9]) rd::image(p.icon_tex[9], cx - 64, cy - 58, 128, 117, 0, 1, false);
    else ui::icon(UG_HOME, cx, cy, 96, dark ? hex(0xFFFFFF) : hex(0x5A5A5A));
    rd::text("Pulsa el mismo botón tres veces", 640, 620, 24, hex(0xFFFFFF, 0.95f), rd::Center);
}

void apps(const Pal& P) {
    rd::text("Todos los programas", 70, 36, 30, P.text);
    status_bar(P);
    rd::rect(30, 96, 1220, 1.5f, 0, P.line);
    for (int i = 0; i < 12; i++) {
        float x = 70 + (i % 6) * 196, y = 128 + (i / 6) * 230;
        game_tile(x, y, 176, i + 2);
        rd::rect(x, y + 188, 130, 12, 6, rd::alpha(P.sub, 0.6f));
    }
    rd::stroke(70 - 6, 128 - 6, 188, 188, 8, 5, kCursor);
    bottom_bar(P, "Iniciar");
}

void settings(const Pal& P) {
    rd::rect(0, 0, 420, 720, 0, P.panel);
    rd::text("Configuración de la consola", 50, 36, 26, P.text);
    static const char* items[] = {"Brillo", "Bloqueo parental", "Internet", "Gestión de datos", "Usuarios",
                                  "Mandos y sensores", "Temas", "Consola"};
    for (int i = 0; i < 8; i++) {
        float y = 110 + i * 62;
        if (i == 6) {
            rd::rect(30, y - 6, 370, 54, 4, P.panel2);
            rd::stroke(30 - 4, y - 10, 378, 62, 6, 4, kCursor);
        }
        rd::text(items[i], 60, y + 6, 22, i == 6 ? kCursor : P.text);
    }
    for (int i = 0; i < 4; i++) {
        float y = 120 + i * 100;
        rd::rect(470, y, 760, 80, 4, P.panel);
        rd::rect(500, y + 28, 260, 16, 8, rd::alpha(P.sub, 0.6f));
        rd::rect(1150, y + 24, 54, 32, 16, i % 2 ? kCursor : rd::alpha(P.sub, 0.5f));
    }
    bottom_bar(P, "Aceptar");
}

void user_page(const Pal& P) {
    rd::rect(0, 0, 1280, 250, 0, P.panel);
    rd::circle(150, 140, 72, tile_color(1));
    ui::icon(UG_USER, 150, 146, 80, hex(0xFFFFFF, 0.9f), true);
    rd::text("Tu nombre", 250, 98, 40, P.text);
    rd::text("Amigos · Actividad · Ajustes", 252, 160, 22, P.sub);
    for (int i = 0; i < 5; i++) {
        float x = 70 + i * 236, y = 300;
        rd::rect(x, y, 216, 260, 6, P.panel);
        rd::circle(x + 108, y + 100, 56, tile_color(i + 3));
        ui::icon(UG_USER, x + 108, y + 104, 64, hex(0xFFFFFF, 0.85f), true);
        rd::rect(x + 40, y + 196, 136, 14, 7, rd::alpha(P.sub, 0.6f));
    }
    bottom_bar(P, "Aceptar");
}

void news(const Pal& P) {
    rd::rect(0, 0, 330, 720, 0, P.panel);
    rd::text("Noticias", 50, 36, 30, P.text);
    for (int i = 0; i < 6; i++) {
        float y = 110 + i * 76;
        rd::circle(80, y + 26, 24, tile_color(i));
        rd::rect(120, y + 18, 160, 14, 7, rd::alpha(P.sub, 0.6f));
    }
    for (int i = 0; i < 3; i++) {
        float y = 60 + i * 200;
        rd::rect(380, y, 840, 180, 6, P.panel);
        rd::rect_grad(380, y, 300, 180, 6, tile_color(i + 1), tile_color(i + 4));
        rd::rect(710, y + 40, 420, 18, 9, rd::alpha(P.sub, 0.7f));
        rd::rect(710, y + 80, 320, 14, 7, rd::alpha(P.sub, 0.45f));
    }
    bottom_bar(P, "Leer");
}

void psl(const Pal& P) {
    rd::rect(0, 0, 1280, 720, 0, hex(0x000000, 0.35f));
    rd::shadow(240, 190, 800, 340, 10, 20, hex(0x000000, 0.3f), 6);
    rd::rect(240, 190, 800, 340, 10, P.panel);
    rd::text("¿Quién va a jugar?", 640, 222, 30, P.text, rd::Center);
    for (int i = 0; i < 4; i++) {
        float cx = 370 + i * 135;
        rd::circle(cx, 360, 52, tile_color(i * 2));
        ui::icon(UG_USER, cx, 365, 62, hex(0xFFFFFF, 0.9f), true);
        if (i == 0) rd::ring(cx, 360, 60, 5, kCursor);
    }
    rd::circle(910, 360, 52, P.panel2);
    ui::icon(UG_PLUS, 910, 360, 40, P.sub);
    rd::rect(330, 450, 600, 1.5f, 0, P.line);
    rd::text("Aceptar", 640, 474, 24, kCursor, rd::Center);
}
} // namespace

void draw_part_preview(int part, Project& p, float x, float y, float w, float h, float r, bool dark, bool hl, float anim) {
    draw_wallpaper(p.parts[part], x, y, w, h, r, dark);
    Pal P = pal(dark);
    float k = w / 1280.0f;
    rd::clip_push(x, y, w, h);
    rd::push(x, y, k);
    switch (part) {
        case 0: home(p, P, dark, hl, anim); break;
        case 1: lock(p, P, dark); break;
        case 2: apps(P); break;
        case 3: settings(P); break;
        case 4: user_page(P); break;
        case 5: news(P); break;
        case 6: psl(P); break;
    }
    rd::pop();
    rd::clip_pop();
}


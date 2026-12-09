#pragma once
// Aspecto del Menú HOME de Nintendo (cards, botones, cursor, animaciones).
// De aquí salen la vista previa y el diseño (layout.json) que se instala: así coinciden.
#include <string>
#include <vector>

struct HomeLook {
    int size = 1;     // kSizeNames (solo en la fila)
    int corners = 0;  // kCornerNames
    int row = 0;      // kRowNames (solo en la fila)
    int cursor = 0;   // kCursorNames
    int shape = 0;    // kShapeNames
    int arrange = 0;  // kArrangeNames
    int btn_pos = 0;  // kBtnPosNames
    int btn_size = 0; // kBtnSizeNames
    int online = 0;   // 0 todos, 1 esenciales (Álbum, Mandos, Configuración, Apagar)
    int focus = 0;    // kFocusNames
    int enter = 0;    // kEnterNames
    bool is_default() const;
    bool operator==(const HomeLook&) const = default;
};

constexpr int kSizes = 4, kCorners = 5, kRows = 3, kCursors = 3, kShapes = 4, kArranges = 5, kBtnPos = 6,
              kBtnSizes = 2, kOnline = 2, kFocus = 7, kEnter = 8, kPresets = 12;
extern const char* const kSizeNames[];
extern const char* const kCornerNames[];
extern const char* const kRowNames[];
extern const char* const kCursorNames[];
extern const char* const kShapeNames[];
extern const char* const kArrangeNames[];
extern const char* const kBtnPosNames[];
extern const char* const kBtnSizeNames[];
extern const char* const kOnlineNames[];
extern const char* const kFocusNames[];
extern const char* const kEnterNames[];
extern const char* const kPresetNames[];
HomeLook home_preset(int i);
int home_preset_of(const HomeLook& l); // -1 = personalizado

// Geometría calculada, en píxeles de pantalla (1280x720).
struct CardPos {
    float cx, cy;
};
struct BtnPos {
    const char* pane; // panel del HOME (L_Btn…)
    int slot;         // ícono (kIconSlots)
    float x, y;
    bool visible;
};
struct HomeGeo {
    float s;            // tamaño de card = 256 · s
    float radius;       // radio de las esquinas en px de pantalla (<0 = original)
    float cursor_w;     // grosor del cursor
    bool grid;          // cuadrícula fija (sin desplazamiento)
    float root_x, root_y, root_s; // N_GameRoot (coordenadas del diseño)
    std::vector<CardPos> cards;   // 12 juegos
    CardPos more;                 // botón "Todos los programas"
    float more_s;
    std::vector<BtnPos> btns;     // botones redondos
    float btn_s;
    bool btn_moved;     // los botones no están en su lugar original
    int frame;          // 0 cuadrada; 1 carta, 2 carta oscura, 3 carta vidrio (alta, estilo CardsNX)
    float card_w, card_h; // tamaño de la card en unidades (256 = cuadrada)
    float lift_k;       // multiplica el salto de "al elegir" (cards chicas saltan más)
    bool names;         // lista: nombre a la derecha de cada juego, siempre visible
    bool tip_custom;    // el nombre va debajo (carta) o a la derecha (lista)
    bool vertical;      // lista: la fila del HOME girada, baja hacia abajo y se desplaza
    float card_k;       // escala de cada card dentro de la fila (lista: deja aire entre filas)
    float card_shift;   // lista: px de pantalla (x) que se mueven de N_GameRoot a cada card (el HOME no ve el giro)
    float pill_w;       // lista: ancho de la barra del juego elegido (px de pantalla, a la derecha del ícono)
};
HomeGeo home_geo(const HomeLook& l);
// Dónde queda el nombre del juego respecto al centro de la card (px de pantalla, y hacia abajo):
// borde izquierdo del texto y centro vertical. sc = escala de la card, lift = salto en unidades.
void tip_screen(const HomeGeo& g, float sc, float lift, float& left, float& cy);

// Curvas de las animaciones (cuadros a 60 por segundo), compartidas con la vista previa.
struct Key {
    float f, v;
};
float eval_keys(const std::vector<Key>& k, float frame);
struct FocusAnim {
    std::vector<Key> scale_in, scale_out, lift_in, lift_out, rot_in, rot_out;
};
FocusAnim focus_anim(int preset);
// Valores al abrir el HOME en el cuadro f.
struct EnterState {
    float top_a = 1, hud_a = 1;
    float cards_a = 1, cards_dx = 0, cards_dy = 0, cards_k = 1;
    float btn_a = 1, btn_dy = 0;
    float all_a = 1, all_k = 1;
};
EnterState enter_state(const HomeLook& l, float frame);
float enter_length(int preset); // en cuadros

// Diseño para NXThemes (layout.json). Vacío si no cambia nada. fw = versión mayor del sistema.
std::string build_home_layout(const HomeLook& l, int fw);

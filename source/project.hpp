#pragma once
// Un "proyecto" es un tema completo: fondo e íconos para varias partes del menú.
#include <memory>
#include <string>
#include <vector>

#include "homelook.hpp"
#include "icons.hpp"
#include "img.hpp"
#include "render.hpp"
#include "theme.hpp"

constexpr int kParts = 7; // mismo orden que kTargets

struct Part {
    bool has = false;
    Framing fr;
    int iw = 0, ih = 0;  // tamaño de la imagen guardada
    rd::Tex tex, blur;   // vista previa (GPU)
    unsigned version = 0;
};

// Otro HOME (CardsNX…) instalado como exefs de qlaunch: tapa al de Nintendo y su tema.
bool alt_home_active();
bool disable_alt_home(); // efecto al reiniciar

struct Project {
    std::string id, name, author;
    Part parts[kParts];
    int icon_style = IS_ORIGINAL, icon_color = 0;
    rd::Tex icon_tex[16];
    int built_style = -1, built_color = -1;
    HomeLook home; // cards, botones y animaciones del Menú HOME

    std::string dir() const { return "sdmc:/lienzo/proyectos/" + id + "/"; }
    std::string source_path(int part) const;
    int configured() const;
    void free_gpu();
    void ensure_icons(); // regenera las texturas de vista previa de los íconos
    bool part_used(int part) const; // tiene algo que instalar (fondo, diseño o íconos)
};

// Imágenes ya decodificadas (en un hilo) listas para subir a la GPU (en el hilo principal).
struct PartPixels {
    Image preview, blur;
};
void make_part_pixels(const Image& src, PartPixels& out);
void upload_part(Part& p, PartPixels& px);

struct ProjectInfo {
    std::string id, name;
    int parts = 0;
    Image thumb; // miniatura (se sube luego)
    rd::Tex tex;
};

std::vector<ProjectInfo> list_projects();             // lee json + miniaturas (en hilo)
std::shared_ptr<Project> new_project();
bool load_project_json(const std::string& id, Project& p); // sin imágenes
bool save_project(Project& p);                             // json + miniatura
void delete_project(const std::string& id);
// Guarda la imagen elegida para una parte (reducida) en el proyecto. Devuelve la imagen guardada.
bool store_part_image(const Project& p, int part, const Image& src, Image& stored, std::string& err);
void remove_part_image(Project& p, int part);

// Crea los .nxtheme en /themes/Lienzo/<nombre>/ (copia del tema) y devuelve sus rutas y partes.
// fw = versión mayor del sistema (el diseño del HOME depende de ella).
bool export_project(const Project& p, int fw, std::vector<std::string>& paths, std::vector<int>& parts,
                    std::string& err);
std::vector<uint8_t> read_file_bytes(const std::string& path);

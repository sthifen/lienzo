#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ThemeTarget {
    const char* id;    // valor de "Target" en info.json
    const char* label; // nombre que ve el usuario
    const char* hint;
};

extern const ThemeTarget kTargets[];
extern const int kTargetCount;

// Guarda un .nxtheme (zip sin compresión con info.json + image.jpg) en sdmc:/themes/.
// Devuelve la ruta final en out_path.
bool save_nxtheme(const std::string& name, const std::string& author, const char* target,
                  const std::vector<uint8_t>& jpg, std::string& out_path, std::string& err);

// Escribe un .nxtheme en `path` con image.jpg y archivos extra (p. ej. íconos .png).
using FileList = std::vector<std::pair<std::string, std::vector<uint8_t>>>;
bool write_nxtheme(const std::string& path, const std::string& name, const std::string& author, const char* target,
                   const std::vector<uint8_t>& jpg, const FileList& extra, std::string& err);

bool write_file(const std::string& path, const std::vector<uint8_t>& data);
void make_dirs(const std::string& path); // crea toda la ruta (sin el último elemento si no termina en '/')
std::string safe_filename(const std::string& s);

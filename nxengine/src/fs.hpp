#pragma once
// Puente mínimo para Lienzo: las funciones de archivos que usa el motor de NXThemes.
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include "SwitchThemesCommon/MyTypes.h"

namespace fs {
namespace path {
inline std::string& ToUnixSeparators(std::string& str) {
    for (auto& c : str)
        if (c == '\\') c = '/';
    return str;
}
} // namespace path

inline std::vector<u8> OpenFile(const std::string& name) {
    FILE* f = fopen(name.c_str(), "rb");
    if (!f) throw std::runtime_error("No se pudo abrir " + name);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<u8> d(n > 0 ? n : 0);
    if (n > 0 && fread(d.data(), 1, n, f) != (size_t)n) { fclose(f); throw std::runtime_error("Error al leer " + name); }
    fclose(f);
    return d;
}

inline std::string GetFileName(const std::string& path) {
    auto i = path.find_last_of("/\\");
    return i == std::string::npos ? path : path.substr(i + 1);
}
} // namespace fs

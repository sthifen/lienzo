#pragma once
#ifdef __SWITCH__
#include <switch.h>
#else
#include <cstdint>
struct CapsAlbumFileId { uint64_t application_id; };
#endif

#include <cstdint>
#include <string>
#include <vector>

struct AlbumShot {
    bool caps = false;     // true: se lee con el servicio del álbum; false: archivo en la SD
    CapsAlbumFileId id{};
    std::string path;      // si caps == false
    std::string label;     // fecha legible
    uint64_t sort_key = 0;
};

// Lista las capturas (más recientes primero). Usa el servicio del álbum y si no se puede, la carpeta de la SD.
std::vector<AlbumShot> album_list(std::string& note);
bool album_load(const AlbumShot& s, bool thumbnail, std::vector<uint8_t>& out);
void album_exit();

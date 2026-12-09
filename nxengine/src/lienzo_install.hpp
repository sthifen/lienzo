#pragma once
// Instalador de temas de Lienzo, basado en el motor de NXThemes Installer (exelix11, GPLv2).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nxi {
// Lee la versión del sistema. Llamar una vez antes de instalar.
bool init(std::string& err);
// Versión mayor del sistema (después de init).
int firmware_major();
// Mensajes de progreso ("Extrayendo el menú…").
void set_status(std::function<void(const std::string&)> fn);

struct InstallResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
};

// Instala un .nxtheme (zip en memoria) igual que NXThemes Installer.
InstallResult install(const std::vector<uint8_t>& nxtheme);
// Quita lo instalado para una parte (vuelve al original). part: home, lock, apps, set, news, user, psl.
void uninstall_part(const std::string& part);
// Parches del sistema para que la pantalla de bloqueo personalizada no se cuelgue (firmware 9+).
bool ensure_lock_patches(std::string& err);
} // namespace nxi

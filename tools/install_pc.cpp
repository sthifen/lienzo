// Instalador simulado para las pruebas en la PC (el real necesita la consola).
#include <cstdio>
#include <thread>

#include "lienzo_install.hpp"

namespace nxi {
static std::function<void(const std::string&)> g_fn;
bool init(std::string&) { return true; }
int firmware_major() { return 20; }
void set_status(std::function<void(const std::string&)> fn) { g_fn = std::move(fn); }
InstallResult install(const std::vector<uint8_t>& d) {
    if (g_fn) g_fn("Instalando (simulado)…");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    printf("[pc] instalar tema de %zu bytes\n", d.size());
    InstallResult r;
    r.ok = !d.empty();
    if (!r.ok) r.error = "vacío";
    return r;
}
void uninstall_part(const std::string& part) { printf("[pc] quitar %s\n", part.c_str()); }
bool ensure_lock_patches(std::string&) { return true; }
} // namespace nxi

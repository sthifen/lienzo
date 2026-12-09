#pragma once
#include <string>
#include <vector>

// Pequeño servidor web para mandar imágenes desde el navegador del celular o la PC.
namespace server {
constexpr int kPort = 8080;
bool start(std::string& err);
void stop();
bool running();
// Rutas de las imágenes recibidas desde la última llamada (y las vacía).
std::vector<std::string> take_received();
} // namespace server

#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

void net_init();
void net_exit();

struct HttpResult {
    bool ok = false;
    long status = 0;
    std::string content_type;
    std::string final_url;
    std::vector<uint8_t> body;
    std::string error;
};

// GET sencillo. cancel puede apuntar a una bandera para abortar.
HttpResult http_get(const std::string& url, const std::atomic<bool>* cancel = nullptr, long timeout_s = 30);

HttpResult http_post_json(const std::string& url, const std::string& body, const std::atomic<bool>* cancel = nullptr,
                          long timeout_s = 30);

// Resuelve un enlace (pin de Pinterest, página con og:image o imagen directa) y baja la imagen.
bool fetch_image_from_link(std::string link, std::vector<uint8_t>& out, std::string& out_name, std::string& err);

struct WallItem {
    std::string id;
    std::string full_url;
    std::string thumb_url;
    std::string resolution;
};

// Búsqueda en la API pública de Wallhaven (solo contenido apto para todo público).
bool wallhaven_search(const std::string& query, int page, bool only_16x9, std::vector<WallItem>& out,
                      int& last_page, std::string& err);

// Dirección IP local de la consola ("" si no hay red).
std::string local_ip();


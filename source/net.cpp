#include "net.hpp"

#include <arpa/inet.h>
#ifdef __SWITCH__
#include <curl/curl.h>
#include <switch.h>
#else
#include <cstdio>
#endif

#include <algorithm>
#include <cctype>
#include <cstring>

#include "json.hpp"

static const char* kUserAgent =
    "Mozilla/5.0 (Nintendo Switch; Lienzo/1.0) AppleWebKit/606.4 (KHTML, like Gecko) NF/6.0.1.15.4 NintendoBrowser/5.1.0.20393";

#ifdef __SWITCH__
void net_init() {
    socketInitializeDefault();
    nifmInitialize(NifmServiceType_User);
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

void net_exit() {
    curl_global_cleanup();
    nifmExit();
    socketExit();
}

std::string local_ip() {
    u32 ip = 0;
    if (R_FAILED(nifmGetCurrentIpAddress(&ip)) || ip == 0) return "";
    struct in_addr a;
    a.s_addr = ip;
    return inet_ntoa(a);
}

static size_t write_body(char* p, size_t s, size_t n, void* ud) {
    auto* v = (std::vector<uint8_t>*)ud;
    v->insert(v->end(), (uint8_t*)p, (uint8_t*)p + s * n);
    if (v->size() > 48u * 1024 * 1024) return 0; // límite de seguridad
    return s * n;
}

static int progress_cb(void* ud, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* c = (const std::atomic<bool>*)ud;
    return (c && c->load()) ? 1 : 0;
}

static HttpResult http_req(const std::string& url, const std::string* post, const std::atomic<bool>* cancel,
                           long timeout_s) {
    HttpResult r;
    CURL* c = curl_easy_init();
    if (!c) { r.error = "No se pudo iniciar la conexión."; return r; }
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    struct curl_slist* hdr = nullptr;
    if (post) {
        hdr = curl_slist_append(hdr, "Content-Type: application/json");
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, post->c_str());
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)post->size());
    }
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(c, CURLOPT_CAINFO, "romfs:/cacert.pem");
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, timeout_s);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, (void*)cancel);
    CURLcode rc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &r.status);
    char* ct = nullptr;
    curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &ct);
    if (ct) r.content_type = ct;
    char* eu = nullptr;
    curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &eu);
    if (eu) r.final_url = eu;
    curl_easy_cleanup(c);
    if (hdr) curl_slist_free_all(hdr);
    if (rc == CURLE_ABORTED_BY_CALLBACK) { r.error = "Cancelado."; return r; }
    if (rc != CURLE_OK) {
        r.error = std::string("Error de conexión: ") + curl_easy_strerror(rc);
        return r;
    }
    if (r.status >= 400) {
        r.error = "El servidor respondió con el error " + std::to_string(r.status) + ".";
        return r;
    }
    r.ok = true;
    return r;
}
HttpResult http_get(const std::string& url, const std::atomic<bool>* cancel, long timeout_s) {
    return http_req(url, nullptr, cancel, timeout_s);
}
HttpResult http_post_json(const std::string& url, const std::string& body, const std::atomic<bool>* cancel,
                          long timeout_s) {
    return http_req(url, &body, cancel, timeout_s);
}

#else
// PC: se usa el programa curl del sistema (solo para pruebas).
void net_init() {}
void net_exit() {}
std::string local_ip() { return "192.168.1.50"; }
static HttpResult http_req(const std::string& url, const std::string* post, long timeout_s) {
    HttpResult r;
    std::string extra;
    if (post) {
        FILE* t = fopen("/tmp/lienzo_post.json", "wb");
        if (t) { fwrite(post->data(), 1, post->size(), t); fclose(t); }
        extra = " -X POST -H 'Content-Type: application/json' --data-binary @/tmp/lienzo_post.json";
    }
    std::string cmd = "curl -sL --max-time " + std::to_string(timeout_s) + extra + " -o - -w '\\n%{http_code} %{content_type}' '" + url + "'";
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) { r.error = "sin curl"; return r; }
    char b[65536];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) r.body.insert(r.body.end(), b, b + n);
    pclose(f);
    // Última línea: código y tipo
    auto it = std::find(r.body.rbegin(), r.body.rend(), (uint8_t)'\n');
    if (it == r.body.rend()) { r.error = "respuesta vacía"; return r; }
    size_t pos = r.body.rend() - it - 1;
    std::string tail(r.body.begin() + pos + 1, r.body.end());
    r.body.resize(pos);
    r.status = atol(tail.c_str());
    size_t sp = tail.find(' ');
    if (sp != std::string::npos) r.content_type = tail.substr(sp + 1);
    r.final_url = url;
    if (r.status >= 400 || r.status == 0) { r.error = "Error " + std::to_string(r.status); return r; }
    r.ok = true;
    return r;
}
HttpResult http_get(const std::string& url, const std::atomic<bool>*, long timeout_s) { return http_req(url, nullptr, timeout_s); }
HttpResult http_post_json(const std::string& url, const std::string& body, const std::atomic<bool>*, long timeout_s) {
    return http_req(url, &body, timeout_s);
}
#endif

static bool looks_like_image(const HttpResult& r) {
    if (r.content_type.rfind("image/", 0) == 0) return true;
    const auto& b = r.body;
    if (b.size() < 12) return false;
    if (b[0] == 0xFF && b[1] == 0xD8) return true;                        // JPG
    if (!memcmp(b.data(), "\x89PNG", 4)) return true;                     // PNG
    if (!memcmp(b.data(), "GIF8", 4)) return true;                        // GIF
    if (!memcmp(b.data(), "RIFF", 4) && !memcmp(b.data() + 8, "WEBP", 4)) return true;
    return false;
}

static std::string unescape(std::string s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s.compare(i, 6, "\\u002F") == 0) { o += '/'; i += 5; }
        else if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '/') { o += '/'; i++; }
        else if (s.compare(i, 5, "&amp;") == 0) { o += '&'; i += 4; }
        else o += s[i];
    }
    return o;
}

// Busca la mejor imagen en el HTML de una página.
static std::vector<std::string> image_candidates(const std::string& html) {
    std::vector<std::string> c;
    auto add = [&](const std::string& u) {
        if (u.empty()) return;
        std::string x = unescape(u);
        if (std::find(c.begin(), c.end(), x) == c.end()) c.push_back(x);
    };
    // Pinterest: la versión "originals" es la de mayor calidad.
    size_t p = html.find("\"orig\":{");
    if (p != std::string::npos) {
        size_t u = html.find("\"url\":\"", p);
        if (u != std::string::npos && u - p < 200) {
            u += 7;
            add(html.substr(u, html.find('"', u) - u));
        }
    }
    for (const char* key : {"property=\"og:image\"", "name=\"og:image\"", "name=\"twitter:image\""}) {
        size_t k = html.find(key);
        if (k == std::string::npos) continue;
        size_t tag0 = html.rfind('<', k), tag1 = html.find('>', k);
        if (tag0 == std::string::npos || tag1 == std::string::npos) continue;
        std::string tag = html.substr(tag0, tag1 - tag0);
        size_t v = tag.find("content=\"");
        if (v == std::string::npos) continue;
        v += 9;
        std::string url = tag.substr(v, tag.find('"', v) - v);
        // i.pinimg.com/736x/... -> i.pinimg.com/originals/...
        size_t pin = url.find("i.pinimg.com/");
        if (pin != std::string::npos) {
            size_t seg = url.find('/', pin + 13);
            if (seg != std::string::npos) add(url.substr(0, pin + 13) + "originals" + url.substr(seg));
        }
        add(url);
    }
    return c;
}

static std::string name_from_url(const std::string& url) {
    std::string s = url.substr(0, url.find_first_of("?#"));
    s = s.substr(s.find_last_of('/') + 1);
    std::string o;
    for (char ch : s)
        if (isalnum((unsigned char)ch) || ch == '-' || ch == '_' || ch == '.') o += ch;
    if (o.empty()) o = "imagen";
    if (o.size() > 60) o = o.substr(o.size() - 60);
    return o;
}

bool fetch_image_from_link(std::string link, std::vector<uint8_t>& out, std::string& out_name, std::string& err) {
    // Limpieza de lo que se escribe con el teclado.
    link.erase(std::remove_if(link.begin(), link.end(), [](char c) { return isspace((unsigned char)c); }), link.end());
    if (link.empty()) { err = "No escribiste ningún enlace."; return false; }
    if (link.find("://") == std::string::npos) link = "https://" + link;

    HttpResult r = http_get(link);
    if (!r.ok) { err = r.error; return false; }
    if (looks_like_image(r)) {
        out = std::move(r.body);
        out_name = name_from_url(r.final_url.empty() ? link : r.final_url);
        return true;
    }
    std::string html(r.body.begin(), r.body.end());
    auto cands = image_candidates(html);
    if (cands.empty()) {
        err = "No encontré ninguna imagen en esa página.";
        return false;
    }
    for (auto& u : cands) {
        HttpResult img = http_get(u);
        if (img.ok && looks_like_image(img)) {
            out = std::move(img.body);
            out_name = name_from_url(u);
            return true;
        }
    }
    err = "Encontré la página pero no pude descargar su imagen.";
    return false;
}

static std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += c;
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

bool wallhaven_search(const std::string& query, int page, bool only_16x9, std::vector<WallItem>& out,
                      int& last_page, std::string& err) {
    // purity=100: solo contenido apto (SFW). No usa clave de API.
    std::string url = "https://wallhaven.cc/api/v1/search?categories=111&purity=100&atleast=1280x720&page=" +
                      std::to_string(page);
    if (only_16x9) url += "&ratios=16x9";
    if (query.empty()) url += "&sorting=toplist&topRange=1M";
    else url += "&sorting=relevance&q=" + url_encode(query);
    HttpResult r = http_get(url);
    if (!r.ok) { err = r.error; return false; }
    auto j = nlohmann::json::parse(r.body.begin(), r.body.end(), nullptr, false);
    if (j.is_discarded() || !j.contains("data") || !j["data"].is_array()) {
        err = "Respuesta inesperada de Wallhaven.";
        return false;
    }
    out.clear();
    for (auto& it : j["data"]) {
        WallItem w;
        w.id = it.value("id", "");
        w.full_url = it.value("path", "");
        w.resolution = it.value("resolution", "");
        if (it.contains("thumbs") && it["thumbs"].is_object()) w.thumb_url = it["thumbs"].value("small", "");
        if (!w.full_url.empty() && !w.thumb_url.empty()) out.push_back(std::move(w));
    }
    last_page = 1;
    if (j.contains("meta") && j["meta"].is_object()) last_page = j["meta"].value("last_page", 1);
    return true;
}


#include "server.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <cstring>
#include <mutex>
#include <thread>

#include "theme.hpp"

namespace server {
namespace {
std::thread g_thread;
std::atomic<bool> g_run{false};
bool g_started = false;
int g_listen = -1;
std::mutex g_mtx;
std::vector<std::string> g_received;

const char* kPage = R"HTML(<!doctype html>
<html lang="es"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Lienzo · Enviar a la consola</title>
<style>
:root{color-scheme:light dark;--a:#0f766e}
body{font-family:system-ui,-apple-system,"Segoe UI",sans-serif;margin:0;min-height:100vh;background:linear-gradient(135deg,#ccfbf1,#e0e7ff 55%,#fce7f3);color:#1d1d1f}
@media (prefers-color-scheme:dark){body{background:linear-gradient(135deg,#042f2e,#1e1b4b 60%,#3b0764);color:#f5f5f7}.card{background:rgba(28,28,30,.6)!important}}
header{padding:28px 24px 8px;font-size:24px;font-weight:600}
p{margin:0 24px 16px;opacity:.75}
.card{background:rgba(255,255,255,.6);backdrop-filter:blur(24px);-webkit-backdrop-filter:blur(24px);margin:16px;border-radius:22px;padding:24px;text-align:center;box-shadow:0 12px 40px rgba(15,23,42,.15);border:1px solid rgba(255,255,255,.5)}
label{display:block;border:2px dashed var(--a);border-radius:16px;padding:40px 12px;cursor:pointer;font-size:18px}
label.drag{background:rgba(0,165,200,.12)}
input{display:none}
ul{list-style:none;padding:0;margin:16px 0 0;text-align:left}
li{padding:10px 0;border-bottom:1px solid rgba(128,128,128,.25);display:flex;justify-content:space-between;gap:12px}
.ok{color:#2bb04a}.err{color:#e2404a}
</style></head><body>
<header>Enviar imágenes a la consola</header>
<p>Elige una o varias fotos. Aparecerán en Lienzo, listas para crear tu tema.</p>
<div class="card">
<label id="drop">Toca aquí para elegir imágenes<br><small>o arrástralas a este cuadro</small>
<input id="f" type="file" accept="image/*" multiple></label>
<ul id="list"></ul></div>
<script>
const f=document.getElementById('f'),drop=document.getElementById('drop'),list=document.getElementById('list');
async function send(file){
 const li=document.createElement('li');li.innerHTML='<span></span><span>Enviando…</span>';
 li.firstChild.textContent=file.name;list.prepend(li);
 try{const r=await fetch('/subir',{method:'POST',headers:{'X-Nombre':encodeURIComponent(file.name)},body:file});
  li.lastChild.textContent=r.ok?'Recibida ✓':'Error';li.lastChild.className=r.ok?'ok':'err';}
 catch(e){li.lastChild.textContent='Error';li.lastChild.className='err';}
}
async function many(files){for(const x of files)await send(x);}
f.onchange=()=>{many([...f.files]);f.value='';};
['dragenter','dragover'].forEach(e=>drop.addEventListener(e,ev=>{ev.preventDefault();drop.classList.add('drag')}));
['dragleave','drop'].forEach(e=>drop.addEventListener(e,ev=>{ev.preventDefault();drop.classList.remove('drag')}));
drop.addEventListener('drop',ev=>many([...ev.dataTransfer.files]));
</script></body></html>)HTML";

bool send_all(int s, const void* d, size_t n) {
    const char* p = (const char*)d;
    while (n) {
        ssize_t w = send(s, p, n, 0);
        if (w <= 0) return false;
        p += w; n -= w;
    }
    return true;
}

void respond(int s, const char* status, const char* type, const std::string& body) {
    std::string h = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type +
                    "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
    send_all(s, h.data(), h.size());
    send_all(s, body.data(), body.size());
}

std::string url_decode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += s[i];
    }
    return o;
}

std::string header_value(const std::string& head, const char* name) {
    std::string lower = head;
    for (auto& c : lower) c = tolower((unsigned char)c);
    std::string key = std::string("\r\n") + name + ":";
    size_t p = lower.find(key);
    if (p == std::string::npos) return "";
    p += key.size();
    size_t e = head.find("\r\n", p);
    std::string v = head.substr(p, e - p);
    while (!v.empty() && v.front() == ' ') v.erase(0, 1);
    return v;
}

void handle(int s) {
    // Se lee la cabecera.
    std::string buf;
    char tmp[8192];
    size_t hend = std::string::npos;
    while (hend == std::string::npos && buf.size() < 32768) {
        ssize_t r = recv(s, tmp, sizeof(tmp), 0);
        if (r <= 0) return;
        buf.append(tmp, r);
        hend = buf.find("\r\n\r\n");
    }
    if (hend == std::string::npos) return;
    std::string head = buf.substr(0, hend);
    std::string body = buf.substr(hend + 4);

    if (head.rfind("GET ", 0) == 0) {
        respond(s, "200 OK", "text/html; charset=utf-8", kPage);
        return;
    }
    if (head.rfind("POST /subir", 0) != 0) {
        respond(s, "404 Not Found", "text/plain", "No encontrado");
        return;
    }
    long len = atol(header_value(head, "content-length").c_str());
    if (len <= 0 || len > 40L * 1024 * 1024) {
        respond(s, "413 Payload Too Large", "text/plain", "Archivo demasiado grande");
        return;
    }
    std::string name = safe_filename(url_decode(header_value(head, "x-nombre")));
    std::string ext = ".jpg";
    {
        std::string raw = url_decode(header_value(head, "x-nombre"));
        size_t dot = raw.find_last_of('.');
        if (dot != std::string::npos && raw.size() - dot <= 5) {
            ext = raw.substr(dot);
            for (auto& c : ext) c = tolower((unsigned char)c);
            name = safe_filename(raw.substr(0, dot));
        }
    }
    make_dirs("sdmc:/lienzo/recibidas/");
    std::string path = "sdmc:/lienzo/recibidas/" + name + ext;
    struct stat st;
    for (int i = 2; stat(path.c_str(), &st) == 0 && i < 1000; i++)
        path = "sdmc:/lienzo/recibidas/" + name + " (" + std::to_string(i) + ")" + ext;

    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { respond(s, "500 Internal Server Error", "text/plain", "No se pudo guardar"); return; }
    long got = body.size();
    fwrite(body.data(), 1, body.size(), f);
    while (got < len) {
        ssize_t r = recv(s, tmp, sizeof(tmp), 0);
        if (r <= 0) break;
        fwrite(tmp, 1, r, f);
        got += r;
    }
    fclose(f);
    if (got < len) {
        remove(path.c_str());
        respond(s, "400 Bad Request", "text/plain", "Transferencia incompleta");
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_received.push_back(path);
    }
    respond(s, "200 OK", "application/json", "{\"ok\":true}");
}

void thread_main() {
    while (g_run) {
        struct pollfd p = {g_listen, POLLIN, 0};
        if (poll(&p, 1, 200) <= 0) continue;
        int c = accept(g_listen, nullptr, nullptr);
        if (c < 0) continue;
        int fl = fcntl(c, F_GETFL, 0);
        fcntl(c, F_SETFL, fl & ~O_NONBLOCK);
        struct timeval tv = {15, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        handle(c);
        close(c);
    }
}
} // namespace

bool start(std::string& err) {
    if (g_started) return true;
    g_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen < 0) { err = "No se pudo abrir la conexión de red."; return false; }
    int one = 1;
    setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(kPort);
    a.sin_addr.s_addr = INADDR_ANY;
    if (bind(g_listen, (struct sockaddr*)&a, sizeof(a)) < 0 || listen(g_listen, 4) < 0) {
        close(g_listen);
        g_listen = -1;
        err = "No se pudo usar el puerto " + std::to_string(kPort) + ".";
        return false;
    }
    fcntl(g_listen, F_SETFL, fcntl(g_listen, F_GETFL, 0) | O_NONBLOCK);
    g_run = true;
    g_thread = std::thread(thread_main);
    g_started = true;
    return true;
}

void stop() {
    if (!g_started) return;
    g_run = false;
    if (g_thread.joinable()) g_thread.join();
    close(g_listen);
    g_listen = -1;
    g_started = false;
}

bool running() { return g_started; }

std::vector<std::string> take_received() {
    std::lock_guard<std::mutex> lk(g_mtx);
    std::vector<std::string> v;
    v.swap(g_received);
    return v;
}
} // namespace server

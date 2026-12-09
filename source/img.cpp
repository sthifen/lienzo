#include "img.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_PSD
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef LIENZO_HOST_TEST
#include <turbojpeg.h>
#endif
#include <webp/decode.h>

static bool is_webp(const std::vector<uint8_t>& d) {
    return d.size() > 12 && !memcmp(d.data(), "RIFF", 4) && !memcmp(d.data() + 8, "WEBP", 4);
}

// JPG con turbojpeg: decodifica ya reducido (1/2, 1/4, 1/8) si la foto es enorme.
static bool decode_jpeg_scaled(const std::vector<uint8_t>& data, Image& raw, int max_side) {
#ifdef LIENZO_HOST_TEST
    return false;
#else
    tjhandle tj = tjInitDecompress();
    if (!tj) return false;
    int w, h, ss, cs;
    if (tjDecompressHeader3(tj, data.data(), data.size(), &w, &h, &ss, &cs) != 0) {
        tjDestroy(tj);
        return false;
    }
    int ow = w, oh = h;
    if (max_side > 0) {
        int n = 0;
        tjscalingfactor* f = tjGetScalingFactors(&n);
        int best_side = std::max(w, h);
        for (int i = 0; i < n; i++) {
            int sw = TJSCALED(w, f[i]), sh = TJSCALED(h, f[i]);
            int side = std::max(sw, sh);
            // el más pequeño que siga siendo >= max_side (para reducir luego con calidad)
            if (side >= max_side && side < best_side) { best_side = side; ow = sw; oh = sh; }
        }
    }
    raw.w = ow; raw.h = oh;
    raw.px.resize((size_t)ow * oh * 3);
    bool ok = tjDecompress2(tj, data.data(), data.size(), raw.px.data(), ow, 0, oh, TJPF_RGB, TJFLAG_ACCURATEDCT) == 0;
    tjDestroy(tj);
    return ok;
#endif
}

bool decode_image(const std::vector<uint8_t>& data, Image& out, int max_side, std::string& err) {
    Image raw;
    bool is_jpg = data.size() > 3 && data[0] == 0xFF && data[1] == 0xD8;
    if (is_jpg && decode_jpeg_scaled(data, raw, max_side)) {
        // listo
    } else if (is_webp(data)) {
        int w = 0, h = 0;
        uint8_t* p = WebPDecodeRGB(data.data(), data.size(), &w, &h);
        if (!p) { err = "No se pudo leer la imagen WebP."; return false; }
        raw.w = w; raw.h = h;
        raw.px.assign(p, p + (size_t)w * h * 3);
        WebPFree(p);
    } else {
        int w = 0, h = 0, n = 0;
        uint8_t* p = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 3);
        if (!p) {
            err = std::string("No se pudo leer la imagen (") + stbi_failure_reason() + ").";
            return false;
        }
        raw.w = w; raw.h = h;
        raw.px.assign(p, p + (size_t)w * h * 3);
        stbi_image_free(p);
    }
    if (max_side > 0 && std::max(raw.w, raw.h) > max_side) {
        float s = (float)max_side / std::max(raw.w, raw.h);
        out = resample(raw, std::max(1, (int)lroundf(raw.w * s)), std::max(1, (int)lroundf(raw.h * s)));
    } else {
        out = std::move(raw);
    }
    return true;
}

bool decode_rgba(const std::vector<uint8_t>& data, RGBAImage& out) {
    int w = 0, h = 0, n = 0;
    uint8_t* p = nullptr;
    if (is_webp(data)) {
        p = WebPDecodeRGBA(data.data(), data.size(), &w, &h);
        if (!p) return false;
        out.px.assign(p, p + (size_t)w * h * 4);
        WebPFree(p);
    } else {
        p = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 4);
        if (!p) return false;
        out.px.assign(p, p + (size_t)w * h * 4);
        stbi_image_free(p);
    }
    out.w = w;
    out.h = h;
    return true;
}

void blend_over(Image& base, const RGBAImage& top) {
    if (base.empty() || top.w <= 0) return;
    for (int y = 0; y < base.h; y++) {
        int ty = std::min(top.h - 1, y * top.h / base.h);
        for (int x = 0; x < base.w; x++) {
            int tx = std::min(top.w - 1, x * top.w / base.w);
            const uint8_t* t = &top.px[((size_t)ty * top.w + tx) * 4];
            uint8_t* b = &base.px[((size_t)y * base.w + x) * 3];
            int a = t[3];
            for (int c = 0; c < 3; c++) b[c] = (uint8_t)((t[c] * a + b[c] * (255 - a)) / 255);
        }
    }
}

bool load_image_file(const std::string& path, Image& out, int max_side, std::string& err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { err = "No se pudo abrir el archivo."; return false; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 64 * 1024 * 1024) { fclose(f); err = "El archivo está vacío o es demasiado grande."; return false; }
    std::vector<uint8_t> d(n);
    bool ok = fread(d.data(), 1, n, f) == (size_t)n;
    fclose(f);
    if (!ok) { err = "Error al leer el archivo."; return false; }
    return decode_image(d, out, max_side, err);
}

// Muestra bilineal en coordenadas de píxel (centros en +0.5).
static inline void sample_bilinear(const Image& s, float x, float y, uint8_t* o) {
    x -= 0.5f; y -= 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    int x1 = std::clamp(x0 + 1, 0, s.w - 1), y1 = std::clamp(y0 + 1, 0, s.h - 1);
    x0 = std::clamp(x0, 0, s.w - 1); y0 = std::clamp(y0, 0, s.h - 1);
    const uint8_t* a = &s.px[((size_t)y0 * s.w + x0) * 3];
    const uint8_t* b = &s.px[((size_t)y0 * s.w + x1) * 3];
    const uint8_t* c = &s.px[((size_t)y1 * s.w + x0) * 3];
    const uint8_t* d = &s.px[((size_t)y1 * s.w + x1) * 3];
    for (int k = 0; k < 3; k++) {
        float t = a[k] + (b[k] - a[k]) * fx;
        float u = c[k] + (d[k] - c[k]) * fx;
        o[k] = (uint8_t)std::clamp(t + (u - t) * fy + 0.5f, 0.f, 255.f);
    }
}

// Mitad exacta (promedio 2x2).
static Image half(const Image& s) {
    Image o;
    o.w = std::max(1, s.w / 2); o.h = std::max(1, s.h / 2);
    o.px.resize((size_t)o.w * o.h * 3);
    for (int y = 0; y < o.h; y++) {
        int sy0 = std::min(2 * y, s.h - 1), sy1 = std::min(2 * y + 1, s.h - 1);
        for (int x = 0; x < o.w; x++) {
            int sx0 = std::min(2 * x, s.w - 1), sx1 = std::min(2 * x + 1, s.w - 1);
            for (int k = 0; k < 3; k++) {
                int v = s.px[((size_t)sy0 * s.w + sx0) * 3 + k] + s.px[((size_t)sy0 * s.w + sx1) * 3 + k] +
                        s.px[((size_t)sy1 * s.w + sx0) * 3 + k] + s.px[((size_t)sy1 * s.w + sx1) * 3 + k];
                o.px[((size_t)y * o.w + x) * 3 + k] = (uint8_t)((v + 2) / 4);
            }
        }
    }
    return o;
}

Image resample(const Image& src, int w, int h) {
    // Reduce a la mitad mientras sobre más del doble, luego bilineal: evita el aliasing.
    const Image* cur = &src;
    Image tmp;
    while (cur->w >= 2 * w && cur->h >= 2 * h && cur->w > 1 && cur->h > 1) {
        tmp = half(*cur);
        cur = &tmp;
    }
    Image o;
    o.w = w; o.h = h;
    o.px.resize((size_t)w * h * 3);
    float sx = (float)cur->w / w, sy = (float)cur->h / h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            sample_bilinear(*cur, (x + 0.5f) * sx, (y + 0.5f) * sy, &o.px[((size_t)y * w + x) * 3]);
    return o;
}

static Image box_blur(const Image& s, int r) {
    Image a = s, b = s;
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++)
                for (int k = 0; k < 3; k++) {
                    int sum = 0, n = 0;
                    for (int d = -r; d <= r; d++) {
                        int xx = std::clamp(x + d, 0, s.w - 1);
                        sum += a.px[((size_t)y * s.w + xx) * 3 + k]; n++;
                    }
                    b.px[((size_t)y * s.w + x) * 3 + k] = sum / n;
                }
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++)
                for (int k = 0; k < 3; k++) {
                    int sum = 0, n = 0;
                    for (int d = -r; d <= r; d++) {
                        int yy = std::clamp(y + d, 0, s.h - 1);
                        sum += b.px[((size_t)yy * s.w + x) * 3 + k]; n++;
                    }
                    a.px[((size_t)y * s.w + x) * 3 + k] = sum / n;
                }
    }
    return a;
}

Image blurred_cover(const Image& src, int w, int h) {
    // Recorte tipo "llenar" a una versión diminuta, se desenfoca y se vuelve a agrandar.
    const int sw = 64, sh = 36;
    float s = std::max((float)sw / src.w, (float)sh / src.h);
    Image small = resample(src, std::max(1, (int)ceilf(src.w * s)), std::max(1, (int)ceilf(src.h * s)));
    Image crop;
    crop.w = sw; crop.h = sh;
    crop.px.resize((size_t)sw * sh * 3);
    int ox = (small.w - sw) / 2, oy = (small.h - sh) / 2;
    for (int y = 0; y < sh; y++)
        memcpy(&crop.px[(size_t)y * sw * 3], &small.px[((size_t)(y + oy) * small.w + ox) * 3], sw * 3);
    crop = box_blur(crop, 4);
    for (auto& v : crop.px) v = (uint8_t)(v * 0.80f);
    Image o;
    o.w = w; o.h = h;
    o.px.resize((size_t)w * h * 3);
    float fx = (float)sw / w, fy = (float)sh / h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            sample_bilinear(crop, (x + 0.5f) * fx, (y + 0.5f) * fy, &o.px[((size_t)y * w + x) * 3]);
    return o;
}

static float base_scale(const Image& s, bool fit, float W, float H) {
    float a = W / s.w, b = H / s.h;
    return fit ? std::min(a, b) : std::max(a, b);
}

void clamp_framing(const Image& src, Framing& f) {
    f.zoom = std::clamp(f.zoom, 1.0f, 6.0f);
    float sc = base_scale(src, f.fit, 1280, 720) * f.zoom;
    float vw = 1280 / (sc * src.w), vh = 720 / (sc * src.h); // fracción visible de la imagen
    auto clamp_axis = [](float c, float v) {
        if (v >= 1.0f) return 0.5f;          // cabe entera: centrada
        return std::clamp(c, v / 2, 1.0f - v / 2);
    };
    f.cx = clamp_axis(f.cx, vw);
    f.cy = clamp_axis(f.cy, vh);
}

RectF place_image(const Image& src, const Framing& f, float W, float H) {
    float sc = base_scale(src, f.fit, 1280, 720) * f.zoom * (W / 1280.0f);
    float w = src.w * sc, h = src.h * sc;
    return { W / 2 - f.cx * w, H / 2 - f.cy * h, w, h };
}

Image compose(const Image& src, const Framing& f, int W, int H) {
    Image o = blurred_cover(src, W, H);
    RectF r = place_image(src, f, (float)W, (float)H);
    // Prefiltro: si la imagen se achica mucho, se reduce primero para no perder calidad.
    float scale = r.w / src.w;
    const Image* s = &src;
    Image tmp;
    if (scale < 0.98f) {
        tmp = resample(src, std::max(1, (int)lroundf(r.w)), std::max(1, (int)lroundf(r.h)));
        s = &tmp;
    }
    float kx = s->w / r.w, ky = s->h / r.h;
    int x0 = std::max(0, (int)floorf(r.x)), x1 = std::min(W, (int)ceilf(r.x + r.w));
    int y0 = std::max(0, (int)floorf(r.y)), y1 = std::min(H, (int)ceilf(r.y + r.h));
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            sample_bilinear(*s, (x + 0.5f - r.x) * kx, (y + 0.5f - r.y) * ky, &o.px[((size_t)y * W + x) * 3]);
    if (f.blur > 0) soften(o, blur_radius(f.blur, W));
    return o;
}

float blur_radius(int amount, float W) { return amount * 0.25f * W / 1280.0f; } // 100 → 25 px a 1280

// Desenfoque tipo gaussiano: 3 pasadas de caja con suma corrida (rápido aunque el radio sea grande).
void soften(Image& img, float radius) {
    int r = (int)lroundf(radius);
    if (r < 1 || img.empty()) return;
    int w = img.w, h = img.h;
    std::vector<uint8_t> tmp(img.px.size());
    auto pass = [&](const uint8_t* src, uint8_t* dst, int len, int count, size_t step, size_t stride) {
        // count líneas de len píxeles; step = salto entre píxeles, stride = entre líneas (en bytes)
        int win = 2 * r + 1;
        for (int line = 0; line < count; line++) {
            const uint8_t* s = src + line * stride;
            uint8_t* d = dst + line * stride;
            for (int c = 0; c < 3; c++) {
                int sum = 0;
                for (int k = -r; k <= r; k++) sum += s[std::clamp(k, 0, len - 1) * step + c];
                for (int i = 0; i < len; i++) {
                    d[i * step + c] = (uint8_t)(sum / win);
                    int add = std::min(i + r + 1, len - 1), sub = std::max(i - r, 0);
                    sum += s[add * step + c] - s[sub * step + c];
                }
            }
        }
    };
    for (int it = 0; it < 3; it++) {
        pass(img.px.data(), tmp.data(), w, h, 3, (size_t)w * 3);   // horizontal
        pass(tmp.data(), img.px.data(), h, w, (size_t)w * 3, 3);   // vertical
    }
}

static void write_cb(void* ctx, void* data, int size) {
    auto* v = (std::vector<uint8_t>*)ctx;
    v->insert(v->end(), (uint8_t*)data, (uint8_t*)data + size);
}

std::vector<uint8_t> encode_jpg(const Image& img, int quality) {
    std::vector<uint8_t> out;
    stbi_write_jpg_to_func(write_cb, &out, img.w, img.h, 3, img.px.data(), quality);
    return out;
}

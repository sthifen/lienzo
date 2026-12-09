#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Imagen RGB de 8 bits por canal.
struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> px; // w*h*3
    bool empty() const { return w <= 0 || h <= 0; }
};

// Imagen con transparencia (capas de vista previa de Themezer).
struct RGBAImage {
    int w = 0, h = 0;
    std::vector<uint8_t> px; // w*h*4, alfa directo
};
bool decode_rgba(const std::vector<uint8_t>& data, RGBAImage& out);
// Pinta top (escalado al tamaño de base) encima de base.
void blend_over(Image& base, const RGBAImage& top);

// Cómo se coloca la foto dentro del fondo 1280x720.
struct Framing {
    bool fit = false;   // false = llenar (recorta), true = ajustar (fondo desenfocado)
    float zoom = 1.0f;  // >= 1
    float cx = 0.5f;    // centro visible, en coordenadas normalizadas de la imagen
    float cy = 0.5f;
    int blur = 0;       // desenfoque 0..100
};
// Radio del desenfoque (px) para un ancho W, y desenfoque de una imagen.
float blur_radius(int amount, float W);
void soften(Image& img, float radius);

// Decodifica JPG/PNG/BMP/GIF/WebP. Si es más grande que max_side, la reduce.
bool decode_image(const std::vector<uint8_t>& data, Image& out, int max_side, std::string& err);
bool load_image_file(const std::string& path, Image& out, int max_side, std::string& err);

// Reducción con promedio por área (buena calidad al achicar).
Image resample(const Image& src, int w, int h);

// Fondo desenfocado: llena w x h con la imagen muy borrosa y algo oscurecida.
Image blurred_cover(const Image& src, int w, int h);

// Rectángulo destino de la imagen dentro de un lienzo W x H, según el encuadre.
struct RectF { float x, y, w, h; };
RectF place_image(const Image& src, const Framing& f, float W, float H);
void clamp_framing(const Image& src, Framing& f);

// Compone el fondo final de W x H.
Image compose(const Image& src, const Framing& f, int W, int H);

// JPG en memoria (base, no progresivo, como lo pide NXThemes Installer).
std::vector<uint8_t> encode_jpg(const Image& img, int quality);

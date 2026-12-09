// Prueba en PC: compone un tema a partir de una imagen y lo guarda.
#include <cstdio>
#include "../source/img.hpp"
#include "../source/theme.hpp"
int main(int argc, char** argv) {
    Image src; std::string err;
    if (!load_image_file(argv[1], src, 4096, err)) { printf("ERR %s\n", err.c_str()); return 1; }
    Framing f; f.fit = argc > 3; clamp_framing(src, f);
    Image out = compose(src, f, 1280, 720);
    auto jpg = encode_jpg(out, 95);
    std::string path;
    if (!save_nxtheme("Prueba Lienzo", "Yo", "home", jpg, path, err)) { printf("ERR %s\n", err.c_str()); return 1; }
    printf("%dx%d -> %s (%zu bytes jpg)\n", src.w, src.h, path.c_str(), jpg.size());
}

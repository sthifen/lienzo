#pragma once
#include "project.hpp"

// Fondo de una parte con su encuadre, dentro de un rectángulo (con esquinas redondeadas).
void draw_wallpaper(const Part& pt, float x, float y, float w, float h, float r, bool console_dark);
// Vista previa completa de una parte del menú (maqueta genérica con el fondo y los íconos del proyecto).
// highlight_icons: resalta los botones redondos (cuando se editan los íconos).
// anim >= 0: demuestra las animaciones del HOME (segundos desde que empezó).
void draw_part_preview(int part, Project& p, float x, float y, float w, float h, float r, bool console_dark,
                       bool highlight_icons = false, float anim = -1);
// Color con que el HOME pinta el ícono de cada botón redondo (solo usa la forma del PNG).
rd::Color stock_icon_color(int slot, bool dark);

# Lienzo

**Crea e instala temas para el Menú HOME de tu Nintendo Switch, desde la misma consola.** Sin PC y sin apps aparte.

Lienzo es un homebrew (`.nro`). Eliges fondos, íconos y la forma de las cards, y ves el resultado en vivo. Al tocar **Aplicar**, Lienzo instala el tema y reinicia la consola.

## Qué puedes personalizar

- **Fondos** para siete pantallas: HOME, pantalla de bloqueo, Todos los programas, Configuración, Página de usuario, Noticias y Selección de usuario. Para cada fondo puedes ajustar el desenfoque de 0 a 100.
- **Íconos** de los botones redondos, en tres estilos (Línea, Relleno, Burbuja) y nueve colores.
- **Cards de los juegos:**
  - Formas: Cuadradas, Carta, Carta negra o Vidrio.
  - Esquinas: de Original a Círculo.
  - Tamaños: de Pequeñas a Enormes.
- **Distribución:** Fila, 2 filas, 3DS, Cuadros o **Lista** (una lista vertical que se desplaza, con el nombre del juego al lado).
- **Botones del sistema:** abajo, arriba, a la derecha, a la izquierda, en una esquina o a los lados. En tamaño normal o pequeño.
- **Animaciones** al elegir un juego (Sutil, Rebote, Flotar, Pop, Saltar, Inclinar) y al abrir el HOME (Suave, Subir, Zoom, Cascada, Explosión…).
- **12 estilos listos** para empezar: Compacto, Grande, Galería, Burbuja, Dock, Minimal, Rieles, 3DS, Lista, Esquina, Estante…

## De dónde salen las imágenes

- **Wallhaven:** busca fondos desde la consola (solo contenido apto para todo público). Puedes filtrar solo 16:9.
- **Enlaces de Pinterest:** pega el enlace de un pin y Lienzo descarga la imagen original.
- **Desde tu celular por Wi-Fi:** Lienzo muestra un código QR. Lo escaneas y subes la foto desde el navegador.
- **Álbum** de capturas de la consola.
- **Tarjeta SD:** un explorador de archivos integrado.

## Requisitos

- Una Switch con **Atmosphère**.
- Firmware compatible con tu versión de Atmosphère. Probado en 23.5.0 con Atmosphère 1.12.2.

## Instalación

1. Descarga `lienzo.nro` desde [Releases](https://github.com/sthifen/lienzo/releases).
2. Cópialo a la SD en `/switch/lienzo/lienzo.nro`.
3. Ábrelo desde el Homebrew Menu. Funciona también desde el Álbum (modo applet), pero con menos memoria las imágenes se reducen. Para la mejor calidad, entra **manteniendo R al abrir un juego**.

## Uso

1. **Nuevo tema** y elige un estilo para empezar.
2. Recorre las secciones **Fondos → Íconos → Cards → Botones → Animaciones**. La vista previa se actualiza en vivo.
3. **Aplicar y reiniciar**: Lienzo instala todas las partes del tema y reinicia la consola.

Para volver al HOME de Nintendo, en la pantalla de inicio de Lienzo presiona **Y (Tema original)**.

> Si tienes instalado un HOME alternativo, como CardsNX, Lienzo lo desactiva al aplicar para que se vea tu tema. Para reactivarlo, renombra `atmosphere/contents/0100000000001000/exefs.nsp.disabled` a `exefs.nsp`.

Los proyectos se guardan en `/lienzo/proyectos` y los temas exportados en `/themes/Lienzo/`.

## Compilar

Hace falta [podman](https://podman.io/). La compilación usa la imagen oficial de devkitPro:

```bash
./build.sh          # genera lienzo.nro
./build-pc.sh       # versión de escritorio para probar la interfaz (SDL2)
```

La carpeta `sysmodule/` tiene un módulo experimental para portadas personalizadas por juego, basado en sys-icon. No se usa en la app; ver `sysmodule/README.md`.

## Créditos

- Motor de instalación de temas portado de [NXThemes / SwitchThemeInjector](https://github.com/exelix11/SwitchThemeInjector), de exelix11 (GPL-2.0), incluyendo hactool.
- Módulo de portadas basado en [sys-icon](https://github.com/eradicatinglove/sys-icon), de eradicatinglove, y en switch-sys-tweak, de p-sam (GPL-2.0).
- [stb_image](https://github.com/nothings/stb), [qrcodegen](https://github.com/nayuki/QR-Code-generator) y [nlohmann/json](https://github.com/nlohmann/json).
- Fondos de [Wallhaven](https://wallhaven.cc), mediante su API pública.

## Licencia

[GPL-2.0](LICENSE), porque incluye código GPL-2.0 de NXThemes y sys-icon.

Lienzo no está afiliado con Nintendo. Úsalo bajo tu propio riesgo.

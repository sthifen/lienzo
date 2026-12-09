# Lienzo Portadas (experimental)

Módulo del sistema para poner **portadas y nombres personalizados por juego** en el Menú HOME. Es un fork de [sys-icon](https://github.com/eradicatinglove/sys-icon) (GPL-2.0), con estos cambios:

- **Nunca hace tronar la consola.** Si no logra interceptar un servicio, lo anota y sigue. sys-icon abortaba con `std::abort() (0xffe)`.
- Escribe un registro en `sdmc:/lienzo-portadas.txt`, con los programas en ejecución si falla el registro.
- Tiene su propio ID, `00FF4C69656E7A00`, así que no choca con sys-icon.

## Archivos por juego

En `atmosphere/contents/<ID del juego>/`:

| Archivo | Contenido |
|---|---|
| `icon.jpg` | 256×256, JPEG no progresivo, menos de 128 KB |
| `icon174.jpg` | 174×174 |
| `config.ini` | `[override_nacp]` con `name=` y `author=` |

## Limitación conocida

Solo un programa puede interceptar `ns:am2`, que es el servicio que usa el HOME para pedir las portadas. Algunos Atmosphère modificados, como **Nexus Atmosphere**, ya lo ocupan. Con ellos este módulo arranca, pero no cambia nada. Con el Atmosphère oficial no hay conflicto.

## Compilar

```bash
./build.sh   # descarga y compila libnx y libstratosphere (Atmosphère 1.12.2); necesita podman
```

Antes de compilar hay que poner las librerías: `git clone https://github.com/switchbrew/libnx lib/libnx` y la carpeta `libraries` de Atmosphère 1.12.2 en `lib/ams/libraries`. La salida queda en `out/atmosphere/contents/00FF4C69656E7A00/`.

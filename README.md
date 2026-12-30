<div align="center">
  <img src="mod/logo/logo-ce.png" alt="Plants vs. Zombies PC: Community Edition" width="700">
</div>

# PvZ PC: Community Edition

Un mod de *Plants vs. Zombies: Game of the Year Edition* para PC, con plantas y zombis nuevos. Está basado en [PvZ-Portable](https://github.com/wszqkzqk/PvZ-Portable), una reimplementación del juego en C++20.

> **Este repositorio no incluye el juego.** Para jugar necesitás `main.pak` y la carpeta `properties/` de una copia comprada de *Plants vs. Zombies: GOTY Edition* ([Steam](https://store.steampowered.com/app/3590/Plants_vs_Zombies_GOTY_Edition/) / [EA](https://www.ea.com/games/plants-vs-zombies/plants-vs-zombies)). No los subas a este repositorio.

## Novedades

### Lanzaguisantes de caramelo (200 soles)

Sus guisantes encaramelan a los zombis: quedan marrones y más lentos. Si un zombi encaramelado toca a otro que no lo está, le pasa el caramelo.

### Zombie Tumbleboy

Llega en patineta, salta la primera planta que encuentra, se toma un refresco y sale caminando más rápido que un zombi común. La nuez alta frena el salto y lo deja sin refresco. Aparece a partir del nivel 7.

### Otros cambios

- Segunda página en la selección de plantas y en el almanaque, con flechas `<<` `>>` o la rueda del mouse.
- "PC: Community Edition" debajo del logo.

## Cómo compilar

Instalá las dependencias.

**Fedora:**

```bash
sudo dnf install gcc-c++ cmake ninja-build SDL3-devel SDL3_mixer-devel libopenmpt-devel libpng-devel libjpeg-turbo-devel zlib-devel mesa-libGL-devel
```

**Arch Linux:**

```bash
sudo pacman -S --needed base-devel cmake ninja sdl3 sdl3_mixer libopenmpt libpng libjpeg-turbo
```

Para otros sistemas, mirá las [instrucciones de PvZ-Portable](https://github.com/wszqkzqk/PvZ-Portable#building-from-source).

Después, desde la carpeta del repositorio:

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Cómo jugar

Copiá `main.pak` y `properties/` dentro de `build/`, al lado del ejecutable, y corré:

```bash
./build/pvz-portable
```

Las partidas guardadas quedan en `~/.local/share/io.github.wszqkzqk/PvZPortable/`.

## Trucos para probar el mod

Compilá con los trucos activados y abrí el juego con `-cheat`:

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release -DPVZ_DEBUG=ON
cmake --build build
./build/pvz-portable -cheat
```

| Tecla | Dónde | Qué hace |
| :--- | :--- | :--- |
| `Shift` + `T` | En un nivel | Hace aparecer un Tumbleboy |
| `9` | En un nivel | Sol al máximo |
| `0` | En un nivel | Suma 100 de sol |
| `8` | En un nivel | Plantar gratis y sin recarga |
| `6` / `7` | En un nivel | Acelerar / frenar |
| `u` | Menú principal | Desbloquea contenido |

**Ojo:** `u` borra la partida a medio nivel del modo aventura. Hacé una copia antes si te importa.

## Problemas conocidos

Las partidas guardadas a medio nivel de antes del mod en *I, Zombie*, *Beghouled*, la tragamonedas y *Zombiquarium* pueden cargar mal.

## Pendiente

- Pantalla ancha (16:9 y ultrawide) sin estirar.
- Gráficos en alta resolución.

## Créditos y licencia

- Base: [PvZ-Portable](https://github.com/wszqkzqk/PvZ-Portable), Copyright (C) 2026 Zhou Qiankang y colaboradores.
- El código se distribuye bajo [LGPL-3.0-or-later](LICENSE); ver también [COPYING](COPYING).
- *"This product includes portions of the PopCap Games Framework, © 2005-2009 PopCap Games, Inc. All rights reserved. (http://popcapframework.sourceforge.net/)."*
- *Plants vs. Zombies* y sus gráficos, sonidos y fuentes son propiedad de PopCap Games y Electronic Arts. Este es un proyecto de fans, sin fines comerciales, no afiliado ni respaldado por ellos.

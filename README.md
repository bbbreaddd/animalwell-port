## Notes

Thanks to [Billy Basso](https://www.animalwell.net/) for creating Animal Well.

Get the Windows version of Animal Well from [Steam](https://store.steampowered.com/app/813230/ANIMAL_WELL/). Use build **16245418** (version **1.0.0.20**).

Install the port ZIP. Create `ports/animalwell/gamedata/` if needed, then copy `Animal Well.exe` into it.

```text
ports/animalwell/gamedata/Animal Well.exe
```

Launch **Animal Well** from the Ports menu. The first launch prepares the game and can take a few minutes. Saves are stored in `ports/animalwell/saves/`.

Reduced graphics are enabled by default. For full graphics, set **Graphics Quality** to **Best** in the game settings.

### Supported game version

Use the Windows Steam executable from **Animal Well 1.0.0.20**, Steam app ID **813230**, build ID **16245418**. The build was published on October 31, 2024. [Steam build history](https://steamdb.info/app/813230/patchnotes/)

SHA-256 of `Animal Well.exe`

```text
783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346
```

## Controls

| Key | Action |
| --- | --- |
| D-Pad | Move |
| B | Jump |
| A | Interact |
| Y | Use Item |
| X | Inventory |
| L1 / R1 | Cycle through equipped items |
| Select | Map |
| Start | Pause |
| Hotkey + Start | Exit |

## Compile

On an x86-64 build host running Debian 13 or newer:

```bash
git clone https://github.com/bbbreaddd/animalwell-port
cd animalwell-port
./tools/install-dependencies.sh
./build.sh --portmaster
```

The package is written to `dist/animalwell.zip`.

### Docker

From the checkout:

```bash
docker build -t animalwell-build .
docker run --rm --user "$(id -u):$(id -g)" \
  --mount "type=bind,source=$PWD,target=/workspace" \
  animalwell-build --portmaster
```

## Graphics comparison

**Graphics Quality** defaults to **Good**, which uses the optimized handheld renderer throughout the game, including the title screen. Set it to **Best** to use full rendering. The screenshots show both modes on the Linux port.

| Scene | Good (handheld graphics) | Best (full graphics) |
| --- | --- | --- |
| Title screen | ![Title screen with handheld graphics](screenshots/title-handheld.png) | ![Title screen with full graphics](screenshots/title-full.png) |
| First room | ![First room with handheld graphics](screenshots/first-room-handheld.png) | ![First room with full graphics](screenshots/first-room-full.png) |

## How it works

On first launch, the port checks the supplied EXE and uses Recomp Framework to translate selected x86-64 game functions into C. The bundled toolchain compiles them for ARM64 and links them with the Linux runtime and native patches.

The runtime loads game assets from the original EXE. SDL2 provides windowing, input, and audio, and an OpenGL ES renderer runs the port’s shaders. The port includes a handheld rendering path that reduces the cost of lighting, bloom, and water. The package contains the tools, runtime, and shaders. Players supply their own copy of the game.

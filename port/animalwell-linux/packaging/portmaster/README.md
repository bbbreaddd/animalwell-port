## Notes

Thanks to [Billy Basso](https://www.animalwell.net/) for creating Animal Well.

Get the Windows version of Animal Well from [Steam](https://store.steampowered.com/app/813230/ANIMAL_WELL/). Use build **16245418** (version **1.0.0.20**).

Install the port ZIP. Create `ports/animalwell/gamedata/` if needed, then copy `Animal Well.exe` into it.

```text
ports/animalwell/gamedata/Animal Well.exe
```

Launch **Animal Well** from the Ports menu. The first launch prepares the game and can take a few minutes. Saves are stored in `ports/animalwell/saves/`.

Reduced graphics are enabled by default. For full graphics, set **Graphics Quality** to **Best** in the game settings.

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

#!/bin/bash

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

unset PM_FUNCS_VERSION DEVICE_INFO_VERSION
source "$controlfolder/control.txt"
[ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/animalwell"
KIT="$GAMEDIR/kit"
GAME_EXE="$GAMEDIR/gamedata/Animal Well.exe"
PREPARED="$GAMEDIR/prepared-game"
GAME_BIN="$PREPARED/aw-boot"

cd "$GAMEDIR" || exit 1
exec > >(tee log.txt) 2>&1

if [ ! -f "$GAME_EXE" ]; then
  pm_show_error "Copy your supported Animal Well.exe into $GAMEDIR/gamedata/." --title "Game files missing"
  exit 1
fi

if ! bash "$KIT/first-launch.sh" --ready "$PREPARED"; then
  if [ -f "$controlfolder/utils/patcher.txt" ] &&
    [ -f "$controlfolder/runtimes/love_11.5/love.txt" ]; then
    export controlfolder
    export PATCHER_FILE="$KIT/patchscript"
    export PATCHER_GAME="Animal Well"
    export PATCHER_TIME="about 5 minutes"
    chmod +x "$PATCHER_FILE" || exit 1
    source "$controlfolder/utils/patcher.txt"
    bash "$KIT/first-launch.sh" --ready "$PREPARED" || exit 1
  elif ! bash "$KIT/first-launch.sh" "$GAME_EXE" "$PREPARED"; then
    pm_show_error "Game preparation failed. See log.txt." --title "Preparation failed"
    exit 1
  fi
fi

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
pm_platform_helper "$GAME_BIN"
$GPTOKEYB2 "${GAME_BIN##*/}" > /dev/null 2>&1 &

XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}" \
SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}" \
AUDIODEV="${AUDIODEV:-default}" \
AW_HANDHELD_PROFILE=handheld \
AW_COMPACT_SHADER_DIR="$KIT/compact-shaders" \
  "$GAME_BIN" "$GAME_EXE" "$PREPARED/cache"
status=$?

pm_finish
exit "$status"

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
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR=/$directory/ports/animalwell
EXE="$GAMEDIR/gamedata/Animal Well.exe"
WORK="$GAMEDIR/prepared-game"
BINARY="$WORK/aw-boot"

cd "$GAMEDIR"

> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

if [ ! -f "$EXE" ]; then
    pm_show_error "Copy your supported Animal Well.exe into $GAMEDIR/gamedata/." --title "Game files missing"
    exit 1
fi

if ! bash "$GAMEDIR/kit/first-launch.sh" --ready "$WORK"; then
    if [ -f "$controlfolder/utils/patcher.txt" ] &&
       [ -f "$controlfolder/runtimes/love_11.5/love.txt" ]; then
        export controlfolder
        export PATCHER_FILE="$GAMEDIR/kit/patchscript"
        export PATCHER_GAME="Animal Well"
        export PATCHER_TIME="about 5 minutes"
        chmod +x "$PATCHER_FILE" || exit 1
        source "$controlfolder/utils/patcher.txt"
        bash "$GAMEDIR/kit/first-launch.sh" --ready "$WORK" || exit 1
    elif ! bash "$GAMEDIR/kit/first-launch.sh" "$EXE" "$WORK"; then
        pm_show_error "Game preparation failed. See log.txt." --title "Preparation failed"
        exit 1
    fi
fi

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"

pm_platform_helper "$BINARY"

$GPTOKEYB2 "${BINARY##*/}" > /dev/null 2>&1 &

XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}" \
SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}" AUDIODEV="${AUDIODEV:-default}" \
AW_HANDHELD_PROFILE=handheld AW_COMPACT_SHADER_DIR="$GAMEDIR/kit/compact-shaders" \
    "$BINARY" "$EXE" "$WORK/cache"
status=$?

pm_finish
exit "$status"

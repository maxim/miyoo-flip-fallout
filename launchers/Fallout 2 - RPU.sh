#!/bin/bash
# Fallout 2 with the Restoration Project on the Miyoo Flip.

# PortMaster comes with spruceOS, and knows where the card and the system libraries are.
# These lines are adapted from its own ports. THIRD-PARTY.md has the license.
controlfolder="${XDG_DATA_HOME:-/mnt/SDCARD/Persistent/portmaster}/PortMaster"
source "$controlfolder/control.txt" || exit 1
[ ! -f "$controlfolder/mod_${CFW_NAME}.txt" ] || source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/fo2rpu"
exec > "$GAMEDIR/log.txt" 2>&1
cd "$GAMEDIR" || exit 1

for needed in fallout2-ce ce.dat master.dat critter.dat mods/rpu.dat; do
    [ -e "$needed" ] || { echo "Missing: $needed"; exit 1; }
done

# FLIP_THUMB_PAD makes the engine read the Flip's buttons. It also names the game,
# because each has its own keys for some things.
# SDL_RENDER_SCALE_QUALITY=0 keeps the pixels sharp when the picture is enlarged.
FLIP_THUMB_PAD=rpu SDL_RENDER_SCALE_QUALITY=0 SDL_RENDER_DRIVER=opengles2 ./fallout2-ce
result=$?

[ "$result" != 78 ] || echo "The engine didn't find the Flip's built-in buttons."
exit "$result"

#!/usr/bin/env bash
# Build an isolated, original-data opening-room test CDI. Does not modify the
# existing dreamcast/ prototype, DC Project, or the user's GOG installation.
set -euo pipefail

port_dir=$(cd "$(dirname "$0")" && pwd)
repo_root=$(cd "$port_dir/../.." && pwd)
build_dir="$port_dir/build/live"
gog_usa=${RE1_GOG_USA:-'/mnt/f/NonSteam/Resident Evil GOG/USA'}
mode=${1:-elf}

if [[ -z ${KOS_BASE:-} ]]; then
    echo 'Source the KOS environ.sh before running this build.' >&2
    exit 1
fi
if [[ ! -d "$gog_usa/Stage1" || ! -d "$gog_usa/Data" ]]; then
    echo "Original GOG USA assets not found at: $gog_usa" >&2
    exit 1
fi
mkdir -p "$build_dir"
cd "$repo_root"

mapfile -t shared_sources < <(
    sed -n '/^set(RE1_SOURCES/,/^)/p' CMakeLists.txt |
    sed -n 's/^[[:space:]]*\(src\/[^[:space:]]*\.cpp\).*/\1/p' |
    grep -v '^src/game/TaskScheduler.cpp$'
)
port_sources=(
    dreamcast/port/hardware_diagnostics.cpp
    dreamcast/port/TaskScheduler_KOS.cpp
    dreamcast/port/platform_kos.cpp
    dreamcast/port/system_kos.cpp
    dreamcast/port/input_kos.cpp
    dreamcast/port/audio_kos.cpp
    dreamcast/port/audio_mix.cpp
    dreamcast/port/movie_avi.cpp
    dreamcast/port/video_kos.cpp
    dreamcast/port/texture_convert.cpp
    dreamcast/port/MarniDX_KOS.cpp
    dreamcast/port/vertex_kos.cpp
    dreamcast/port/settings_kos.cpp
    dreamcast/port/vmu_screen_kos.cpp
    dreamcast/port/main_kos.cpp
)
objects=()
for source in "${shared_sources[@]}" "${port_sources[@]}"; do
    object="$build_dir/${source//\//_}.o"
    # Every file the source includes counts (the compiler lists them in
    # $object.d): an edit to an entities/Rebirth*.inc alone used to leave
    # the old object in the image (22 Nov 2026).
    stale=0
    if [[ ! -f "$object" || ! -f "$object.d" || "$source" -nt "$object" ||
          "$port_dir/build_live.sh" -nt "$object" ]]; then
        stale=1
    else
        for dep in $(sed -e 's/^[^:]*://' -e 's/\\$//' "$object.d"); do
            if [[ "$dep" -nt "$object" ]]; then stale=1; break; fi
        done
    fi
    if (( stale )); then
        # The game's logic is built for size: every byte of program is a byte
        # the heap does not have, and on the console the heap is what a room's
        # textures need (18 Nov 2026: the DS enemies' code took 146 KB and the
        # dining room ran out of memory converting an effect sheet). What sets
        # the frame rate stays -O2: the drawing, the matrix maths, the texture
        # conversion, the effects, the system and Marni layers and the port.
        opt=-Os
        case "$source" in
            src/game/TmdRenderer.cpp|src/game/SpriteRenderer.cpp|src/game/GteMatrix.cpp|\
            src/game/TextureLoader.cpp|src/game/Effect*.cpp|src/game/Render*.cpp|\
            src/game/RoomCollision.cpp|src/game/MainLoop.cpp|src/game/SoundSystem.cpp|\
            src/game/PlayerAnimations.cpp|src/game/RebirthPlayer.cpp|\
            src/system/*|src/marni/*|src/platform/*|dreamcast/*)
                opt=-O2 ;;
        esac
        /opt/toolchains/dc/sh-elf/bin/sh-elf-g++ $KOS_CFLAGS -std=gnu++17 \
            $opt -fno-strict-aliasing -w -Isrc -DRE1DC_DIRECT_OPENING_TEST \
            -MMD -MF "$object.d" -c "$source" -o "$object"
    fi
    objects+=("$object")
done
# What the image and the files beside it are called. The title a console's
# disc menu shows comes from dreamcast/ip.txt.
image="$build_dir/RESIDENT EVIL 1"
# --wrap: the ISO9660 driver's sector reads go through platform_kos.cpp first,
# which keeps a drive's "disc changed"/"not ready" answer from reaching the
# driver's recovery path that re-locks its own mutex (see there).
kos-c++ -Wl,--wrap=cdrom_read_sectors_ex -o "$image.elf" "${objects[@]}"
/opt/toolchains/dc/sh-elf/bin/sh-elf-size "$image.elf"

if [[ "$mode" == elf ]]; then exit 0; fi
if [[ "$mode" != cdi ]]; then
    echo 'Usage: build_live.sh [elf|cdi]' >&2
    exit 1
fi

# Turns a linked program into the disc's 1ST_READ.BIN: pack_program ELF FOLDER.
pack_program() {
    local binary="${1%.elf}.bin"
    /opt/toolchains/dc/sh-elf/bin/sh-elf-objcopy -R .stack -O binary "$1" "$binary"
    # KallistiOS stamps its start-up text with whoever built it (user@computer:
    # folder). The game program is handed out, so that one line is blanked, at
    # the same length, before the program is packed; nothing reads it.
    python3 - "$binary" <<'PY'
import getpass, re, socket, sys
path = sys.argv[1]
data = open(path, 'rb').read()
def blank(m):
    return m.group(1) + b'RE1 Dreamcast'[:len(m.group(2))].ljust(len(m.group(2)))
data, found = re.subn(rb'(\n  )([\w.-]+@[\w.-]+:/[^\n\0]*)', blank, data)
if found != 1:
    sys.exit('build_live.sh: expected one builder line in the KOS start-up text, found %d' % found)
low = data.lower()
for name in (getpass.getuser(), socket.gethostname().split('.')[0], '/home/'):
    if name.lower().encode() in low:
        sys.exit('build_live.sh: the game program still names this computer (%s)' % name)
open(path, 'wb').write(data)
PY
    "$KOS_BASE/utils/scramble/scramble" "$binary" "$2/1ST_READ.BIN"
}
pack_program "$image.elf" "$build_dir"
"$KOS_BASE/utils/makeip/makeip" -f "$repo_root/dreamcast/ip.txt" \
    "$build_dir/IP.BIN"

# The program the Disc Builder hands out (installer/make_bundle.py takes it
# from build/live/public): the same objects, with main_kos.cpp built as
# RE1DC_PUBLIC, which leaves out the developer tools - the power-on shortcut
# (hold X or Y) and the debug menu (both triggers + X). The disc image made
# below is the test disc and keeps them.
public_dir="$build_dir/public"
mkdir -p "$public_dir"
main_object="$build_dir/dreamcast_port_main_kos.cpp.o"
public_object="$public_dir/main_kos.o"
if [[ ! -f "$public_object" || "$main_object" -nt "$public_object" ]]; then
    /opt/toolchains/dc/sh-elf/bin/sh-elf-g++ $KOS_CFLAGS -std=gnu++17 \
        -O2 -fno-strict-aliasing -w -Isrc -DRE1DC_DIRECT_OPENING_TEST \
        -DRE1DC_PUBLIC -c dreamcast/port/main_kos.cpp -o "$public_object"
fi
public_objects=()
for object in "${objects[@]}"; do
    if [[ "$object" == "$main_object" ]]; then object="$public_object"; fi
    public_objects+=("$object")
done
kos-c++ -Wl,--wrap=cdrom_read_sectors_ex -o "$public_dir/RESIDENT EVIL 1.elf" \
    "${public_objects[@]}"
pack_program "$public_dir/RESIDENT EVIL 1.elf" "$public_dir"
cp "$build_dir/IP.BIN" "$public_dir/IP.BIN"

grafts=("1ST_READ.BIN=$build_dir/1ST_READ.BIN")
for folder in Data Effspr Enemy Item_m1 Item_m2 Movie Objspr Players Sound \
              Stage1 Stage2 Stage3 Stage4 Stage5 Stage6 Stage7 Voice; do
    grafts+=("USA/$folder=$gog_usa/$folder")
done
# Optional debug presets: save files named preset01.dat .. preset32.dat in
# dreamcast/presets/, offered by the debug menu (Quick Access -> Presets) as
# game states to jump to. They are ordinary PC-format saves, so the quickest
# way to make one is the PC build's own debug quick save.
if compgen -G "$repo_root/dreamcast/presets/preset[0-9][0-9].dat" >/dev/null; then
    grafts+=("PRESETS=$repo_root/dreamcast/presets")
fi
# Optional replacement and extra game files: a file under
# dreamcast/overrides/USA/ goes on the disc in place of the one at the same
# path in the user's own copy, which is left untouched (see
# dreamcast/tools/make_statface.py for one use). A file with no counterpart
# there is simply added at that path (the extra costumes in USA/Costume/).
overrides="$repo_root/dreamcast/overrides/USA"
# Every model and weapon file going on the disc must keep the rules the game
# relies on (the mirror crash in room 113 was a file that did not); a bad one
# stops the build here with a line saying which and why.
if [[ -d "$overrides" ]]; then
    if ! python3 "$repo_root/dreamcast/tools/model/check_models.py" "$overrides"; then
        echo 'Build stopped: fix the model problems above (dreamcast/MODELS.md).' >&2
        exit 1
    fi
fi
excludes=()
if [[ -d "$overrides" ]]; then
    while IFS= read -r -d '' replacement; do
        relative=${replacement#"$overrides/"}
        original=$(find "$gog_usa" -ipath "$gog_usa/$relative" -print -quit)
        if [[ -z "$original" ]]; then
            grafts+=("USA/$relative=$replacement")
            echo "Added: USA/$relative"
            continue
        fi
        excludes+=(-x "$original")
        grafts+=("USA/${original#"$gog_usa/"}=$replacement")
        echo "Override: USA/${original#"$gog_usa/"}"
    done < <(find "$overrides" -type f -print0)
fi
mkisofs -C 0,11702 -V RESIDENT_EVIL_1 -G "$build_dir/IP.BIN" \
    -joliet -rock -l -graft-points -o "$image.iso" \
    "${excludes[@]}" "${grafts[@]}"
"/home/user/img4dc/build/cdi4dc/cdi4dc" "$image.iso" "$image.cdi"
echo "Disc image: $image.cdi"

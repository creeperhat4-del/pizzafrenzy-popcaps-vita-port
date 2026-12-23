#!/usr/bin/env bash
# Pizza Frenzy for PS Vita: everything in one step, from your own copy of the PC game to the VPK and the data folder.
#
#   ./build.sh "/path/to/your Pizza Frenzy folder"
#
#   ./build.sh --data-only "/path/to/your Pizza Frenzy folder"    only the data folder, for the VPK from the Releases page
#
# The folder is the one with PizzaFrenzy.exe and PizzaFrenzy.saf in it. The result is in release/:
#   pizzafrenzy.vpk   install this on the Vita with VitaShell
#   pizza/            copy this folder to ux0:data/popcap/ (made from your copy of the game: never share it)
#
# Needs Linux with python3 (venv), gcc, pkg-config and the development files of SDL2, libopenmpt, libvorbis, OpenJPEG and
# libjpeg. Without --data-only also git, curl, cmake and ninja. VitaSDK is installed to ~/vitasdk if $VITASDK points nowhere.
# A step that is done is not repeated: after an error, fix the cause and start the script again. JOBS: compile jobs.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; SRC="$HERE/pop86"
DATA_ONLY=0; [ "${1:-}" = --data-only ] && { DATA_ONLY=1; shift; }
GAME="${1:-}"; W="$HERE/work"; LOG="$W/logs"; OUT="$HERE/release"; JOBS="${JOBS:-$(nproc)}"
EXE_SHA256=a0a950af060dcb3e426e31db32134d2ad4096b2b5bc437f9358f705b23f3c501   # the version this port was made for
OPJ_VER=2.5.4; OPJ_SHA256=a695fbe19c0165f295a8531b1e4e855cd94d0875d2f88ec4b61080677e27188a
TITLE="Pizza Frenzy"; TITLEID=PCPF00001; APP_VER=01.00; CREDIT="Ported by creeperhat4-del"
say() { printf '\n== %s\n' "$*"; }
die() { printf '\nSTOP: %s\n' "$*" >&2; exit 1; }
again() { local i; for i in 1 2 3; do "$@" && return 0; echo "-- attempt $i failed: $*"; sleep $((i * 10)); done; return 1; }  # for downloads
mkdir -p "$LOG" "$OUT"
step() {  # step <name> <what> <command...>: once, with its output in a log file
  local name=$1 what=$2; shift 2
  [ -e "$LOG/$name.done" ] && { echo "   $what: done before"; return 0; }
  say "$what"
  { set -e; "$@"; } > "$LOG/$name.log" 2>&1 &  # in the background: only there the first error ends the step
  wait $! || { tail -25 "$LOG/$name.log" >&2; die "$what failed. The whole output: $LOG/$name.log"; }
  touch "$LOG/$name.done"
}

# --- the game ------------------------------------------------------------------------------------------------------------
[ -n "$GAME" ] && [ -d "$GAME" ] || die 'give the folder of your Pizza Frenzy (PC): ./build.sh "/path/to/Pizza Frenzy"'
GAME="$(cd "$GAME" && pwd)"
EXE="$(find "$GAME" -maxdepth 1 -iname PizzaFrenzy.exe | head -1)"; SAF="$(find "$GAME" -maxdepth 1 -iname PizzaFrenzy.saf | head -1)"
[ -n "$EXE" ] && [ -n "$SAF" ] || die "PizzaFrenzy.exe and PizzaFrenzy.saf must be in $GAME"
[ "$(sha256sum "$EXE" | cut -d' ' -f1)" = "$EXE_SHA256" ] || die "$EXE is another version of the game than the one this port was made for (SHA-256 $EXE_SHA256)"

# --- tools ---------------------------------------------------------------------------------------------------------------
missing=""; tools="python3 gcc pkg-config"; [ $DATA_ONLY = 1 ] || tools="$tools git curl cmake ninja"
for t in $tools; do command -v "$t" > /dev/null || missing="$missing $t"; done
for p in sdl2 libopenmpt vorbisfile libopenjp2 libjpeg; do pkg-config --exists "$p" || missing="$missing $p(development files)"; done
[ -z "$missing" ] || die "please install:$missing"
step venv "Python tools (capstone, Pillow) in work/venv" \
  bash -c "python3 -m venv '$W/venv' && '$W/venv/bin/pip' install -q 'capstone==5.0.9' 'pillow>=10'"
PY="$W/venv/bin/python"

# --- the game's program, translated to C ---------------------------------------------------------------------------------
step translate "Translating PizzaFrenzy.exe to C (a few minutes)" "$PY" -I "$SRC/pop86.py" "$EXE" "$W/out_pizza"
step pc "Building the PC helper (it converts the sounds)" bash -c "cd '$SRC' && bash run_pc.sh '$W/out_pizza' && test -x '$W/out_pizza/game'"

# --- the data folder: your copy of the game and its sounds, converted for the Vita ------------------------------------
bake_sounds() {
  rm -rf "$W/sounds" "$W/pc_save"; mkdir -p "$W/sounds" "$W/pc_save"
  "$PY" -I - "$SAF" > "$W/sound_list.txt" << 'PYEND'
import struct, sys
d = open(sys.argv[1], 'rb').read(); toc = struct.unpack_from('<I', d, 8)[0]; t = d[toc:]; o = 24
for _ in range(struct.unpack_from('<I', t, 20)[0]):
    o += 24; nl = struct.unpack_from('<H', t, o)[0]; o += 2; nm = t[o:o + nl].split(b'\0')[0].decode('latin1'); o += nl
    if nm.lower().startswith('res/sounds/') and nm.lower().endswith('.ogg'): print(nm)
PYEND
  # the game itself decodes each sound once, with its own decoder; no window, no sound output
  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy POP_SECS=90 POP_SNDBAKE="$W/sounds" POP_SNDBAKE_LIST="$W/sound_list.txt" \
    timeout -s KILL 120 "$W/out_pizza/game" "$GAME" "$(basename "$EXE")" "$W/pc_save" 0 > "$W/bake_run.txt" 2>&1 &
  local pid=$! i; for i in $(seq 1 110); do grep -q "bake list: [0-9]* files" "$W/bake_run.txt" 2>/dev/null && break; kill -0 $pid 2>/dev/null || break; sleep 1; done
  sleep 2; kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
  local n; n=$(find "$W/sounds" -name '*.pcm' | wc -l); echo "$n sounds converted"; grep "bake list: [0-9]* files" "$W/bake_run.txt"
  [ "$n" -ge 60 ] || { tail -20 "$W/bake_run.txt"; echo "too few sounds converted"; return 1; }
}
step sounds "Converting the sounds (the game decodes each one once)" bake_sounds
make_data() {
  rm -rf "$OUT/pizza"; mkdir -p "$OUT/pizza"
  cp -r "$GAME"/. "$OUT/pizza/"; rm -f "$OUT/pizza/PizzaFrenzy.log"; cp -r "$W/sounds" "$OUT/pizza/sounds"
}
step data "The data folder release/pizza" make_data

if [ $DATA_ONLY = 1 ]; then
  say "Done. Copy release/pizza to ux0:data/popcap/ on the Vita (the folder is made from your copy of the game: never share it)."
  exit 0
fi

# --- VitaSDK and OpenJPEG -----------------------------------------------------------------------------------------------
export VITASDK="${VITASDK:-$HOME/vitasdk}" PATH="${VITASDK:-$HOME/vitasdk}/bin:$PATH"
get_vitasdk() { rm -rf "$W/vdpm"; again git clone -q https://github.com/vitasdk/vdpm "$W/vdpm" && cd "$W/vdpm" && ./bootstrap-vitasdk.sh && ./install-all.sh; }
command -v arm-vita-eabi-gcc > /dev/null || step vitasdk "VitaSDK (downloads about 1 GB)" get_vitasdk
for l in libvita2d.a libSDL2.a libopenmpt.a libvorbisfile.a libmpg123.a libjpeg.a libz.a libvitashark.a libSceShaccCgExt.a libpthread.a; do
  [ -f "$VITASDK/arm-vita-eabi/lib/$l" ] || die "$l is missing in VitaSDK: run install-all.sh of https://github.com/vitasdk/vdpm"
done
get_openjpeg() {
  again curl -fsSL -o "$W/openjpeg.tar.gz" "https://github.com/uclouvain/openjpeg/archive/refs/tags/v$OPJ_VER.tar.gz"
  echo "$OPJ_SHA256  $W/openjpeg.tar.gz" | sha256sum -c -
  rm -rf "$W/openjpeg-src" "$W/openjpeg-build" "$W/opj"; mkdir -p "$W/openjpeg-src"; tar -xzf "$W/openjpeg.tar.gz" -C "$W/openjpeg-src" --strip-components 1
  cmake -G Ninja -S "$W/openjpeg-src" -B "$W/openjpeg-build" -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="-O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard" -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CODEC=OFF \
    -DBUILD_THIRDPARTY=OFF -DCMAKE_INSTALL_PREFIX="$W/opj"
  ninja -C "$W/openjpeg-build" install
}
step openjpeg "OpenJPEG $OPJ_VER for the Vita" get_openjpeg

# --- the VPK -------------------------------------------------------------------------------------------------------------
make_art() {
  rm -rf "$W/art"; mkdir -p "$W/art/trophy"
  "$PY" -I "$SRC/tools/livearea_pizza.py" "$SAF" "$W/art" --credit "$CREDIT"
  cp "$SRC/art/pizza/trophy/commid.txt" "$W/art/trophy/"
  "$PY" -I "$SRC/trophy_pack.py" "$SAF" "$SRC/native/pizza/trophies.txt" "$W/art/trophy" "$TITLE"
}
step art "LiveArea pictures and the trophy pack, from the game's own art" make_art
configure() {
  cmake -G Ninja -S "$SRC" -B "$W/vita" -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DOUT="$W/out_pizza" \
    -DTITLE="$TITLE" -DTITLEID=$TITLEID -DGAME_DIR="ux0:data/popcap/pizza" -DGAME_EXE="$(basename "$EXE")" -DART="$W/art" \
    -DMEM_MB=112 -DHEAP_MB=80 -DOPJ="$W/opj" -DLICENSES="$HERE/licenses/LICENSES.txt" -DAPP_VER=$APP_VER -DPAD_KB=${1:-0}
}
compile_vpk() {
  configure 0; local p=0
  until nice -n 10 ninja -C "$W/vita" -j "$JOBS"; do
    # vita-elf-create refuses code that ends just before a 64 KB boundary: build again with 4 KB more padding
    grep -q "Converting to Sony ELF" "$LOG/vpk.log" && ! grep -q "error:" "$LOG/vpk.log" || return 1
    p=$((p + 4)); [ $p -le 12 ] || return 1; echo "-- building again with $p KB padding"; configure $p
  done
  cp "$W/vita/$TITLEID.vpk" "$OUT/pizzafrenzy.vpk"
}
step vpk "Compiling the VPK (several minutes)" compile_vpk
say "Done. Install release/pizzafrenzy.vpk with VitaShell and copy release/pizza to ux0:data/popcap/ on the Vita.
   The folder is made from your copy of the game: never share it."

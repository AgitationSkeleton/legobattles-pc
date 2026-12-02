#!/usr/bin/env bash
# Build the LEGO Battles PC port natively on Linux.
#
#   ./port/build-linux.sh                 # full build: ROM -> runner -> build/LegoBattles
#   ./port/build-linux.sh --check         # only verify prerequisites
#   ./port/build-linux.sh --skip-lift     # reuse an existing port/generated
#
# This is the Linux counterpart of port/runner/build.sh + port/lift.sh. Those
# scripts build through MSYS2 and produce a Windows .exe; this one uses the
# host's own gcc/g++/cmake and produces an ELF. Nothing under $NDSRECOMP is
# modified: the recompiler and runner trees are assembled under port/*/tree
# (gitignored), patched there, and built into port/*/build (gitignored).
#
# WHAT YOU NEED (in addition to your own European ROM)
# ----------------------------------------------------
#   * NDSRECOMP  the ndsrecomp tree used by the Windows build. The runner
#                hooks in port/runner/apply_hooks.py match a specific tree;
#                upstream GitHub HEAD is NOT interchangeable. Point this at
#                the same checkout your Windows build uses. A release's
#                "-runner-source.zip" also works via LB_RUNNER_TREE below.
#   * IMGUI      a Dear ImGui checkout on the `docking` branch (the hooks
#                patch three of its .cpp files). Defaults to $NDSRECOMP/../imgui.
#   * LB_GENERATED_DIR  a directory holding ndsrecomp's BIOS/firmware banks
#                (arm9_bios.c, arm7_bios.c, ...), made from your own BIOS
#                dumps. Defaults to $NDSRECOMP/generated. The title banks are
#                lifted from your ROM by this script into port/generated.
#   * Linux dev packages: gcc, g++, cmake, make, python3, SDL2 headers
#                (libsdl2-dev), zlib headers, and capstone for the optional
#                config regeneration (python3 -m pip install capstone).
#
# OVERRIDES (environment)
# -----------------------
#   LB_ROM            path to the European .nds (default: the one in repo root)
#   (with neither NDSRECOMP nor LB_RUNNER_TREE set, the script downloads the
#    project's own release runner-source zip and FreeBIOS, so the ROM is the
#    only game data you need; LB_VERSION picks the release, default v0.4.30)
#   NDSRECOMP         upstream/port ndsrecomp tree
#   IMGUI             Dear ImGui `docking` checkout
#   LB_GENERATED_DIR  BIOS/firmware bank directory
#   LB_RUNNER_TREE    an ALREADY HOOKED runner tree (skips hooks; fast path)
#   LB_RECOMPILE      a prebuilt nds_recompile binary (skips building it)
#   LB_JOBS           parallel build jobs (default: 2; the generated banks are huge)
#   LB_SKIP_EXTRACT=1 reuse out/eur
#   LB_SKIP_LIFT=1    reuse port/generated
#   LB_REGEN_CONFIG=1 regenerate port/config (needs capstone)
#   LB_NO_DEPLOY=1    build only, do not refresh build/LegoBattles
#
# The result is build/LegoBattles plus play.sh; put your ROM in build/rom/.
set -euo pipefail

W="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="$W/port"
CACHE="${LB_CACHE_DIR:-$W/.linux-build-deps}"
ROM_SHA1="da60469bd143eb8f47ecf0d7951181b4783c91b4"
JOBS="${LB_JOBS:-2}"

log()  { printf '\n== %s ==\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }

DO_CHECK=0
SKIP_EXTRACT="${LB_SKIP_EXTRACT:-0}"
SKIP_LIFT="${LB_SKIP_LIFT:-0}"
usage() { sed -n '2,45p' "${BASH_SOURCE[0]}"; }

while [ "$#" -gt 0 ]; do
    case "$1" in
        --check)         DO_CHECK=1 ;;
        --skip-extract)  SKIP_EXTRACT=1 ;;
        --skip-lift)     SKIP_LIFT=1 ;;
        -j|--jobs)       JOBS="$2"; shift ;;
        -h|--help)       usage; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
    shift
done

# ---------------------------------------------------------------- prerequisites
log "checking prerequisites"
for tool in gcc g++ cmake make python3 sha1sum; do
    command -v "$tool" >/dev/null 2>&1 || die "missing '$tool' (install your distro's build-essential/cmake/python3)"
done
python3 -c 'import zlib' >/dev/null 2>&1 || true   # informational only
if pkg-config --exists sdl2 2>/dev/null; then
    echo "  SDL2: $(pkg-config --modversion sdl2) (pkg-config)"
elif [ -f /usr/lib/$(uname -m)-linux-gnu/cmake/sdl2/sdl2-config.cmake ]; then
    echo "  SDL2: cmake config found"
else
    warn "SDL2 development files not found; install libsdl2-dev (the runner needs SDL2 for the window)"
fi
for f in "$PORT/game.toml" "$PORT/runner/apply_hooks.py" "$PORT/recomp/apply_finder_patch.py" "$PORT/lift.sh"; do
    [ -f "$f" ] || die "missing repository file: $f"
done

# ---------------------------------------------------------------- ROM
log "locating the European ROM"
ROM="${LB_ROM:-}"
if [ -z "$ROM" ]; then
    for f in "$W"/*.nds; do
        [ -f "$f" ] || continue
        if [ "$(sha1sum "$f" | awk '{print $1}')" = "$ROM_SHA1" ]; then
            ROM="$f"; break
        fi
    done
fi
[ -n "$ROM" ] && [ -f "$ROM" ] || die "no European ROM found; set LB_ROM=/path/to/LEGO Battles (Europe).nds"
GOT="$(sha1sum "$ROM" | awk '{print $1}')"
[ "$GOT" = "$ROM_SHA1" ] || die "wrong ROM: $ROM has sha1 $GOT, expected $ROM_SHA1 (European release)"
echo "  $ROM"

if [ "$DO_CHECK" -eq 1 ]; then
    echo
    echo "Prerequisites checked. NDSRECOMP=${NDSRECOMP:-<unset>}  IMGUI=${IMGUI:-<unset>}  LB_GENERATED_DIR=${LB_GENERATED_DIR:-<unset>}"
    exit 0
fi

# ---------------------------------------------------------------- extract
if [ "$SKIP_EXTRACT" -eq 0 ]; then
    log "extracting the ROM"
    python3 "$W/tools/nds_extract.py" "$ROM" "$W/out/eur" | tail -8
else
    log "skipping ROM extraction (LB_SKIP_EXTRACT=1)"
fi
[ -f "$W/out/eur/arm9/section_static_02000000.bin" ] || die "ROM extraction did not produce out/eur/"

# ---------------------------------------------------------------- configs
log "checking program configs"
if [ "${LB_REGEN_CONFIG:-0}" -eq 1 ]; then
    python3 "$W/tools/lb_ndsrecomp.py" --out "$PORT/config"
else
    COUNT="$(find "$PORT/config" -maxdepth 1 -name 'lb_*.toml' | wc -l)"
    echo "  $COUNT committed configs in port/config (set LB_REGEN_CONFIG=1 to regenerate)"
    [ "$COUNT" -gt 80 ] || die "port/config looks incomplete; run with LB_REGEN_CONFIG=1"
fi

# ---------------------------------------------------------------- auto bootstrap
# With no externally held ndsrecomp tree named, fetch everything that is
# publicly distributable: the release's ALREADY HOOKED runner source (the
# hooks match a private ndsrecomp snapshot, not GitHub HEAD), the matched
# Dear ImGui docking checkout, FreeBIOS images and the two FreeBIOS lift
# configs from https://github.com/RetroPortingToolKit/ndsrecomp. No copyrighted
# BIOS/firmware dumps are needed: the launcher boots with --freebios and
# --generated-firmware, and the immutable banks are lifted from the freely
# available FreeBIOS images under their real-bank names so the linker is
# satisfied. Everything is cached under .linux-build-deps/ (gitignored).
bootstrap() {
    local ver="${LB_VERSION:-v0.4.30}" num zip dest ref
    num="${ver#v}"
    zip="$CACHE/LegoBattles-PC-$num-runner-source.zip"
    mkdir -p "$CACHE"
    for t in curl unzip git; do
        command -v "$t" >/dev/null 2>&1 || die "auto-bootstrap needs '$t' (or set NDSRECOMP/LB_RUNNER_TREE explicitly)"
    done
    log "fetching the release runner source ($ver)"
    if [ ! -f "$zip" ]; then
        curl -fL --retry 3 -o "$zip" \
            "https://github.com/AgitationSkeleton/legobattles-pc/releases/download/$ver/LegoBattles-PC-$num-runner-source.zip" \
            || die "could not download $ver runner source (set LB_VERSION or NDSRECOMP)"
    fi
    dest="$CACHE/runner-source-$num"
    if [ ! -f "$dest/runner/CMakeLists.txt" ]; then
        rm -rf "$dest"; mkdir -p "$dest"
        unzip -q "$zip" -d "$dest"
    fi
    LB_RUNNER_TREE="$(find "$dest" -maxdepth 1 -type d -name '*-runner-source' | head -1)"
    [ -n "$LB_RUNNER_TREE" ] || die "no runner tree inside $zip"

    log "fetching Dear ImGui (docking)"
    if [ ! -f "$CACHE/imgui/imgui.cpp" ]; then
        git clone --depth 1 -b docking https://github.com/ocornut/imgui.git "$CACHE/imgui"
    fi
    # The release's three patched ImGui sources were made against this
    # revision (v1.93.0 WIP); newer docking commits rename ImGuiTextFilter's
    # internals and no longer match. Override with LB_IMGUI_REF if needed.
    iref="${LB_IMGUI_REF:-fd13a1e8923a0a7077b404fc36fd063b25a0c0b5}"
    # A shallow clone only has HEAD; fetch the pinned commit explicitly.
    git -C "$CACHE/imgui" fetch -q --depth 1 origin "$iref"
    git -C "$CACHE/imgui" checkout -q FETCH_HEAD
    IMGUI="$CACHE/imgui"

    log "fetching FreeBIOS and lifting the immutable banks"
    if [ ! -f "$CACHE/freebios/drastic_bios_arm9.bin" ]; then
        git clone --depth 1 https://github.com/mstan/freebios.git "$CACHE/freebios"
        # Pinned like ImGui and ndsrecomp: the images this was tested with.
        fref="${LB_FREEBIOS_REF:-6d6cfb4953924e4abdaa130aedf71826a055508e}"
        git -C "$CACHE/freebios" fetch -q --depth 1 origin "$fref"
        git -C "$CACHE/freebios" checkout -q FETCH_HEAD
    fi
    ref="${LB_NDSRECOMP_REF:-41594f8bf52b6c39e8911098530a2e15c6e28099}"
    mkdir -p "$CACHE/bios-configs" "$CACHE/generated"
    for cfg in freebios9.toml freebios7.toml; do
        [ -f "$CACHE/bios-configs/$cfg" ] || curl -fL -o "$CACHE/bios-configs/$cfg" \
            "https://raw.githubusercontent.com/RetroPortingToolKit/ndsrecomp/$ref/bios/$cfg" \
            || die "could not fetch $cfg from ndsrecomp"
    done
    LB_GENERATED_DIR="$CACHE/generated"

    # The zipped recompiler already carries the finder patch. Build it here
    # rather than from the public repo, so its config format matches exactly.
    log "building the recompiler from the release tree"
    if [ ! -x "$CACHE/recompiler-build/nds_recompile" ]; then
        cmake -S "$LB_RUNNER_TREE/recompiler" -B "$CACHE/recompiler-build" \
              -DCMAKE_BUILD_TYPE=Release > "$CACHE/recompiler-configure.log" 2>&1 || {
            tail -20 "$CACHE/recompiler-configure.log" >&2; die "recompiler configure failed"; }
        cmake --build "$CACHE/recompiler-build" --target nds_recompile -j "$JOBS" \
              > "$CACHE/recompiler-build.log" 2>&1 || {
            grep -i error "$CACHE/recompiler-build.log" | head -20 >&2; die "recompiler build failed"; }
    fi
    LB_RECOMPILE="$CACHE/recompiler-build/nds_recompile"
    NDSRECOMP="$LB_RUNNER_TREE"
}
if [ -z "${LB_RUNNER_TREE:-}" ] && [ -z "${NDSRECOMP:-}" ]; then
    bootstrap
fi

# ---------------------------------------------------------------- dependencies
NDSRECOMP="${NDSRECOMP:-}"
LB_RUNNER_TREE="${LB_RUNNER_TREE:-}"
if [ -n "$LB_RUNNER_TREE" ]; then
    [ -f "$LB_RUNNER_TREE/runner/CMakeLists.txt" ] || die "LB_RUNNER_TREE has no runner/CMakeLists.txt"
    NDSRECOMP="${NDSRECOMP:-$LB_RUNNER_TREE}"
else
    [ -n "$NDSRECOMP" ] || die "set NDSRECOMP=/path/to/ndsrecomp (the tree used for the Windows build)"
fi
[ -d "$NDSRECOMP/recompiler" ] || die "missing: $NDSRECOMP/recompiler"
if [ -z "$LB_RUNNER_TREE" ]; then
    [ -f "$NDSRECOMP/runner/src/frontend.cpp" ] || die "missing: $NDSRECOMP/runner/src/frontend.cpp (not an ndsrecomp tree)"
fi
IMGUI="${IMGUI:-$(dirname "$NDSRECOMP")/imgui}"
if [ -z "$LB_RUNNER_TREE" ]; then
    [ -f "$IMGUI/imgui.cpp" ] || die "missing: $IMGUI/imgui.cpp (Dear ImGui, docking branch)"
    grep -q 'void ImGui::RenderFrame(ImVec2 p_min' "$IMGUI/imgui.cpp" || \
        warn "$IMGUI/imgui.cpp does not have the hooks' RenderFrame anchor; use the same docking revision as the Windows build"
fi
LB_GENERATED_DIR="${LB_GENERATED_DIR:-$NDSRECOMP/generated}"
echo "  NDSRECOMP=$NDSRECOMP"
echo "  IMGUI=$IMGUI"
echo "  LB_GENERATED_DIR=$LB_GENERATED_DIR"

# ---------------------------------------------------------------- recompiler
log "building the patched recompiler (native Linux)"
REC_TREE="$PORT/recomp/tree"
REC_BUILD="$PORT/recomp/build"
R="${LB_RECOMPILE:-}"
if [ -z "$R" ]; then
    mkdir -p "$REC_BUILD"
    if [ -n "$LB_RUNNER_TREE" ]; then
        # An assembled tree (release runner-source zip) already carries the
        # finder patch; applying it again would fail its "exactly once" check.
        echo "  building the recompiler from the assembled tree"
        cmake -S "$LB_RUNNER_TREE/recompiler" -B "$REC_BUILD" -DCMAKE_BUILD_TYPE=Release \
              > "$REC_BUILD/configure.log" 2>&1 || {
            tail -25 "$REC_BUILD/configure.log" >&2; die "recompiler configure failed"; }
    else
        [ -d "$NDSRECOMP/recompiler" ] || die "missing $NDSRECOMP/recompiler"
        rm -rf "$REC_TREE"
        mkdir -p "$REC_TREE"
        cp -rp "$NDSRECOMP/cmake"      "$REC_TREE/cmake"
        cp -rp "$NDSRECOMP/recompiler" "$REC_TREE/recompiler"
        # Some upstream snapshots store CRLF; the patch script matches LF exactly.
        find "$REC_TREE" -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.hpp' -o -name '*.txt' -o -name '*.cmake' \) \
            -print0 | xargs -0 -r sed -i 's/\r$//'
        python3 "$PORT/recomp/apply_finder_patch.py" "$REC_TREE/recompiler"
        cmake -S "$REC_TREE/recompiler" -B "$REC_BUILD" -DCMAKE_BUILD_TYPE=Release \
              > "$REC_BUILD/configure.log" 2>&1 || {
            tail -25 "$REC_BUILD/configure.log" >&2; die "recompiler configure failed"; }
    fi
    cmake --build "$REC_BUILD" --target nds_recompile -j "$JOBS" > "$REC_BUILD/build.log" 2>&1 || {
        grep -iE 'error' "$REC_BUILD/build.log" | head -20 >&2; die "recompiler build failed"; }
    R="$REC_BUILD/nds_recompile"
fi
[ -x "$R" ] || die "recompiler not executable: $R"
echo "  $R"

# ---------------------------------------------------------------- lift
if [ "$SKIP_LIFT" -eq 0 ]; then
    log "lifting the game's ARM code into port/generated (this is the slow step)"
    OUT="$PORT/generated"
    mkdir -p "$OUT"

    run_lift() {  # run_lift <config> <bin> <bank> [shards]
        local cfg="$1" bin="$2" bank="$3" shards="${4:-2}"
        [ -f "$cfg" ] || { warn "no config $cfg, skipping"; return 0; }
        [ -f "$bin" ] || { warn "no image $bin, skipping $bank"; return 0; }
        local out
        if ! out="$("$R" --config "$cfg" --bin "$bin" --out "$OUT" --bank "$bank" \
                    --validate-live-bytes --shards "$shards" \
                    --stable-address-shards --max-function-bytes 512 2>&1)"; then
            echo "$out" | tail -10 >&2
            die "lift failed for $bank"
        fi
        echo "$out" | grep -q 'verified' || { echo "$out" | tail -10 >&2; die "lift verification failed for $bank"; }
        printf '  ok   %-22s %s\n' "$bank" "$(echo "$out" | grep -o 'functions=[0-9]*' | sed -n 1p)"
    }

    E="$W/out/eur"
    run_lift "$PORT/config/lb_arm9.toml"      "$E/arm9/section_static_02000000.bin" lb_arm9 16
    run_lift "$PORT/config/lb_arm9_itcm.toml" "$E/arm9/section_itcm_01ff8000.bin"   lb_arm9_itcm
    # The patched bank is lifted from a live battle's RAM; without that capture
    # its image does not exist. The game still runs without it (those few
    # functions fall back to the interpreter).
    if [ -f "$E/arm9/patched_static_02000000.bin" ]; then
        run_lift "$PORT/config/lb_arm9_patched.toml" "$E/arm9/patched_static_02000000.bin" lb_arm9_patched
    else
        warn "no patched_static_02000000.bin (needs a live-battle scan); skipping lb_arm9_patched"
    fi
    run_lift "$PORT/config/lb_arm7_static.toml" "$E/arm7/section_static_02380000.bin" lb_arm7_static
    run_lift "$PORT/config/lb_arm7_wram.toml"   "$E/arm7/section_wram_037f8000.bin"   lb_arm7_wram
    if [ -f "$PORT/config/lb_arm7_mainram.toml" ]; then
        run_lift "$PORT/config/lb_arm7_mainram.toml" "$E/arm7/section_mainram_027e0000.bin" lb_arm7_mainram
    fi
    for cfg in "$PORT"/config/lb_ov*.toml; do
        i="$(basename "$cfg" .toml)"; i="${i#lb_ov}"
        run_lift "$cfg" "$E/overlays/ov$i.bin" "lb_arm9_ov$i"
    done
else
    log "skipping the lift (LB_SKIP_LIFT=1)"
fi
[ -d "$PORT/generated" ] && [ -n "$(ls -A "$PORT/generated" 2>/dev/null)" ] || die "port/generated is empty; lift first"

if [ ! -f "$LB_GENERATED_DIR/arm9_bios.c" ] && [ -f "$CACHE/bios-configs/freebios9.toml" ]; then
    log "emitting FreeBIOS banks as the immutable banks (auto-bootstrap)"
    for pair in \
        "freebios9.toml:drastic_bios_arm9.bin:arm9_bios" \
        "freebios9.toml:drastic_bios_arm9.bin:freebios_arm9" \
        "freebios7.toml:drastic_bios_arm7.bin:arm7_bios" \
        "freebios7.toml:drastic_bios_arm7.bin:freebios_arm7"; do
        cfg="${pair%%:*}"; rest="${pair#*:}"; bin="${rest%%:*}"; bank="${rest##*:}"
        "$R" --config "$CACHE/bios-configs/$cfg" --bin "$CACHE/freebios/$bin" \
             --out "$LB_GENERATED_DIR" --bank "$bank" >/dev/null
    done
fi
[ -f "$LB_GENERATED_DIR/arm9_bios.c" ] || die "no arm9_bios.c in $LB_GENERATED_DIR; run the script with no NDSRECOMP/LB_RUNNER_TREE to auto-fetch FreeBIOS banks, or emit BIOS/firmware banks from your own dumps into that directory"

# ---------------------------------------------------------------- runner
log "assembling and building the Linux runner"
TREE="$PORT/runner/tree"
BUILD="$PORT/runner/build"
rm -rf "$TREE"
mkdir -p "$TREE"
if [ -n "$LB_RUNNER_TREE" ]; then
    if [ "$(cd "$LB_RUNNER_TREE" && pwd -P)" != "$(cd "$TREE" && pwd -P)" ]; then
        cp -rp "$LB_RUNNER_TREE/." "$TREE/"
    fi
    echo "  copied the already-hooked runner tree"
else
    for d in cmake recompiler runner vendor tools; do
        [ -d "$NDSRECOMP/$d" ] && cp -rp "$NDSRECOMP/$d" "$TREE/$d"
    done
    # Everything this port adds to the runner (the file list in
    # port/runner/build.sh is the same set; copying the directory keeps the
    # two build scripts from drifting apart).
    cp -p "$PORT"/runner/src/lb_* "$TREE/runner/src/"
    mkdir -p "$TREE/runner/src/battles"
    cp -p "$W"/src/battles/*.c "$W"/src/battles/*.h "$TREE/runner/src/battles/"
    echo "  copied upstream tree + this port's sources"

    # The hook script matches LF text. Upstream snapshots sometimes carry
    # CRLF, and a hook that silently misses is the worst failure mode here.
    find "$TREE" -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.hpp' -o -name '*.inc' -o -name 'CMakeLists.txt' -o -name '*.cmake' \) \
        -print0 | xargs -0 -r sed -i 's/\r$//'

    log "applying the port's hooks"
    # Run a COPY so apply_hooks.py's .hookstamps.json lands in the gitignored
    # build tree instead of polluting port/runner/.
    cp -p "$PORT/runner/apply_hooks.py" "$TREE/apply_hooks.py"
    python3 "$TREE/apply_hooks.py" "$TREE/runner" "$IMGUI" | tail -6
fi

log "applying Linux fixes to the assembled tree"
python3 - "$TREE/runner/CMakeLists.txt" "$IMGUI" "$TREE/runner/src" <<'PY'
import os
import re
import sys

path = sys.argv[1]
imgui = sys.argv[2].replace("\\", "/")
src = sys.argv[3]
text = open(path, encoding="utf-8", newline="").read()
changed = 0

# 0. Release zips up to v0.4.29 carry the build machine's absolute Windows
#    ImGui path in the hooked CMakeLists (v0.4.30 on use LB_IMGUI_DIR, passed
#    below). Re-root every such path at this machine's IMGUI checkout.
#    Without this CMake fails at generate time on a missing imgui_tables.cpp.
imgui_esc = imgui.replace(" ", "\\ ")
# Match the DIRECTORY prefix only, so a suffix such as
# /backends/imgui_impl_sdlrenderer2.cpp survives the rewrite.
pat = r'(?:[A-Za-z]:)?[\\/](?:[^\\/"\s]*[\\/])*imgui(?=[\\/"\s]|$)'
text, n = re.subn(pat, imgui_esc, text)
changed += n

# 1. The Windows build compiles the application icon from lb_app.rc with
#    windres. Linux CMake has no RC language and no windres; drop both.
if "LANGUAGES C CXX RC" in text:
    text = text.replace("LANGUAGES C CXX RC", "LANGUAGES C CXX")
    changed += 1
new, n = re.subn(r'^\s*"?src/lb_app\.rc"?,?\s*\n', '', text, flags=re.M)
if n:
    text, changed = new, changed + n

# 2. Upstream discovers SDL2 through its CMake config. Debian/Ubuntu ship a
#    pkg-config file but no config in some releases; make an imported target
#    from pkg-config so the same CMakeLists works on both.
anchor = "find_package(SDL2 CONFIG QUIET)"
if anchor in text and "LB_LINUX_SDL2_FALLBACK" not in text:
    text = text.replace(anchor, anchor + """
# LB_LINUX_SDL2_FALLBACK: the hooks and the frontend need SDL2::SDL2 even when
# the distro only provides sdl2.pc (not sdl2-config.cmake).
if(NOT TARGET SDL2::SDL2)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LB_SDL2 REQUIRED sdl2)
    add_library(SDL2::SDL2 INTERFACE IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${LB_SDL2_INCLUDE_DIRS}"
        INTERFACE_LINK_DIRECTORIES "${LB_SDL2_LIBRARY_DIRS}"
        INTERFACE_LINK_LIBRARIES "${LB_SDL2_LIBRARIES}")
endif()""")
    changed += 1

# 3. std::thread needs -pthread on older glibc; crc32() needs zlib on Linux
#    (the Windows build links -l:libz.a inside a WIN32 guard).
if "find_package(Threads REQUIRED)" not in text and "add_executable(nds_runner" in text:
    text = text.replace("add_executable(nds_runner",
                        "find_package(Threads REQUIRED)\nadd_executable(nds_runner", 1)
    text = text.replace("target_link_libraries(nds_runner PRIVATE nds_banks",
                        "target_link_libraries(nds_runner PRIVATE Threads::Threads z nds_banks", 1)
    changed += 1

open(path, "w", encoding="utf-8", newline="").write(text)


def patch(rel, old, new):
    """Exact replacement in a runner source; 0 when already fixed/absent."""
    p = os.path.join(src, rel)
    if not os.path.isfile(p):
        return 0
    with open(p, encoding="utf-8", newline="") as fh:
        s = fh.read()
    if old not in s:
        return 0
    with open(p, "w", encoding="utf-8", newline="") as fh:
        fh.write(s.replace(old, new, 1))
    return 1


# The Windows-only branches are guarded, but a few of the guards were written
# with MSVC/GCC's transitive includes and relaxed conversions in mind. Clang on
# Linux is stricter, so make the non-Windows paths self-contained.
patch("lb_https.cpp", "#include <cstdlib>\n#include <string>\n",
      "#include <cstdlib>\n#include <memory>\n#include <mutex>\n#include <string>\n"
      "#include <vector>\n#include \"lb_wss.h\"   /* LB_LINUX_FIX: non-Windows stubs */\n")

patch("lb_leveledit.cpp",
      "struct JVal {\n"
      "    enum Kind { kNull, kBool, kNum, kStr, kArr, kObj } kind = kNull;\n"
      "    bool b = false;\n    double n = 0;\n    std::string s;\n"
      "    std::vector<JVal> a;\n    std::vector<std::pair<std::string, JVal>> o;\n"
      "    const JVal* get(const char* k) const {\n"
      "        for (const auto& kv : o)\n"
      "            if (kv.first == k) return &kv.second;\n"
      "        return nullptr;\n    }\n",
      "struct JVal;\nstruct JValEntry;   /* LB_LINUX_FIX: pair<...,JVal> needs JVal complete */\n"
      "struct JVal {\n"
      "    enum Kind { kNull, kBool, kNum, kStr, kArr, kObj } kind = kNull;\n"
      "    bool b = false;\n    double n = 0;\n    std::string s;\n"
      "    std::vector<JVal> a;\n    std::vector<JValEntry> o;\n"
      "    const JVal* get(const char* k) const;\n")
patch("lb_leveledit.cpp", "};\nstruct JParse {",
      "};\nstruct JValEntry { std::string first; JVal second; };\n"
      "inline const JVal* JVal::get(const char* k) const {\n"
      "    for (const auto& kv : o)\n"
      "        if (kv.first == k) return &kv.second;\n"
      "    return nullptr;\n}\nstruct JParse {")

patch("io.cpp", "        cpu == 1 ? nds_wifi_debug_if() : 0u,\n"
                "        cpu == 1 ? nds_wifi_debug_ie() : 0u,\n",
      "        cpu == 1 ? nds_wifi_debug_if() : (uint16_t)0,   /* LB_LINUX_FIX */\n"
      "        cpu == 1 ? nds_wifi_debug_ie() : (uint16_t)0,\n")

# Aggregate-assigning the 8 MB dispatch cache gives Clang an 8 MB stack
# temporary, which is the entire Linux stack. Zero it in place instead.
patch("runtime_arm.cpp", "    g_dispatch_cache = {};\n",
      "    std::memset(&g_dispatch_cache, 0, sizeof g_dispatch_cache);  /* LB_LINUX_FIX */\n")

# lb_filedlg.cpp's non-Windows branch forgot this one picker stub.
patch("lb_filedlg.cpp", 'extern "C" void lb_open_session_log(void) {}\n',
      'extern "C" int lb_pick_art_file(char* buf, int cap, int saving, int kind) {\n'
      '    (void)buf; (void)cap; (void)saving; (void)kind;\n'
      '    return 0;   /* LB_LINUX_FIX: no native picker off Windows */\n}\n'
      'extern "C" void lb_open_session_log(void) {}\n')

print("  %d CMake fix(es) applied" % changed)
PY

log "configuring the runner with the native toolchain"
# Clang compiles the giant generated banks far faster than GCC. Use it when
# available; LB_CC/LB_CXX override, and a stale cache with another compiler is
# removed so CMake does not silently ignore the new choice.
CC_SEL="${LB_CC:-}"
if [ -z "$CC_SEL" ] && command -v clang >/dev/null 2>&1; then CC_SEL=clang; fi
if [ -n "$CC_SEL" ]; then
    if [ "$CC_SEL" = clang ]; then CXX_SEL="${LB_CXX:-clang++}"; else CXX_SEL="${LB_CXX:-g++}"; fi
    if [ -f "$BUILD/CMakeCache.txt" ] && ! grep -q "CMAKE_C_COMPILER:FILEPATH=.*$(basename "$CC_SEL")" "$BUILD/CMakeCache.txt"; then
        rm -rf "$BUILD"
    fi
    export CC="$CC_SEL" CXX="$CXX_SEL"
    echo "  compiler: $CC_SEL / $CXX_SEL"
fi
TRACE_DEF=""
[ "${LB_KEEP_TRACE_EVENTS:-0}" = "1" ] && TRACE_DEF="-DLB_KEEP_TRACE_EVENTS=1"
mkdir -p "$BUILD"
cmake -S "$TREE/runner" -B "$BUILD" \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_FLAGS="$TRACE_DEF" \
      -DNDS_BOOTSTRAP_FIRMWARE=ON \
      -DLB_IMGUI_DIR="$IMGUI" \
      -DNDS_GENERATED_DIR="$LB_GENERATED_DIR" \
      -DNDS_TITLE_BANK_DIR="$PORT/generated" \
      -DNDS_TITLE_ROM_SHA1="$ROM_SHA1" \
      > "$BUILD/configure.log" 2>&1 || {
    tail -30 "$BUILD/configure.log" >&2
    die "runner configure failed (see $BUILD/configure.log)"
}
echo "  ok"

log "building the runner"
cmake --build "$BUILD" --target nds_runner -j "$JOBS" > "$BUILD/build.log" 2>&1 || {
    grep -iE 'error|undefined reference' "$BUILD/build.log" | head -30 >&2
    die "runner build failed (see $BUILD/build.log)"
}
RUNNER="$BUILD/nds_runner"
[ -x "$RUNNER" ] || die "build succeeded but $RUNNER is missing"
echo "  $RUNNER"

# ---------------------------------------------------------------- deploy
if [ "${LB_NO_DEPLOY:-0}" -eq 0 ]; then
    log "deploying to build/"
    DEST="$W/build"
    mkdir -p "$DEST/rom" "$DEST/saves" "$DEST/mods" "$DEST/logs"
    cp -p "$RUNNER" "$DEST/LegoBattles"
    cp -p "$PORT/game.toml" "$DEST/game.toml"
    if [ -n "${LB_VERSION:-}" ]; then echo "${LB_VERSION#v}" > "$DEST/version.txt"; fi
    for doc in THIRD_PARTY_NOTICES.md LICENSE; do
        [ -f "$W/$doc" ] && cp -p "$W/$doc" "$DEST/$doc"
    done
    if [ -d "$W/LICENSES" ]; then cp -rp "$W/LICENSES" "$DEST/LICENSES"; fi
    cat > "$DEST/play.sh" <<'SH'
#!/usr/bin/env bash
# LEGO Battles - Linux launcher. Put your own ROM in rom/ and run ./play.sh.
set -eu
cd "$(dirname "$0")"
mkdir -p rom saves mods logs
ROM="$(find rom -maxdepth 1 -name '*.nds' -print -quit 2>/dev/null || true)"
if [ -z "$ROM" ]; then
    echo "No cartridge found. Put your LEGO Battles .nds in ./rom/" >&2
    exit 1
fi
STAMP="$(date +%Y%m%d-%H%M%S)"
LOG="logs/session-$STAMP.log"
echo "Cartridge : $ROM"
echo "Save      : saves/LEGO Battles.sav"
echo "Log       : $LOG"
echo
# The positional 'dummy' and cycle budget are the runner's batch-mode
# arguments; --interactive is what opens the window. The other flags mirror
# play.bat in tools/lb_deploy.py. --local-wireless is required for multiplayer.
./LegoBattles dummy 4000000000 \
    --rom "$ROM" --config game.toml --boot direct \
    --save-path "saves/LEGO Battles.sav" --interactive \
    --generated-firmware --network off --local-wireless on --freebios --rtc-host \
    "$@" 2>&1 | tee "$LOG"
exit "${PIPESTATUS[0]}"
SH
    chmod +x "$DEST/play.sh"
    echo "  ready: $DEST/play.sh"
fi

log "done"

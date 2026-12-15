#!/usr/bin/env bash
#
# mayhem/build.sh — build SatDump (core + the plugins the targets reach) with ASan+UBSan and SanCov,
# then the libFuzzer harnesses in mayhem/harnesses/ and their -standalone reproducers.
# Re-runnable and offline: every dependency comes from Debian packages installed by mayhem/Dockerfile.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

# SanCov on the project code (not just the harness) so Mayhem/libFuzzer see edges in the decoders.
COV_FLAGS=""
if [ -n "$SANITIZER_FLAGS" ]; then COV_FLAGS="-fsanitize=fuzzer-no-link"; fi
# Two UBSan checks are relaxed for the project build (ASan and the rest of UBSan stay on and halting):
# they fire on EVERY input, the empty one included, so the pipeline targets could never fuzz:
#  - shift-exponent: src-core/image/image.cpp Image::init computes (2 << (depth - 1)) - 1 for the
#    zero-depth placeholder images the instrument readers create when no data was decoded.
#  - signed-integer-overflow: plugins/meteor_support/.../module_meteor_lrpt_decoder.cpp:274 sums
#    soft symbols before any are read.
#  - nonnull-attribute: src-core/image/image.cpp:24 Image copy-ctor memcpy()s from the NULL buffer of
#    those same empty images (a zero-length copy).
UBSAN_RELAX=""
case "$SANITIZER_FLAGS" in *undefined*) UBSAN_RELAX="-fno-sanitize=shift-exponent,signed-integer-overflow,nonnull-attribute";; esac
FLAGS="-O1 $SANITIZER_FLAGS $UBSAN_RELAX $COV_FLAGS $DEBUG_FLAGS"

# Upstream's CMakeLists adds -march=native unless $CI is set: that would make the image crash with
# SIGILL on any fuzzing host with a smaller instruction set, so build as upstream's CI does.
export CI=1

# Upstream requires jemalloc on Linux (src-core/CMakeLists.txt). A second malloc implementation
# under ASan only hides heap bugs, so point the jemalloc find-module at libdl instead (headers are
# still found, nothing in SatDump calls the jemalloc API).
#
# ANALOG and DVB are on although no target starts in them: loadPipelines (src-core/pipeline/pipeline.cpp)
# drops a pipeline unless every one of its modules is registered, so noaa_apt needs noaa_apt_demod
# (analog_support) and geonetcast needs dvbs2_demod (dvb_support), even at a later input level.
#
# `build` is gitignored by upstream's .gitignore, so `git clean -ffdX` removes it.
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=None \
  -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DBUILD_GUI=OFF -DBUILD_OPENCL=OFF -DBUILD_OPENMP=OFF -DENABLE_CRASHDUMP=OFF \
  -DENABLE_INSTALL=OFF -DENABLE_I18N=OFF \
  -DJEMALLOC_LIBRARY="$($CC -print-file-name=libdl.so.2)" \
  -DPLUGINS_ALL=OFF -DPLUGIN_NOAA_METOP=ON -DPLUGIN_METEOR=ON -DPLUGIN_PROBA=ON -DPLUGIN_JPSS=ON \
  -DPLUGIN_INMARSAT=ON -DPLUGIN_FY2=ON -DPLUGIN_FY3=ON -DPLUGIN_GEONETCAST=ON -DPLUGIN_EOS=ON \
  -DPLUGIN_ANALOG=ON -DPLUGIN_DVB=ON
cmake --build build -j"$MAYHEM_JOBS"

# Second tree for the xRIT (GOES/Elektro/GK2A) and first-party targets. Those plugins link
# xrit_support.so, itself a plugin, and every plugin defines the exported SATDUMP_ABI_VERSION
# (PLUGIN_LOADER in src-core/core/plugin.h), so loading them makes ASan abort initSatDump() with an
# odr-violation before any input runs. `-mllvm -asan-globals=0` stops ASan instrumenting (and
# registering) globals in this tree only, so there is no ODR check here; heap/stack/use-after-free
# checks and UBSan stay on. The targets in the main tree above keep global-overflow detection.
# UBSan `alignment` is also relaxed in this tree only: gk2a_lrit_data_decoder opens a zip through
# miniz (src-core/libs/miniz/miniz_zip.c:568 MZ_READ_LE32), which reads unaligned 32-bit words on
# purpose (MINIZ_USE_UNALIGNED_LOADS_AND_STORES on x86) and fires on every input, the empty one too.
# It lives in mayhem/build/xrit (ignored by upstream's `build` .gitignore pattern), NOT under build/:
# upstream globs ${PROJECT_BINARY_DIR}/satdump_varst.cpp with GLOB_RECURSE, so a tree nested in build/
# would add its own satdump_varst.cpp to the main tree on a re-run (duplicate symbols).
XB=mayhem/build/xrit
XRIT_FLAGS="$FLAGS"
case "$SANITIZER_FLAGS" in *address*) XRIT_FLAGS="$XRIT_FLAGS -mllvm -asan-globals=0";; esac
case "$SANITIZER_FLAGS" in *undefined*) XRIT_FLAGS="$XRIT_FLAGS -fno-sanitize=alignment";; esac
cmake -S . -B "$XB" \
  -DCMAKE_BUILD_TYPE=None \
  -DCMAKE_C_FLAGS="$XRIT_FLAGS" -DCMAKE_CXX_FLAGS="$XRIT_FLAGS" \
  -DBUILD_GUI=OFF -DBUILD_OPENCL=OFF -DBUILD_OPENMP=OFF -DENABLE_CRASHDUMP=OFF \
  -DENABLE_INSTALL=OFF -DENABLE_I18N=OFF \
  -DJEMALLOC_LIBRARY="$($CC -print-file-name=libdl.so.2)" \
  -DPLUGINS_ALL=OFF -DPLUGIN_XRIT=ON -DPLUGIN_GOES=ON -DPLUGIN_ELEKTRO_ARKTIKA=ON -DPLUGIN_GK2A=ON \
  -DPLUGIN_FIRSTPARTY_SUPPORT=ON
cmake --build "$XB" -j"$MAYHEM_JOBS"

# Compile flags for code that includes SatDump headers: take them from the compile line CMake used
# for the CLI's main.cpp (include dirs + defines), dropping its optimisation/sanitizer flags.
HARNESS_CXXFLAGS=$(python3 - <<'PY'
import json, shlex
cmds = json.load(open("build/compile_commands.json"))
for c in cmds:
    if c["file"].endswith("src-cli/main.cpp"):
        args = shlex.split(c["command"]) if "command" in c else c["arguments"]
        # -isystem takes a separate argument
        out, it = [], iter(args[1:])
        for a in it:
            if a == "-isystem":
                out += [a, next(it)]
            elif a.startswith(("-I", "-D", "-std=")):
                out.append(a)
        print(" ".join(shlex.quote(a) for a in out))
        break
PY
)
[ -n "$HARNESS_CXXFLAGS" ] || { echo "could not find src-cli/main.cpp in compile_commands.json" >&2; exit 1; }

eval "HARR=($HARNESS_CXXFLAGS)"
OBJ=build/mayhem-harness
mkdir -p "$OBJ"
HFLAGS="-O1 $SANITIZER_FLAGS $DEBUG_FLAGS"
LINK="-Lbuild -lsatdump_core -Wl,-rpath,$SRC/build"
$CC $HFLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/standalone_main.o"
$CXX $HFLAGS -c mayhem/lsan_off.cc -o "$OBJ/lsan_off.o"

build_harness() { # name source [extra -D...]
  local name="$1" srcf="$2"; shift 2
  $CXX $HFLAGS $COV_FLAGS "${HARR[@]}" "-DSATDUMP_FUZZ_SRC=\"$SRC\"" "$@" -c "$srcf" -o "$OBJ/$name.o"
  $CXX $HFLAGS $LIB_FUZZING_ENGINE "$OBJ/$name.o" "$OBJ/lsan_off.o" $LINK $XLINK -o "$SRC/$name"
  $CXX $HFLAGS "$OBJ/$name.o" "$OBJ/standalone_main.o" "$OBJ/lsan_off.o" $LINK $XLINK -o "$SRC/$name-standalone"
}
XLINK=""

P=mayhem/harnesses/fuzz_pipeline.cpp
# NA = skip the products-processing stage (see FUZZ_NO_AUTOPROCESS in the harness): for these
# pipelines it is a seconds-per-input georeference fit that would starve the instrument readers.
NA=-DFUZZ_NO_AUTOPROCESS=1
build_harness fuzz_pipeline_metop_ahrpt_cadu      $P $NA -DFUZZ_PIPELINE='"metop_ahrpt"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_fy3d_ahrpt_cadu       $P $NA -DFUZZ_PIPELINE='"fengyun3_d_ahrpt"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_aqua_db_cadu          $P $NA -DFUZZ_PIPELINE='"aqua_db"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_inmarsat_stdc_frm     $P -DFUZZ_PIPELINE='"inmarsat_std_c"' -DFUZZ_LEVEL='"frm"'
build_harness fuzz_pipeline_fengyun_svissr        $P -DFUZZ_PIPELINE='"fengyun_svissr"' -DFUZZ_LEVEL='"svissr"'
build_harness fuzz_pipeline_noaa_apt_wav          $P -DFUZZ_PIPELINE='"noaa_apt"' -DFUZZ_LEVEL='"audio_wav"'
build_harness fuzz_pipeline_geonetcast_bbframe    $P -DFUZZ_PIPELINE='"geonetcast"' -DFUZZ_LEVEL='"bbframe"'
build_harness fuzz_pipeline_meteor_lrpt_80k_soft  $P -DFUZZ_PIPELINE='"meteor_m2-x_lrpt_80k"' -DFUZZ_LEVEL='"soft"'
build_harness fuzz_pipeline_noaa_hrpt_frames      $P -DFUZZ_PIPELINE='"noaa_hrpt"' -DFUZZ_LEVEL='"frames"'
build_harness fuzz_pipeline_meteor_lrpt_cadu      $P -DFUZZ_PIPELINE='"meteor_m2-x_lrpt"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_proba1_cadu           $P -DFUZZ_PIPELINE='"proba1_dump"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_npp_hrd_cadu          $P -DFUZZ_PIPELINE='"npp_hrd"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_product                        mayhem/harnesses/fuzz_product.cpp
build_harness fuzz_load_img                       mayhem/harnesses/fuzz_load_img.cpp
build_harness fuzz_dbf                            mayhem/harnesses/fuzz_shapefile.cpp -DFUZZ_DBF=1
build_harness fuzz_shapefile                      mayhem/harnesses/fuzz_shapefile.cpp

# xRIT / first-party targets: linked against, and loading their plugins from, the mayhem/build/xrit tree.
LINK="-L$XB -lsatdump_core -Wl,-rpath,$SRC/$XB"
X="-DFUZZ_LIBDIR=\"/$XB/\""
build_harness fuzz_pipeline_goes_hrit_cadu        $P "$X" -DFUZZ_PIPELINE='"goes_hrit"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_elektro_lrit_cadu     $P "$X" -DFUZZ_PIPELINE='"elektro_lrit"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_gk2a_lrit_cadu        $P "$X" -DFUZZ_PIPELINE='"gk2a_lrit"' -DFUZZ_LEVEL='"cadu"'
build_harness fuzz_pipeline_goes_gvar             $P "$X" -DFUZZ_PIPELINE='"goes_gvar"' -DFUZZ_LEVEL='"gvar"'
XLINK="-L$XB/plugins -lfirstparty_support -Wl,-rpath,$SRC/$XB/plugins"
build_harness fuzz_prodisc mayhem/harnesses/fuzz_prodisc.cpp "$X" -Iplugins/firstparty_support -Iplugins/xrit_support
XLINK=""
LINK="-Lbuild -lsatdump_core -Wl,-rpath,$SRC/build"

# Functional oracle: known-answer checks against the built core (run by mayhem/test.sh).
build_harness_selftest() {
  $CXX $HFLAGS "${HARR[@]}" -c mayhem/harnesses/selftest.cpp -o "$OBJ/selftest.o"
  $CXX $HFLAGS "$OBJ/selftest.o" "$OBJ/lsan_off.o" $LINK -o "$SRC/satdump_selftest"
}
build_harness_selftest

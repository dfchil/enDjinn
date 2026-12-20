#!/bin/sh
# Writes the splash's AICAflow sound, addons/aicaflow/enj_splash_sound_assets.c
# and .h, with tools/splash/splash_sound.c:
#
#   tools/splash/splash_sound.sh AICAFLOW_DIR
#
# AICAFLOW_DIR is an AICAflow checkout with its dependencies fetched (make
# dependencies there, or set AICAFORGE_DIR): the event compiler is
# AICAforge's, the arrays are written by AICAflow's
# driver/splash/tools/embed_assets.py. Needs a host C
# compiler (CC, default cc) and python3. Run it from enDjinn's root.
set -eu

afx=${1:?usage: tools/splash/splash_sound.sh AICAFLOW_DIR}
forge=${AICAFORGE_DIR:-$afx/dependencies/AICAforge}
format=$forge/dependencies/AICAflow/driver/format
out=build/splash-sound
mkdir -p "$out"

${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -I"$format/include" -I"$forge/src" \
  tools/splash/splash_sound.c "$forge/src/afx_compile_c.c" "$format/src/codec.c" -lm -o "$out/splash_sound"
"$out/splash_sound" "$out/splash.afb" "$out/splash.afx"
python3 "$afx/driver/splash/tools/embed_assets.py" --prefix enj_splash_sound \
  --generator tools/splash/splash_sound.c --remake tools/splash/splash_sound.sh \
  "$out/splash.afb" "$out/splash.afx" \
  addons/aicaflow/enj_splash_sound_assets.c addons/aicaflow/enj_splash_sound_assets.h

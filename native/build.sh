#!/bin/sh
# Builds the snow: build.sh OUTPUT
set -e
to=$(realpath "$1")
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
viewporter=$(pkg-config --variable=pkgdatadir wayland-protocols)/stable/viewporter/viewporter.xml
xdg=$(pkg-config --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml
wayland-scanner client-header wlr-layer-shell-unstable-v1.xml "$out/layer-shell.h"
wayland-scanner private-code wlr-layer-shell-unstable-v1.xml "$out/layer-shell.c"
wayland-scanner private-code "$xdg" "$out/xdg-shell.c"
wayland-scanner client-header "$viewporter" "$out/viewporter.h"
wayland-scanner private-code "$viewporter" "$out/viewporter.c"
gcc -O3 -march=native -ffast-math -fno-finite-math-only -Wall -Wno-unused -I"$out" -I. -o "$out/snow" main.c "$out"/*.c \
  $(pkg-config --cflags --libs wayland-client wayland-egl egl glesv2 json-c) -lm
mv "$out/snow" "$to"

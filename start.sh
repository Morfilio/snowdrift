#!/bin/bash
# Runs the snow on one screen: start.sh OUTPUT. Builds it first when there is no
# build of the source as it is now, which is on the first run and after updates.
cd "$(dirname "$(realpath "$0")")" || exit 1
builds=${XDG_CACHE_HOME:-$HOME/.cache}/io.github.morfilio.snowdrift
snow=$builds/snow-$(cat native/* | sha256sum | cut -c1-16)

tell() {
  # Once per login, however many screens there are.
  local told=${XDG_RUNTIME_DIR:-$builds}/snowdrift-told
  [[ -e $told ]] || omarchy-notification-send "Snowdrift" "$1"
  touch "$told"
  echo "snowdrift: $1" >&2
  exit 1
}

mkdir -p "$builds" || exit 1
exec 9> "$builds/lock"
flock 9
if [[ ! -x $snow ]]; then
  missing=()
  command -v gcc > /dev/null || missing+=(gcc)
  command -v wayland-scanner > /dev/null || missing+=(wayland)
  if command -v pkg-config > /dev/null; then
    for package in wayland-protocols json-c egl:libglvnd; do
      pkg-config --exists "${package%:*}" || missing+=("${package#*:}")
    done
  else
    missing+=(pkgconf)
  fi
  (( ${#missing[@]} == 0 )) || tell "Install ${missing[*]}, then restart the shell"
  native/build.sh "$snow.new" > "$builds/build.log" 2>&1 || tell "Could not be built, see $builds/build.log"
  rm -f "$builds"/snow-????????????????
  mv "$snow.new" "$snow"
fi
flock -u 9
exec 9>&-
exec "$snow" "$1"

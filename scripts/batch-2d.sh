#!/bin/sh

cmd="openscad"
[ -x "./openscad" ] && cmd="./openscad"
[ -x "./OpenSCAD.app/Contents/MacOS/OpenSCAD" ] && cmd="./OpenSCAD.app/Contents/MacOS/OpenSCAD"

mkdir -p output || exit 1
status=0
set -- tests/data/dxf/*.dxf
[ -f "$1" ] || { echo "No DXF inputs found" >&2; exit 1; }
for f do
  name=${f##*/}
  printf '%s\n' "$name"
  escaped=$(printf '%s' "$f" | sed 's/["\\]/\\&/g')
  printf 'import("%s");\n' "$escaped" | "$cmd" -o "output/$name" - || status=1
done
exit "$status"

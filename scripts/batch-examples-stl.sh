#!/bin/sh

script_dir=$(dirname "$0")

status=0
for f in examples/*.scad examples/*/*.scad; do
  [ -f "$f" ] || continue
  relative=${f#examples/}
  output="output/${relative%.scad}.stl"
  mkdir -p "$(dirname "$output")" || exit 1
  echo "$relative"
  "$script_dir/create-stl.sh" "$f" "$output" || status=1
done
exit "$status"

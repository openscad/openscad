// linear_extrude(segments=...) with valid and invalid values.
// Values below 0 are clamped to 0 with a warning; non-integers are truncated, like slices=.
// Non-finite and non-number values are ignored with a warning.
for (s = [undef, -1, 0, 2.5, 8, 1/0, -1/0, 0/0, "8", true, [8], [1:3]]) {
  echo(segments = s);
  linear_extrude(height = 1, segments = s) square(1);
}

// slices= below 1 is clamped to 1 with a warning.
for (s = [-1, 0, 1]) {
  echo(slices = s);
  linear_extrude(height = 1, slices = s, twist = 10) square(1);
}

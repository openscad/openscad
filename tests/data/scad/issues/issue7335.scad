// Edge-touching union inside minkowski() triggers an internal Manifold
// exception whose catch block logs a warning before Nef fallback (#7335).
minkowski() {
  union() {
    cube();
    translate([1, 1, 0]) cube();
  }
  sphere(0.1, $fn = 8);
}

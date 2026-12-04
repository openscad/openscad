// Issue #5862: Convex rotate_extrude() solid should not hardcode convex = false,
// avoiding unnecessary CGAL convex_decomposition_3() and applyUnion3D() failures.
minkowski() {
  cube(1);
  rotate_extrude($fn = 16)
    intersection() {
      circle(r = 10, $fn = 16);
      translate([0, -10]) square(20);
    }
}




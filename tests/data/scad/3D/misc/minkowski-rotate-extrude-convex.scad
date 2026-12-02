// Issue #5862: Convex rotate_extrude() solid should not hardcode convex = false,
// avoiding unnecessary CGAL convex_decomposition_3() and applyUnion3D() failures.
module convex_base() {
  polyhedron(
    points = [
      [-10, 0, 0], [10, 0, 0], [5e-11, 10, 0], [0, 3, 10],
      [1e-11, 0, 0], [1e-10, 0, 0], [5e-11, 1e-3, 0]
    ],
    faces = [
      [0, 4, 2], [4, 6, 2], [4, 5, 6], [5, 2, 6], [5, 1, 2],
      [0, 3, 4], [4, 3, 5], [5, 3, 1], [1, 3, 2], [2, 3, 0]
    ]
  );
}

minkowski() {
  cube(1);
  rotate_extrude($fn = 16)
    intersection() {
      circle(r = 10, $fn = 16);
      translate([0, -10]) square(20);
    }
  convex_base();
}



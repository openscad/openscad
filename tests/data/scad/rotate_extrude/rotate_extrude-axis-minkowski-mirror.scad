// Minkowski sum with a mirrored rotate_extrude() touching the axis. Manifold's minkowski()
// failed on its zero-area triangles and fell back to CGAL.
minkowski() {
  cube(1);
  mirror([1, 0, 0]) rotate_extrude($fn = 4) polygon(points = [[0, 10], [10, 0], [0, -10]]);
}

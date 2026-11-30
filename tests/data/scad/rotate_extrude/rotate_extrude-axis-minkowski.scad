// Minkowski sum with a rotate_extrude() touching the axis. Its zero-area triangles made
// Manifold's minkowski() fall back to CGAL, which discarded facets.
minkowski() {
  cube(1);
  rotate_extrude($fn = 6) polygon(points = [[0, 10], [4, 10], [10, 0], [2, -9], [0, -10]]);
}

// The vertices on the axis are shared by all rings, and no zero-area triangles are created:
// this must be an octahedron with 6 vertices and 8 triangles.
rotate_extrude($fn = 4) polygon(points = [[0, 10], [10, 0], [0, -10]]);

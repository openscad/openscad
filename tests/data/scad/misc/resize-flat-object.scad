// A flat object can't be resized in the direction it is flat in: it is left
// unchanged with a warning, rather than getting nan coordinates.
resize([10, 10, 10]) polyhedron([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]]);

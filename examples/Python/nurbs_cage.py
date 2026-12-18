from openscad import *

# The polyhedron is the control cage of a smooth surface. nurbs={...} only
# lists what differs from the defaults: edges are smooth unless a crease says
# otherwise ("sharp", "smooth" or a number: larger = tighter rounding).

pts = [[0, 0, 0], [60, 0, 0], [60, 40, 0], [0, 40, 0],
       [0, 0, 20], [60, 0, 20], [60, 40, 20], [0, 40, 20]]
fcs = [[0, 1, 2, 3], [4, 5, 1, 0], [7, 6, 5, 4],
       [5, 6, 2, 1], [6, 7, 3, 2], [7, 4, 0, 3]]

# 1) Sharp box, only the top edge 5-6 is rounded
one_edge = polyhedron(pts, fcs, nurbs={
    "default_crease": "sharp",
    "crease": {(5, 6): "smooth"},
})

# 2) Pillow: semi-sharp edges, flat sharp bottom, one heavier corner (weight).
#    fn/fa/fs choose the mesh density, "level" (1..6) would fix it.
pillow = polyhedron(pts, fcs, fn=64, nurbs={
    "default_crease": 2,
    "crease": {(0, 1): "sharp", (1, 2): "sharp", (2, 3): "sharp", (3, 0): "sharp"},
    "weight": {6: 3},
})

# 3) Everything smooth: the classic Catmull-Clark blob
blob = polyhedron(pts, fcs, nurbs={"level": 4})

show([one_edge, pillow.translate([80, 0, 0]), blob.translate([160, 0, 0])])

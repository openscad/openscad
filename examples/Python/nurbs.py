from openscad import *

# A box cage: 8 points, 6 quad faces (polyhedron orientation).
def box_cage(x, y, z):
    points = [[0, 0, 0], [x, 0, 0], [x, y, 0], [0, y, 0],
              [0, 0, z], [x, 0, z], [x, y, z], [0, y, z]]
    faces = [[0, 1, 2, 3], [4, 5, 1, 0], [7, 6, 5, 4],
             [5, 6, 2, 1], [6, 7, 3, 2], [7, 4, 0, 3]]
    return points, faces

pts, fcs = box_cage(60, 40, 20)

# 1) Sharp box, only the top edge 5-6 is smooth
one_edge = polyhedron(pts, fcs, nurbs={
    "default_crease": "sharp",
    "crease": {(5, 6): "smooth"},
})

# 2) Pillow: all edges semi-sharp, bottom edges sharp, one heavier corner.
#    Mesh density: fn/fa/fs set the segments for a quarter circle on the
#    longest cage edge, each doubling adds one subdivision level (fn wins over
#    fa/fs). For a fixed density set "level" (1..6) inside nurbs instead.
pillow = polyhedron(pts, fcs, fn=64, nurbs={
    "default_crease": 2,
    "crease": {(0, 1): "sharp", (1, 2): "sharp", (2, 3): "sharp", (3, 0): "sharp"},
    "weight": {6: 3},
})

# 3) Fully smooth cage: the classic Catmull-Clark blob
blob = polyhedron(pts, fcs, nurbs={"level": 4})

show([one_edge, pillow.translate([80, 0, 0]), blob.translate([160, 0, 0])])

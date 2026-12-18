from openscad import *

# Expert level: get the NURBS patches of a nurbs polyhedron, change control
# points, build them again with nurbs_surface() and weld with concat().

# Sharp box: stays exactly a box
body = polyhedron(
    [[0,0,0],[60,0,0],[60,40,0],[0,40,0],[0,0,20],[60,0,20],[60,40,20],[0,40,20]],
    [[0,1,2,3],[4,5,1,0],[7,6,5,4],[5,6,2,1],[6,7,3,2],[7,4,0,3]],
    nurbs={"default_crease": "sharp"})

patches = body.nurbs_patches()
for p in patches:
    if p["face"] == 2:                      # face 2 = top
        for row in p["ctrl"]:
            for c in row:
                if abs(c[0] - 30) <= 10 and abs(c[1] - 20) <= 10:
                    c[2] += 5               # raise the middle of the top face

show(concat([nurbs_surface(**p) for p in patches]))

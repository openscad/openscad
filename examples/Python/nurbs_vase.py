from openscad import *
from math import cos, sin, radians

# A vase from 10 rings of 8 points: up the outside, over the lip, down the
# inside. The rings are the control cage, nurbs= makes it smooth.
rings = [  # radius, height
    (18, 0), (26, 20), (22, 45), (11, 65), (15, 80),   # outside, bottom to lip
    (12, 80), (8, 65), (19, 45), (23, 20), (15, 5),    # inside, lip to floor
]
n = 8

pts = [[r * cos(radians(360 * i / n)), r * sin(radians(360 * i / n)), z]
       for r, z in rings for i in range(n)]

faces = [list(range(n))]                                   # outer bottom
for k in range(len(rings) - 1):                            # walls between rings
    for i in range(n):
        j = (i + 1) % n
        faces.append([k * n + i, (k + 1) * n + i, (k + 1) * n + j, k * n + j])
last = (len(rings) - 1) * n
faces.append([last + i for i in reversed(range(n))])       # inner floor

vase = polyhedron(pts, faces, nurbs={
    "crease": {(i, (i + 1) % n): "sharp" for i in range(n)},  # crisp foot
    "level": 3,
})
show(vase)

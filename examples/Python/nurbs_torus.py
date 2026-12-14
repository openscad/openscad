from openscad import *
from math import sqrt

# The classic exact NURBS circle: degree 2, 9 control points on a square,
# weights 1 and sqrt(2)/2, knots doubled at the quarter points.
# A torus is this circle swept around another one: both are exact, so the
# surface is an exact torus, not an approximation.
R, r = 30, 10
w = sqrt(0.5)
c = [[1, 0], [1, 1], [0, 1], [-1, 1], [-1, 0], [-1, -1], [0, -1], [1, -1], [1, 0]]
cw = [1, w, 1, w, 1, w, 1, w, 1]
knots = [0, 0, 0, 0.25, 0.25, 0.5, 0.5, 0.75, 0.75, 1, 1, 1]

torus = nurbs_surface(
    ctrl=[[[a[0] * (R + r * b[0]), a[1] * (R + r * b[0]), r * b[1]] for a in c] for b in c],
    weights=[[wa * wb for wb in cw] for wa in cw],
    knots_u=knots, knots_v=knots,
    degree=2, segments=8)

# The surface closes on itself: concat() welds the seams into a solid
show(concat(torus))

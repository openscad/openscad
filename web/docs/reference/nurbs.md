# NURBS Surfaces

PythonSCAD can turn a coarse `polyhedron` into a smooth, free-form surface. You model a
rough "cage" of points and faces, and PythonSCAD computes the smooth surface that this
cage controls. Mathematically this is a bicubic NURBS / Catmull-Clark subdivision
surface, the same kind of surface that Rhino SubD, Blender subdivision or Fusion T-splines
produce.

There are three levels. Pick the one you need; you never have to touch the next one.

| Level | You write | Good for |
|-------|-----------|----------|
| [1. Round a cage](#level-1-round-a-cage) | `polyhedron(..., nurbs={...})` | Rounding edges, organic shapes from a few points |
| [2. Fine control](#level-2-fine-control) | more keys in the same `nurbs` dict | Tighter or softer edges, corners, weights, resolution, exactness |
| [3. Edit the NURBS patches](#level-3-edit-the-nurbs-patches) | `nurbs_patches()`, `nurbs_surface()` | Direct access to control points, weights and knots |

With the [exact geometry](exact-geometry.md) feature turned on, all three levels export to
STEP as true B-spline surfaces, see [STEP export](#step-export).

## Level 1: Round a cage

Add `nurbs={...}` to a `polyhedron`. The points and faces are no longer the final shape
but the control cage of a smooth surface. Inside the dict you only write what differs
from the defaults, and the default is: **every edge is smooth**.

**Syntax:**

=== "Python"

    ```python
    polyhedron(points, faces, nurbs={...}, fn=0, fa=12, fs=2)
    ```

Each edge is addressed by the indices of its two points, e.g. `(5, 6)`. Its value is
`"smooth"` or `"sharp"`; `"default_crease"` sets the value of all edges that are not
listed.

**Example:** a box where only one edge is rounded, and the same cage fully smooth.

=== "Python"

    ```python
    from pythonscad import *

    pts = [[0, 0, 0], [60, 0, 0], [60, 40, 0], [0, 40, 0],
           [0, 0, 20], [60, 0, 20], [60, 40, 20], [0, 40, 20]]
    fcs = [[0, 1, 2, 3], [4, 5, 1, 0], [7, 6, 5, 4],
           [5, 6, 2, 1], [6, 7, 3, 2], [7, 4, 0, 3]]

    # all edges sharp, only the top edge between point 5 and 6 is rounded
    one_edge = polyhedron(pts, fcs, nurbs={
        "default_crease": "sharp",
        "crease": {(5, 6): "smooth"},
    })

    # nothing sharp: the whole cage becomes one smooth blob
    blob = polyhedron(pts, fcs, nurbs={})

    show([one_edge, blob.translate([80, 0, 0])])
    ```

The surface lies **inside** the cage: points pull the surface towards them, but it does
not pass through them. Sharp edges stay exactly where they are.

!!! tip "Building a good cage"
    - Use **quads** (4-point faces) wherever possible. Triangles and larger polygons
      work, but they are the spots where the surface is less regular.
    - All faces must be ordered the same way: **clockwise when seen from outside**,
      like a normal OpenSCAD polyhedron. Mixed orientation is reported as an error; a
      cage that is completely the other way round is turned around automatically.
    - Few points are better than many. A vase needs only a few rings of 8 points, see
      `examples/Python/nurbs_vase.py`.

## Level 2: Fine control

The same `nurbs` dict accepts more keys. Again you only write what you need.

| Key | Value | Default | Meaning |
|-----|-------|---------|---------|
| `default_crease` | `"smooth"`, `"sharp"` or a number | `"smooth"` | Sharpness of all edges not listed in `crease` |
| `crease` | `{(i, j): sharpness}` | — | Sharpness per edge |
| `corner` | `[i, ...]` | — | Points that stay sharp corners, even if their edges are smooth |
| `weight` | `{i: w}` | `1` | Rational weight per point: `w > 1` pulls the surface closer, `w < 1` lets it go |
| `level` | `1` ... `6` | `0` | Mesh refinement for preview and STL. `0` means: derive it from `fn`, `fa`, `fs` |
| `exact` | `True` / `False` | `False` | Raise an error if the surface cannot be represented exactly as NURBS |
| `degree` | `3` | `3` | Only bicubic surfaces are supported |

**Semi-sharp edges.** Instead of `"smooth"` or `"sharp"` an edge can get a number. The
larger the number, the tighter the rounding: as a rule of thumb the rounding is about
`2^-s` of the edge length wide. `0` is smooth, `"sharp"` is infinitely sharp.

**Resolution.** `fn`, `fa` and `fs` work like for circles: they set how many segments
the longest cage edge gets. `level` sets the refinement directly instead; every level
splits each face into four. Resolution only affects the mesh, not the mathematical
surface.

**Example:** a pillow with a flat, sharp bottom and one heavier corner.

=== "Python"

    ```python
    from pythonscad import *

    pts = [[0, 0, 0], [60, 0, 0], [60, 40, 0], [0, 40, 0],
           [0, 0, 20], [60, 0, 20], [60, 40, 20], [0, 40, 20]]
    fcs = [[0, 1, 2, 3], [4, 5, 1, 0], [7, 6, 5, 4],
           [5, 6, 2, 1], [6, 7, 3, 2], [7, 4, 0, 3]]

    pillow = polyhedron(pts, fcs, fn=64, nurbs={
        "default_crease": 2,                     # all edges semi-sharp
        "crease": {(0, 1): "sharp", (1, 2): "sharp",
                   (2, 3): "sharp", (3, 0): "sharp"},  # flat bottom
        "weight": {6: 3},                        # pull towards point 6
    })
    pillow.show()
    ```

**Exactness.** Wherever the cage is regular (quads, 4 edges at every point, no crease
nearby), the surface is an exact NURBS surface. Around other points, e.g. the corner of a
box where 3 edges meet, it can only be approximated very closely. PythonSCAD prints a
note in the console when this happens; with `"exact": True` it raises an error that
names the points instead.

## Level 3: Edit the NURBS patches

For full control you can work with the NURBS surface itself: its control points,
weights and knot vectors.

**Syntax:**

=== "Python"

    ```python
    patches = obj.nurbs_patches(level=0, segments=8)
    surface = nurbs_surface(ctrl, weights=None, knots_u=None, knots_v=None,
                            degree=3, segments=8)
    ```

`nurbs_patches()` returns the surface of a `polyhedron(..., nurbs=...)` as a list of
patches. Each patch is a dict that can be passed straight back to `nurbs_surface()`:

| Key | Meaning |
|-----|---------|
| `face` | Index of the cage face this patch belongs to |
| `degree` | `(3, 3)` |
| `ctrl` | Control points, `ctrl[i][j]` with `i` along u and `j` along v |
| `weights` | Weights, same shape as `ctrl` |
| `knots_u`, `knots_v` | Knot vectors |
| `exact` | `True` if the patch is an exact piece of the surface |
| `segments` | Mesh resolution per patch edge |

`level` sets how fine the patches are (default: the `level` of the cage, otherwise 2);
every level splits each face into four smaller patches. `nurbs_surface()` builds one patch; `concat()` welds patches into
one watertight object.

**Example:** an exact box that gets a bump on its top face.

=== "Python"

    ```python
    from pythonscad import *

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

    concat([nurbs_surface(**p) for p in patches]).show()
    ```

!!! note "Keeping it watertight"
    Neighbouring patches share their border control points. The object stays closed if
    you either move only **inner** control points, or move points by a rule that
    depends only on their **position** (as above): a shared point then moves the same
    way in both patches.

`nurbs_surface()` also works on its own, with any degree, knot vector and weights.
**Example:** the classic exact NURBS circle (degree 2, weights `1` and `√2/2`) swept
around a second circle gives an exact torus.

=== "Python"

    ```python
    from pythonscad import *
    from math import sqrt

    R, r = 30, 10
    w = sqrt(0.5)
    c = [[1, 0], [1, 1], [0, 1], [-1, 1], [-1, 0], [-1, -1], [0, -1], [1, -1], [1, 0]]
    cw = [1, w, 1, w, 1, w, 1, w, 1]
    knots = [0, 0, 0, 0.25, 0.25, 0.5, 0.5, 0.75, 0.75, 1, 1, 1]

    torus = nurbs_surface(
        ctrl=[[[a[0] * (R + r * b[0]), a[1] * (R + r * b[0]), r * b[1]] for a in c]
              for b in c],
        weights=[[wa * wb for wb in cw] for wa in cw],
        knots_u=knots, knots_v=knots, degree=2, segments=8)

    concat(torus).show()   # concat() closes the seams
    ```

Without `knots_u` / `knots_v` the knots are clamped and uniform, without `weights` all
weights are 1. Neighbouring surfaces need the same `segments` to weld.

## STEP export

With the experimental [exact geometry](exact-geometry.md) feature (`--enable=occt`),
NURBS objects are written to STEP as true B-spline surfaces instead of triangles:

- `polyhedron(..., nurbs=...)` becomes a solid. Regular regions of the cage become
  **one** large B-spline surface each, whose control points are the cage points. Small
  patches are only used around irregular points. Flat areas become planes.
- `nurbs_surface()` becomes one B-spline face; a surface that closes on itself (like
  the torus) becomes a solid on its own.
- `concat()` of NURBS surfaces sews them into one solid.

The preview and all mesh exports (STL, 3MF, ...) are unchanged.

## Examples

The examples menu contains four complete files under *Python*:

| File | Shows |
|------|-------|
| `nurbs_cage.py` | Rounding a box cage: one edge, pillow, smooth blob |
| `nurbs_vase.py` | A vase with wall thickness from 10 rings of 8 points |
| `nurbs_torus.py` | The exact rational torus with `nurbs_surface()` |
| `nurbs_patches.py` | Level 3: a bump on the top face via `nurbs_patches()` |

## Limits

- `nurbs_patches()` needs the polyhedron itself, before any transformation: get the
  patches first, then move or rotate the result.
- Only bicubic cages (`degree` 3). `nurbs_surface()` accepts any degree.
- `nurbs=` is available in Python only, not in the OpenSCAD language.

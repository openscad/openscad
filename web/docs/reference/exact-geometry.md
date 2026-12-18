# Exact Geometry (OpenCASCADE)

PythonSCAD normally works with triangle meshes: a sphere is a polyhedron with a few
hundred flat facets, and a STEP export of it contains exactly those facets. With the
optional [OpenCASCADE](https://dev.opencascade.org/) integration, PythonSCAD
additionally keeps the **exact** shape of what you model, as a boundary
representation (B-Rep) like a CAD kernel does, and writes that to STEP: a sphere becomes
one true spherical surface, a drilled hole a true cylinder.

!!! warning "Experimental"
    The integration is an experimental feature. It is only available in builds made with
    `-DENABLE_OCCT=ON` (the official downloads do not include it yet), and it is off by
    default; see [Enabling it](#enabling-it).

## What it is good for

- **CAD exchange.** FreeCAD, Fusion, SolidWorks, Onshape and other CAD programs open the
  STEP file as real geometry: faces can be selected, measured, filleted or used as
  references for constraints, instead of a pile of triangles.
- **Machining.** CAM software can follow true arcs and cylinders, e.g. for a bore or a
  pocket, instead of many short line segments.
- **Precision.** Dimensions are exact: a 10 mm bore is 10 mm everywhere, independent of
  `fn`, `fa` and `fs`.
- **Smaller, cleaner files.** `sphere(10) - cube(10)` is written as 4 faces (3 planar,
  1 spherical) instead of hundreds of triangles.
- **Importing CAD parts.** STEP files from other CAD programs are read through
  OpenCASCADE as well and stay exact when you combine them with your own model and
  export again.

Everything else stays as it is: the preview, the render and every mesh export (STL, 3MF,
OFF, ...) use the very same mesh as without the integration. The exact shape is carried
alongside the mesh and is only evaluated when a STEP file is written.

## Enabling it

1. Build PythonSCAD with OpenCASCADE (see [Building](../building.md)):

    ```bash
    cmake -DENABLE_OCCT=ON ..
    ```

    The development packages are

    | System | Packages |
    |--------|----------|
    | Debian / Ubuntu | `libocct-foundation-dev libocct-modeling-data-dev libocct-modeling-algorithms-dev libocct-data-exchange-dev` |
    | Fedora | `opencascade-devel` |
    | Arch | `opencascade` |
    | macOS (Homebrew) | `opencascade` |
    | Windows (MSYS2) | `mingw-w64-ucrt-x86_64-opencascade` |

2. Turn on the experimental feature **occt**: in the GUI under
   *Preferences → Features*, or on the command line with `--enable=occt`:

    ```bash
    pythonscad --enable=occt -o part.step part.py
    ```

    Switching the feature in the GUI clears the geometry caches, so the next render
    picks it up.

## What stays exact

| Modeling step | Exact result |
|---------------|--------------|
| `sphere`, `cube`, `cylinder` (also cones and frustums) | sphere, box, cylinder or cone |
| `polyhedron` | one planar face per polyhedron face; coplanar neighbours are merged, non-planar faces are split into triangles, cavities (an inner shell wound the other way round) are kept |
| `square`, `circle`, `polygon` and their 2D booleans and transformations | exact 2D profiles |
| `linear_extrude` (also with a uniform `scale`, giving cones and frustums) | prism or cone |
| `rotate_extrude` (full or partial) | surfaces of revolution, e.g. a torus |
| `translate`, `rotate`, `mirror`, uniform `scale`, `multmatrix` | moved exactly |
| non-uniform `scale` | exact as well (curved faces become B-spline surfaces) |
| `union`, `difference`, `intersection` (also `|`, `-`, `&`) | exact booleans, with the Manifold and the CGAL backend |
| STEP import | the imported solids |
| `polyhedron(..., nurbs=...)`, `nurbs_surface()` and `concat()` of them | B-spline surfaces, see [NURBS Surfaces](nurbs.md#step-export) |

Anything not in this table produces a mesh only, for example `hull`, `minkowski`,
`offset`, `text`, `roof`, `linear_extrude` with `twist` or a non-uniform `scale`, and
imported meshes (STL, OBJ, ...). A boolean with such a child is exported as a mesh as a
whole: the STEP file never mixes exact and faceted parts.

### Explicit `fn` means facets

A `cylinder` or `circle` with an explicitly given segment count is taken literally: the
user asked for a prism, so the STEP file contains a prism with exactly that many flat
faces (still exact, but planar). A global `fn` (or `$fn`) only controls the preview and
keeps the cylinder round.

=== "Python"

    ```python
    from pythonscad import *

    cylinder(r=5, h=10).show()          # round cylinder in STEP
    cylinder(r=5, h=10, fn=6).show()    # hexagonal prism in STEP
    ```

=== "OpenSCAD"

    ```openscad
    cylinder(r=5, h=10);             // round cylinder in STEP
    cylinder(r=5, h=10, $fn=6);      // hexagonal prism in STEP
    ```

`sphere` always stays round.

## Exact or segmented?

Every STEP export reports on the console what it wrote:

```text
STEP export: exact (B-Rep): 1 solid, 4 faces (3 planar, 1 spherical)
```

or, when the model (or a part of it) has no exact shape:

```text
STEP export: segmented (PolySet): 376 faces
```

If PythonSCAD was built with OpenCASCADE but the feature is off, the second line ends
with a hint to enable it: `(enable the experimental feature "occt" for exact geometry)`.

Before an exact file is written, PythonSCAD reads it back and compares the volume with
the model. If they differ, it retries with closed faces (like a full sphere) split into
halves, and if that does not help either, it writes the mesh instead and says so.

## STEP import

With the feature on, `osimport()` / `import()` read STEP files through OpenCASCADE. The
solids keep their exact shape for later STEP exports; the preview shows them
triangulated according to `fn`, `fa` and `fs`.

=== "Python"

    ```python
    from pythonscad import *

    part = osimport("bracket.step", fn=64)
    (part - cylinder(r=3, h=50, center=True)).show()
    ```

## Examples

=== "Python"

    ```python
    from pythonscad import *

    # A plate with a drilled hole and a spherical knob
    plate = cube([40, 20, 5])
    hole = cylinder(r=4, h=20, center=True).translate([10, 10, 0])
    knob = sphere(6).translate([30, 10, 5])
    (plate - hole | knob).show()
    ```

    ```bash
    pythonscad --enable=occt -o plate.step plate.py
    ```

    ```text
    STEP export: exact (B-Rep): 1 solid, 9 faces (6 planar, 1 cylindrical, 2 spherical)
    ```

    The knob reaches through the plate, so the sphere shows up above and below it.

=== "OpenSCAD"

    ```openscad
    difference() {
      cube([40, 20, 5]);
      translate([10, 10, 0]) cylinder(r=4, h=20, center=true);
    }
    translate([30, 10, 5]) sphere(6);
    ```

    ```bash
    pythonscad --enable=occt -o plate.step plate.scad
    ```

## Limitations

- Only STEP benefits; all other export formats are meshes by nature.
- Colors are not written to STEP yet.
- On Windows (OpenCASCADE from MSYS2), polyhedra with cavities are exported as a mesh,
  because that OpenCASCADE build crashes when it classifies nested shells.

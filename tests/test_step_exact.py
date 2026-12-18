#!/usr/bin/env python3
"""Exact (B-Rep) STEP export, only registered with ENABLE_OCCT; runs with --enable=occt.

Checks that primitives are written with analytic surfaces instead of a faceted
mesh, that transforms and booleans keep them exact, and that models mixing
exact and mesh geometry still fall back to the mesh-based STEP writer.
"""
from __future__ import annotations

import math
import os
import re
import subprocess
import sys
import tempfile

TIMEOUT_SECONDS = 120


def count(text: str, entity: str) -> int:
    # Also matches entities inside complex instances such as
    # "#22 = ( BOUNDED_SURFACE() B_SPLINE_SURFACE(...) RATIONAL_B_SPLINE_SURFACE(...) ... )"
    return len(re.findall(r"(?<![A-Z0-9_])" + entity + r"\s*\(", text))


def expect(**want):
    """Build a checker: entity=n means exactly n, entity=(lo, hi) a range (hi None = open)."""

    def check(text: str) -> str | None:
        errors = []
        for entity, n in want.items():
            have = count(text, entity)
            lo, hi = n if isinstance(n, tuple) else (n, n)
            if have < lo or (hi is not None and have > hi):
                errors.append(f"{entity}: expected {n}, got {have}")
        return "; ".join(errors) or None

    return check


EXACT = (1, None)  # at least one
NONE = 0

# Faceted fallback marker: the mesh writer emits lots of planar faces and no curved surfaces.
# a segmented export of a mesh that is too small for the MESH face count
OPEN_MESH = expect(SPHERICAL_SURFACE=NONE, CYLINDRICAL_SURFACE=NONE)
MESH = expect(SPHERICAL_SURFACE=NONE, CYLINDRICAL_SURFACE=NONE, ADVANCED_FACE=(10, None))

TETRA = "polyhedron([[0,0,0],[4,0,0],[0,4,0],[0,0,4]], [[0,1,2],[0,3,1],[0,2,3],[1,3,2]])"
# hull() has no exact counterpart yet: the standard mesh-only part
MESH_ONLY = "hull(cube(3), cube(3).translate([5, 5, 5]))"
# cube given as 12 triangles
CUBE_TRIANGLES = (
    "polyhedron([[0,0,0],[10,0,0],[10,10,0],[0,10,0],[0,0,10],[10,0,10],[10,10,10],[0,10,10]], "
    "[[0,1,2],[0,2,3],[4,6,5],[4,7,6],[0,4,5],[0,5,1],[1,5,6],[1,6,2],[2,6,7],[2,7,3],[3,7,4],[3,4,0]])"
)
_CUBE_FACES = [[0,1,2],[0,2,3],[4,6,5],[4,7,6],[0,4,5],[0,5,1],[1,5,6],[1,6,2],[2,6,7],[2,7,3],[3,7,4],[3,4,0]]  # fmt: skip


def nested_boxes(*boxes: tuple[float, float, bool]) -> str:
    """One polyhedron made of axis-aligned cubes (low corner, size, reversed winding)."""
    points, faces = [], []
    for lo, size, reverse in boxes:
        base = len(points)
        hi = lo + size
        points += [[lo, lo, lo], [hi, lo, lo], [hi, hi, lo], [lo, hi, lo], [lo, lo, hi], [hi, lo, hi], [hi, hi, hi], [lo, hi, hi]]
        faces += [[base + i for i in (f[::-1] if reverse else f)] for f in _CUBE_FACES]
    return f"polyhedron({points}, {faces})"


# Windows builds use MSYS2's OpenCASCADE, whose solid classifier crashes; solids
# with cavities fall back to the mesh there (see ExactShape.cc)
CAVITIES_EXACT = sys.platform != "win32"

# 10 mm cube with a 6 mm cavity: the inner shell is wound the other way round
HOLLOW_CUBE = nested_boxes((0, 10, False), (2, 6, True))

# box whose top square is turned by 30 degrees: the four side quads are not planar
_TOP = [
    [round(5 + 7.0710678 * math.cos(math.radians(a)), 6), round(5 + 7.0710678 * math.sin(math.radians(a)), 6), 10]
    for a in (255, 345, 75, 165)
]
TWISTED_BOX = (
    f"polyhedron([[0,0,0],[10,0,0],[10,10,0],[0,10,0],{','.join(map(str, _TOP))}], "
    "[[0,1,2,3],[7,6,5,4],[4,5,1,0],[5,6,2,1],[6,7,3,2],[7,4,0,3]])"
)

CASES = [
    # name, script body, checker
    ("sphere", "show(sphere(10))", expect(SPHERICAL_SURFACE=1, MANIFOLD_SOLID_BREP=1)),
    ("sphere-fn-independent", "show(sphere(10, fn=6))", expect(SPHERICAL_SURFACE=1, ADVANCED_FACE=1)),
    (
        "rotated-translated-sphere",
        "show(sphere(5).rotate([30, 40, 50]).translate([10, 20, 30]))",
        expect(SPHERICAL_SURFACE=1),
    ),
    (
        "nonuniform-scale",
        "show(sphere(5).scale([2, 1, 1]))",
        expect(SPHERICAL_SURFACE=NONE, RATIONAL_B_SPLINE_SURFACE=EXACT),
    ),
    ("cube", "show(cube([10, 20, 30]))", expect(PLANE=6, ADVANCED_FACE=6, MANIFOLD_SOLID_BREP=1)),
    ("cube-center", "show(cube(10, center=True))", expect(PLANE=6, ADVANCED_FACE=6)),
    ("cylinder", "show(cylinder(h=10, r=3))", expect(CYLINDRICAL_SURFACE=1, PLANE=2)),
    # fn given at the call: the polygon is intended, so the STEP solid is faceted too
    (
        "cylinder-explicit-fn-is-prism",
        "show(cylinder(h=10, r=3, fn=6))",
        expect(CYLINDRICAL_SURFACE=NONE, PLANE=8, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "cone-explicit-fn-is-pyramid",
        "show(cylinder(h=10, r1=4, r2=0, fn=4))",
        expect(CONICAL_SURFACE=NONE, PLANE=5, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "frustum-explicit-fn",
        "show(cylinder(h=10, r1=4, r2=2, fn=6, center=True))",
        expect(CONICAL_SURFACE=NONE, PLANE=8, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "sector-explicit-fn",
        "show(cylinder(h=10, r=5, angle=90, fn=8))",
        expect(CYLINDRICAL_SURFACE=NONE, PLANE=(5, None), MANIFOLD_SOLID_BREP=1),
    ),
    # a global fn only sets the render resolution: still a round cylinder
    ("cylinder-global-fn-stays-round", "fn = 6\nshow(cylinder(h=10, r=3))", expect(CYLINDRICAL_SURFACE=1, PLANE=2)),
    (
        "explicit-fn-boolean-stays-exact",
        "show(cube([20, 20, 5]) - cylinder(h=20, r=3, fn=6, center=True).translate([10, 10, 0]))",
        expect(CYLINDRICAL_SURFACE=NONE, PLANE=12, MANIFOLD_SOLID_BREP=1),
    ),
    ("cone", "show(cylinder(h=10, r1=4, r2=2))", expect(CONICAL_SURFACE=1, PLANE=2)),
    ("pointed-cone", "show(cylinder(h=10, r1=4, r2=0))", expect(CONICAL_SURFACE=1, PLANE=1)),
    (
        "cylinder-sector",
        "show(cylinder(h=10, r=5, angle=90))",
        expect(CYLINDRICAL_SURFACE=1, PLANE=4, ADVANCED_FACE=5),
    ),
    (
        "difference",
        "show(sphere(10) - cube(10))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=3, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "intersection",
        "show(sphere(7) & cube(10, center=True))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=6, MANIFOLD_SOLID_BREP=1),
    ),
    (
        # touching cubes fuse into one box: coplanar faces must be merged
        "union-merges-faces",
        "show(cube(10) | cube(10).translate([10, 0, 0]))",
        expect(PLANE=6, ADVANCED_FACE=6, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "drilled-plate",
        "show(cube([30, 20, 5]) - cylinder(h=20, r=3, center=True).translate([15, 10, 0]))",
        expect(CYLINDRICAL_SURFACE=1, PLANE=6, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "transformed-boolean",
        "show((cube(10) - sphere(4).translate([10, 10, 10])).rotate([0, 0, 45]).translate([5, 0, 0]))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=6),
    ),
    (
        # sphere pokes through all six cube faces; regression for an OCCT edge-unification bug
        "union-of-three",
        "show(union(sphere(6), cube(10, center=True), cylinder(h=30, r=2, center=True)))",
        expect(SPHERICAL_SURFACE=EXACT, CYLINDRICAL_SURFACE=EXACT, MANIFOLD_SOLID_BREP=1),
    ),
    (
        # Spheres centred on the edges/corner of a plate: OCCT's STEP translation keeps the
        # wrong side of the closed sphere face here; the exporter must detect that and retry
        # with split faces instead of falling back to the mesh or writing a wrong file.
        "spheres-on-plate-edges",
        "show(union(cube([60, 60, 5]), *[sphere(3).translate([20*i, 20*j, 5]) for i in range(3) for j in range(3)]))",
        expect(SPHERICAL_SURFACE=(9, None), MANIFOLD_SOLID_BREP=1),
    ),
    # --- linear_extrude / rotate_extrude ---
    ("extrude-circle", "show(linear_extrude(circle(5), height=10))", expect(CYLINDRICAL_SURFACE=1, PLANE=2)),
    (
        "extrude-circle-explicit-fn-is-prism",
        "show(linear_extrude(circle(5, fn=6), height=10))",
        expect(CYLINDRICAL_SURFACE=NONE, PLANE=8, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "extrude-ring-centered",
        "show(linear_extrude(circle(5) - circle(3), height=4, center=True))",
        expect(CYLINDRICAL_SURFACE=2, PLANE=2, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "extrude-polygon",
        "show(linear_extrude(polygon([[0,0],[10,0],[10,10],[5,4],[0,10]]), height=2))",
        expect(PLANE=7, CYLINDRICAL_SURFACE=NONE, MANIFOLD_SOLID_BREP=1),
    ),
    ("extrude-sector", "show(linear_extrude(circle(5, angle=90), height=3))", expect(CYLINDRICAL_SURFACE=1, PLANE=4)),
    (
        "extrude-2d-boolean",
        "show(linear_extrude(square([20, 10]) - circle(2).translate([5, 5, 0]), height=4))",
        expect(CYLINDRICAL_SURFACE=1, PLANE=6),
    ),
    ("extrude-placed-in-3d", "show(linear_extrude(circle(3).rotate([90, 0, 0]), height=5))", expect(CYLINDRICAL_SURFACE=1)),
    (
        "extrude-ellipse",
        "show(linear_extrude(circle(3).scale([2, 1, 1]), height=5))",
        # a non-uniform scale turns the circle into an exact rational B-spline (caps included)
        expect(RATIONAL_B_SPLINE_CURVE=EXACT, MANIFOLD_SOLID_BREP=1),
    ),
    ("extrude-cone", "show(linear_extrude(circle(5), height=10, scale=[0, 0]))", expect(CONICAL_SURFACE=1, PLANE=1)),
    (
        "extrude-frustum",
        "show(linear_extrude(square(4, center=True), height=6, scale=[0.5, 0.5]))",
        # the loft stores its (planar) side faces as ruled B-spline surfaces
        expect(PLANE=2, ADVANCED_FACE=6, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "extrude-then-boolean",
        "show(linear_extrude(circle(5), height=10) - sphere(4).translate([0, 0, 10]))",
        expect(CYLINDRICAL_SURFACE=1, SPHERICAL_SURFACE=EXACT, MANIFOLD_SOLID_BREP=1),
    ),
    ("extrude-twist-falls-back", "show(linear_extrude(square(4), height=5, twist=90))", MESH),
    ("extrude-nonuniform-scale-falls-back", "show(linear_extrude(circle(5), height=5, scale=[0.5, 1]))", MESH),
    ("rotate-torus", "show(rotate_extrude(circle(2).translate([5, 0, 0])))", expect(TOROIDAL_SURFACE=1)),
    (
        "rotate-partial",
        "show(rotate_extrude(circle(2).translate([5, 0, 0]), angle=180))",
        expect(TOROIDAL_SURFACE=1, PLANE=2, MANIFOLD_SOLID_BREP=1),
    ),
    (
        "rotate-half-disk-is-sphere",
        "show(rotate_extrude(circle(5, angle=180).rotate([0, 0, -90])))",
        expect(SPHERICAL_SURFACE=1, MANIFOLD_SOLID_BREP=1),
    ),
    # --- polyhedron: every face an exact planar face ---
    ("polyhedron-tetra", f"show({TETRA})", expect(PLANE=4, MANIFOLD_SOLID_BREP=1)),
    ("polyhedron-coplanar-triangles-merge", f"show({CUBE_TRIANGLES})", expect(PLANE=6, ADVANCED_FACE=6)),
    (
        "polyhedron-nonplanar-faces-split",
        f"show({TWISTED_BOX})",
        expect(PLANE=(10, None), MANIFOLD_SOLID_BREP=1),
    ),
    (
        "polyhedron-keeps-sphere-round",
        f"show(sphere(3).translate([1, 1, 5]) | {TETRA})",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=(3, None), MANIFOLD_SOLID_BREP=1),
    ),
    (
        "polyhedron-boolean",
        f"show({CUBE_TRIANGLES} - cylinder(h=30, r=3, center=True).translate([5, 5, 0]))",
        expect(CYLINDRICAL_SURFACE=1, PLANE=6, MANIFOLD_SOLID_BREP=1),
    ),
    # nested shells: a cavity stays a cavity, a solid inside it stays a solid
    (
        "polyhedron-cavity",
        f"show({HOLLOW_CUBE})",
        expect(PLANE=12, BREP_WITH_VOIDS=1, MANIFOLD_SOLID_BREP=0) if CAVITIES_EXACT else MESH,
    ),
    (
        "polyhedron-solid-in-cavity",
        f"show({nested_boxes((0, 10, False), (2, 6, True), (4, 2, False))})",
        expect(PLANE=18, BREP_WITH_VOIDS=1, MANIFOLD_SOLID_BREP=1) if CAVITIES_EXACT else MESH,
    ),
    ("polyhedron-two-solids", f"show({nested_boxes((0, 2, False), (5, 2, False))})", expect(PLANE=12, MANIFOLD_SOLID_BREP=2)),
    # inner shell wound like the outer one: the mesh does not describe a cavity there
    ("polyhedron-nested-same-winding-falls-back", f"show({nested_boxes((0, 10, False), (2, 6, False))})", MESH),
    # partly overlapping shells cannot be told apart into solids and cavities
    ("polyhedron-overlapping-shells-fall-back", f"show({nested_boxes((0, 4, False), (2, 4, False))})", MESH),
    (
        "polyhedron-open-falls-back",
        "show(polyhedron([[0,0,0],[4,0,0],[0,4,0],[0,0,4]], [[0,1,2],[0,3,1],[0,2,3]]))",
        OPEN_MESH,
    ),
    ("mixed-falls-back-to-mesh", f"show(sphere(5) | {MESH_ONLY})", MESH),
    (
        "mixed-boolean-poisons-parent",
        f"show((sphere(5) | {MESH_ONLY}) - cube(2))",
        MESH,
    ),
]

# The same rules in the OpenSCAD language: (name, .scad source, checker)
SCAD_CASES = [
    ("scad-cylinder-explicit-fn", "cylinder(r=5, h=10, $fn=6);", expect(CYLINDRICAL_SURFACE=NONE, PLANE=8)),
    ("scad-cylinder-global-fn", "$fn = 6;\ncylinder(r=5, h=10);", expect(CYLINDRICAL_SURFACE=1, PLANE=2)),
    ("scad-circle-explicit-fn", "linear_extrude(10) circle(r=5, $fn=6);", expect(CYLINDRICAL_SURFACE=NONE, PLANE=8)),
    (
        # Same mesh twice, once intended as hexagon: the geometry cache must keep them apart
        "scad-same-mesh-both-kinds",
        "$fn = 6;\ncylinder(r=5, h=10);\ntranslate([20, 0, 0]) cylinder(r=5, h=10, $fn=6);",
        expect(CYLINDRICAL_SURFACE=1, PLANE=10, MANIFOLD_SOLID_BREP=2),
    ),
]

# Booleans computed by the CGAL backend (Nef polyhedra) must keep their exact
# companion as well: (name, Python body, checker), run with --backend=cgal
CGAL_CASES = [
    ("cgal-difference", "show(sphere(10) - cube(10))", expect(SPHERICAL_SURFACE=EXACT, PLANE=3, MANIFOLD_SOLID_BREP=1)),
    (
        "cgal-intersection",
        "show(sphere(10) & cube(12, center=True))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=6, MANIFOLD_SOLID_BREP=1),
    ),
    (
        # nested booleans: the children of the outer difference are Nef results themselves
        "cgal-nested",
        "show((cube(20, center=True) - cylinder(r=4, h=30, center=True)) | sphere(6).translate([0, 0, 10]))",
        expect(CYLINDRICAL_SURFACE=EXACT, SPHERICAL_SURFACE=EXACT, MANIFOLD_SOLID_BREP=1),
    ),
    (
        # transforming a Nef result moves the exact solid along
        "cgal-transformed-boolean",
        "show((sphere(10) - cube(10)).rotate([30, 0, 45]).translate([5, 0, 0]))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=3, MANIFOLD_SOLID_BREP=1),
    ),
    ("cgal-mixed-falls-back", f"show(sphere(5) - {MESH_ONLY})", MESH),
]

# STEP import through OpenCASCADE: (name, model written to STEP first, script using it as {src}, checker)
IMPORT_CASES = [
    ("import-reexport", "sphere(10) - cube(10)", "show(osimport({src}))", expect(SPHERICAL_SURFACE=EXACT, PLANE=3)),
    (
        "import-boolean",
        "sphere(10) - cube(10)",
        "show(osimport({src}) - cube(6, center=True))",
        expect(SPHERICAL_SURFACE=EXACT, PLANE=(6, None), MANIFOLD_SOLID_BREP=1),
    ),
    # a faceted file from the mesh writer becomes an exact planar solid
    ("import-faceted", TETRA, "show(osimport({src}))", expect(PLANE=4, MANIFOLD_SOLID_BREP=1)),
]

# Imported STEP rendered as mesh: (name, model, fn, exact volume, max relative error, min triangles)
IMPORT_MESH_CASES = [
    ("import-mesh-coarse", "sphere(10) - cube(10)", 8, 4 / 3 * math.pi * 1000 * 7 / 8, 0.15, 50),
    ("import-mesh-fine", "sphere(10) - cube(10)", 64, 4 / 3 * math.pi * 1000 * 7 / 8, 0.005, 2000),
]
if CAVITIES_EXACT:
    # the cavity must survive the STEP file: 10^3 - 6^3 (reading it back
    # classifies shells, which is what crashes on Windows)
    IMPORT_MESH_CASES.append(("import-mesh-cavity", HOLLOW_CUBE, 8, 1000 - 216, 1e-6, 24))

# Same models, but written through the Python export() call (allownef=false path)
EXPORT_CASES = [
    ("export-call-sphere", "sphere(10)", expect(SPHERICAL_SURFACE=1)),
    ("export-call-difference", "sphere(10) - cube(10)", expect(SPHERICAL_SURFACE=EXACT, PLANE=3)),
]


EXACT_REPORT = "STEP export: exact (B-Rep):"
SEGMENTED_REPORT = "STEP export: segmented (PolySet):"
OCCT_HINT = 'enable the experimental feature "occt"'


# Exact report including the face types, for cases whose faces are known exactly
EXPECTED_REPORTS = {
    "sphere": "exact (B-Rep): 1 solid, 1 face (1 spherical)",
    "cube": "exact (B-Rep): 1 solid, 6 faces (6 planar)",
    "cylinder": "exact (B-Rep): 1 solid, 3 faces (2 planar, 1 cylindrical)",
    "cone": "exact (B-Rep): 1 solid, 3 faces (2 planar, 1 conical)",
    "difference": "exact (B-Rep): 1 solid, 4 faces (3 planar, 1 spherical)",
    "cgal-difference": "exact (B-Rep): 1 solid, 4 faces (3 planar, 1 spherical)",
    "drilled-plate": "exact (B-Rep): 1 solid, 7 faces (6 planar, 1 cylindrical)",
    "cylinder-explicit-fn-is-prism": "exact (B-Rep): 1 solid, 8 faces (8 planar)",
    "rotate-torus": "exact (B-Rep): 1 solid, 1 face (1 toroidal)",
    "nonuniform-scale": "exact (B-Rep): 1 solid, 1 face (1 B-spline)",
    "polyhedron-tetra": "exact (B-Rep): 1 solid, 4 faces (4 planar)",
    "polyhedron-coplanar-triangles-merge": "exact (B-Rep): 1 solid, 6 faces (6 planar)",
    "polyhedron-boolean": "exact (B-Rep): 1 solid, 7 faces (6 planar, 1 cylindrical)",
}
if CAVITIES_EXACT:
    EXPECTED_REPORTS["polyhedron-cavity"] = "exact (B-Rep): 1 solid, 12 faces (12 planar)"
    EXPECTED_REPORTS["polyhedron-solid-in-cavity"] = "exact (B-Rep): 2 solids, 18 faces (18 planar)"


def report_error(log: str, segmented: bool, hint: bool = False, name: str = "") -> str | None:
    """The console must say whether the file was written exactly or segmented."""
    want, other = (SEGMENTED_REPORT, EXACT_REPORT) if segmented else (EXACT_REPORT, SEGMENTED_REPORT)
    if want not in log or other in log:
        return f"console does not report '{want}'"
    if hint and OCCT_HINT not in log:
        return "segmented report does not mention the occt feature"
    expected = EXPECTED_REPORTS.get(name)
    if expected and f"STEP export: {expected}\n" not in log:
        found = [line for line in log.splitlines() if line.startswith("STEP export:")]
        return f"expected report '{expected}', got {found}"
    return None


def stl_volume(text: str) -> tuple[float, int]:
    """Volume and triangle count of an ASCII STL."""
    v = [tuple(map(float, m)) for m in re.findall(r"vertex\s+(\S+)\s+(\S+)\s+(\S+)", text)]
    volume = 0.0
    for i in range(0, len(v) - 2, 3):
        a, b, c = v[i : i + 3]
        volume += (
            a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])
        ) / 6
    return volume, len(v) // 3


def run(
    pythonscad: str,
    workdir: str,
    name: str,
    script_text: str,
    out: str,
    occt: bool = True,
    suffix: str = ".py",
    backend: str | None = None,
) -> tuple[str | None, str]:
    script = os.path.join(workdir, f"{name}{suffix}")
    with open(script, "w", encoding="utf-8") as f:
        f.write(script_text)
    target = os.path.join(workdir, f"{name}-render.step")
    proc = subprocess.run(
        [
            pythonscad,
            "--trust-python",
            *(["--enable=occt"] if occt else []),
            *([f"--backend={backend}"] if backend else []),
            "-o",
            target,
            script,
        ],
        capture_output=True,
        text=True,
        timeout=TIMEOUT_SECONDS,
    )
    log = proc.stdout + proc.stderr
    if proc.returncode != 0:
        return None, log + f"\nexit code {proc.returncode}"
    if not os.path.isfile(out):
        return None, log + f"\nno output file {out}"
    with open(out, encoding="utf-8", errors="replace") as f:
        return f.read(), log


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: test_step_exact.py <pythonscad-binary>", file=sys.stderr)
        return 2
    pythonscad = sys.argv[1]
    if not os.path.isfile(pythonscad):
        print(f"binary not found: {pythonscad}", file=sys.stderr)
        return 2

    failures = 0
    with tempfile.TemporaryDirectory() as workdir:
        jobs = []
        for name, body, check in CASES:
            out = os.path.join(workdir, f"{name}-render.step")
            jobs.append((name, f"from pythonscad import *\n{body}\n", out, check, None))
        for name, body, check in CGAL_CASES:
            out = os.path.join(workdir, f"{name}-render.step")
            jobs.append((name, f"from pythonscad import *\n{body}\n", out, check, "cgal"))
        for name, obj, check in EXPORT_CASES:
            out = os.path.join(workdir, f"{name}.step")
            script = f"from pythonscad import *\nexport({obj}, {out!r})\nshow(cube(1))\n"
            jobs.append((name, script, out, check, None))

        for name, model, body, check in IMPORT_CASES:
            src = os.path.join(workdir, f"{name}-source.step")
            text, log = run(pythonscad, workdir, f"{name}-source", f"from pythonscad import *\nexport({model}, {src!r})\nshow(cube(1))\n", src)
            if text is None:
                failures += 1
                print(f"FAIL {name}: writing the source file failed\n{log}", file=sys.stderr)
                continue
            out = os.path.join(workdir, f"{name}-render.step")
            jobs.append((name, "from pythonscad import *\n" + body.format(src=repr(src)) + "\n", out, check, None))

        for name, model, fn, exact, tolerance, min_triangles in IMPORT_MESH_CASES:
            src = os.path.join(workdir, f"{name}-source.step")
            text, log = run(pythonscad, workdir, f"{name}-source", f"from pythonscad import *\nexport({model}, {src!r})\nshow(cube(1))\n", src)
            stl = os.path.join(workdir, f"{name}.stl")
            script = f"from pythonscad import *\nexport(osimport({src!r}, fn={fn}), {stl!r})\nshow(cube(1))\n"
            mesh, log2 = run(pythonscad, workdir, name, script, stl) if text is not None else (None, log)
            if mesh is None:
                failures += 1
                print(f"FAIL {name}: export failed\n{log2}", file=sys.stderr)
                continue
            volume, triangles = stl_volume(mesh)
            error = abs(volume - exact) / exact
            if error > tolerance or triangles < min_triangles:
                failures += 1
                print(f"FAIL {name}: volume {volume:.2f} vs {exact:.2f} ({error:.2%}), {triangles} triangles", file=sys.stderr)
            else:
                print(f"ok   {name} (volume error {error:.2%}, {triangles} triangles)")

        # Without the experimental feature "occt" everything must behave as without OpenCASCADE.
        for name, body in (("flag-off-sphere", "show(sphere(10))"), ("flag-off-difference", "show(sphere(10) - cube(10))")):
            out = os.path.join(workdir, f"{name}-render.step")
            text, log = run(pythonscad, workdir, name, f"from pythonscad import *\n{body}\n", out, occt=False)
            error = "export failed" if text is None else MESH(text)
            if not error:
                error = report_error(log, segmented=True, hint=True)
            if error:
                failures += 1
                print(f"FAIL {name}: {error}\n{log}", file=sys.stderr)
            else:
                print(f"ok   {name}")

        for name, source, check in SCAD_CASES:
            out = os.path.join(workdir, f"{name}-render.step")
            text, log = run(pythonscad, workdir, name, source + "\n", out, suffix=".scad")
            error = "export failed" if text is None else check(text)
            if error:
                failures += 1
                print(f"FAIL {name}: {error}\n{log}", file=sys.stderr)
            else:
                print(f"ok   {name}")

        for name, script, out, check, backend in jobs:
            text, log = run(pythonscad, workdir, name, script, out, backend=backend)
            error = "export failed" if text is None else check(text)
            if not error and "FILE_DESCRIPTION(('PythonSCAD Model')" not in text:
                error = "header does not describe the file as 'PythonSCAD Model'"
            if not error:
                error = report_error(log, segmented=check in (MESH, OPEN_MESH), name=name)
            if error:
                failures += 1
                print(f"FAIL {name}: {error}\n{log}", file=sys.stderr)
            else:
                print(f"ok   {name}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

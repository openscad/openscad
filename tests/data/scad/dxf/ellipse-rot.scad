import("../../dxf/ellipse-rot.dxf");

// origin and scale must not deform the ellipses: the same drawing, twice as big
translate([350, 0]) import("../../dxf/ellipse-rot.dxf", origin=[20, -10], scale=2);

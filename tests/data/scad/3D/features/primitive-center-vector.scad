// The same dimensions with different offsets must not share a geometry cache entry.
cube([6, 4, 2], center = [true, false, true]);
translate([10, 0, 0]) cube([6, 4, 2], [0, 1, 0]);

translate([0, 9, 0]) linear_extrude(2) square([6, 4], [1, false]);
translate([10, 9, 0]) linear_extrude(2) square([6, 4], [false, true]);

// Boolean false already centers the circular base. Test the apex at both ends.
$fn = 16;
translate([0, 18, 0]) cylinder(h = 6, r = 2, center = [1, 1, 0]);
translate([7, 18, 4]) cylinder(h = 6, r1 = 2, r2 = 0, center = [false, true, true]);
translate([14, 18, 0]) cylinder(h = 6, r1 = 0, r2 = 2, center = [true, false, false]);

// Valid arguments: no warnings.
color([1, 0, 0]) cube();
color([1, 0, 0, 0.5]) cube();
color("red", alpha = 0.5) cube();
color(alpha = 0.5) cube();
color(undef, undef) cube();

// Lists that are not 3 or 4 numbers.
color([0.5]) cube();
color([1, 0]) cube();
color([1, 0, 0, 1, 1]) cube();
color([1, "x", 0]) cube();
color([]) cube();

// Other types for c.
color(0.5) cube();
color(true) cube();
color([0 : 1]) cube();

// Non-numeric alpha.
color("red", alpha = "x") cube();
color(alpha = [0.5]) cube();

// NaN and infinity.
color([0/0, 0, 0]) cube();
color([1/0, 0, 0]) cube();
color("red", alpha = 0/0) cube();

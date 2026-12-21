// A string that ends in a backslash must not hide the rest of the file
// from the comment parser.

/* [Paths] */
// Folder
folder = "C:\\"; // 20

/* [Size] */
// Number of parts
parts = 5; // [1:10]

module part() {}

// Not a parameter: parameters end at the first opening brace
not_a_parameter = 1;

part();

// Resolution special variables that can't be used as given
echo(fragments(1, $fn=1e10));
echo(fragments(1, $fn=1/0));
echo(fragments(1, $fn="hello"));
echo(fragments(10, $fa=0/0));
echo(fragments(10, $fs=0/0));

// Sizes that are not numbers
cylinder(h="a", r=2);
cylinder(h=2, r1=[1], r2=1);
sphere(r="a");
circle(d="x");

// Out of range or wrong type dpi
import("../../svg/benign.svg", dpi=0);
import("../../svg/benign.svg", dpi="foo");

// offset() warns about unusable special variables like the other modules
offset(r=1, $fn=-1) square(1);

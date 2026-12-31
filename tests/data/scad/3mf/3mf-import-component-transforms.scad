// A build item translated by [10,0,0] containing a tetrahedron twice: once in a
// component rotated by 90 degrees about Z, and once in a component without a
// transform. The vertices must come out as parent * component * vertex:
// x in [9,10] and y in [1,2] for the rotated copy, x in [11,12] for the other.
import("../../3mf/component-transforms.3mf");

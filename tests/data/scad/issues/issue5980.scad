// https://github.com/openscad/openscad/issues/5980
zzz = 14; // [-5:2:30]
aligned = 15; // [-5:2:30]
decimal = 0.3; // [0:0.1:1]
shifted = 1.01; // [1:0.01:2]
vector = [13, 14, 15, 16]; // [-5:2:30]
mixed = [0, 3, 4, 8]; // [1:2:7]
spin = 14; // 3
// Both components exceed the declared maximum, even after 10 widens the range.
widened = [10, 8]; // [1:2:7]
echo(zzz, vector, mixed, widened);

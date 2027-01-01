// exact powers of 10 and 2 give exact results, so floor() and == work on them
echo([for (n = [0:15]) log(pow(10, n))]);
echo([for (n = [0:15]) floor(log(pow(10, n)))]);
echo([for (n = [0:15]) log(10, pow(10, n)) == n]);
echo([for (n = [0:30]) log(2, pow(2, n)) == n]);
echo(log(1000) == 3, floor(log(1000)), floor(log(10, 1000)), floor(log(2, 1024)));
echo(log(0.5, 0.125), log(10, 0.001), log(10, 1e-15) == -15);

// values that are not exact powers
echo(log(2), log(10, 2), log(3, 10), log(0.5, 3));

// special values
echo(log(0), log(-1), log(1, 10), log(10, 0), log(-1, 10), log(10, 1/0), log(0/0));

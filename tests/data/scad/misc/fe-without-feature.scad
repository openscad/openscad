// $fe is ignored unless the discretization-by-error feature is enabled,
// so this must give the same result as without $fe.
linear_extrude(1) offset(r=10, $fe=5) square(1);

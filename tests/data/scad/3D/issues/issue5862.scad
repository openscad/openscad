// Issue #5862: rotate_extrude() with polygon edge along the Y axis inside minkowski()
minkowski() {
  cube(1);
  rotate_extrude($fn = 6) {
    polygon(points = [
      [0, 10],
      [4, 10],
      [10, 0],
      [2, -9],
      [0, -10]
    ]);
  }
}

translate([25, 0, 0])
minkowski() {
  cube(1);
  mirror([1, 0, 0]) {
    rotate_extrude($fn = 4) {
      polygon(points = [
        [0, 10],
        [10, 0],
        [0, -10]
      ]);
    }
  }
}

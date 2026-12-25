children(-1)test();

module childOutRange(num){
    children(5);
}

childOutRange(5)cube();
childOutRange(5){
    cube();
    sphere();
}

module lineup(num, space) {
   for (i = [0 : num-1])
     translate([ space*i, 0, 0 ]) children([0:10000]);
}

module testStr(){
    children("test");
}

lineup(1, 65){ sphere(30);cube(35);}

testStr()cube();

module childIndexEdge() {
    children(0.5);   // child 0, as before
    children(-0.5);  // child 0, as before
    children(1e10);
    children(-1e10);
    children(1/0);
    children(-1/0);
    children(0/0);
    children([1e10, 0/0]);
    children([1e10:1e10]);
}

childIndexEdge() cube();

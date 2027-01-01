//Various lengths
cube();  //I'm fine 
cube(2); //I'm fine
cube([1]);
cube([1,2]);
cube([1,2,3]); //I'm fine
cube([1,2,3,4]);
cube([[1],2,3]);

//not numbers
cube([1,"test",3]); 
cube([1,"2",3]);
cube(["1.2","2",3]); 
cube("[1,2,3]");

square();
square(2); //I'm fine
square([1]);
square([1,2]);
square([1,2,3]);
square("[1,2]");

mirror()
mirror(1)
mirror([1,2])//I'm fine
mirror([1,2,3])//I'm fine
mirror([1,2,3,4])
mirror("[1,2,3]")

scale()
scale(1)//I'm fine
scale([1])
scale([1,2])  //I'm fine
scale([1,2,3])//I'm fine
scale([1,2,3,4])
scale("[1,2]")
cube([3,2,1]); //I'm fine

//here we have to decide how to handle it:
cube([1,-2,3]); 
cube([1/0,2,3]); 

//2-vectors with elements that are not numbers
translate([undef,5]) cube();
translate(["a",2]) cube();
scale(["a",2]) cube();
mirror([1,"a"]) cube();
rotate(a=45, v=[1,"a"]) cube();
polyhedron(points=[[0,0,0],[1,"a"],[0,1,0],[0,0,1]], faces=[[0,1,2],[0,1,3],[1,2,3],[0,2,3]]);
echo(version_num(["a","b"]));

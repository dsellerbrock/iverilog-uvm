// IEEE 1800-2017/2023 21.2.3: system-task writes ($sscanf) to class
// properties and nested class properties must notify $monitor.
module issue4602_vpi_write;
  class C;
    int x;
    real r;
    string s;
  endclass
  class O; C in; endclass
  C c = new;
  O o = new;
  initial begin
    int st;
    o.in = new;
    c.x = 1;
    c.r = 1.0;
    c.s = "a";
    o.in.x = 2;
    o.in.r = 2.0;
    o.in.s = "b";
    $monitor("vpi %0d %g %s %0d %g %s",
             c.x, c.r, c.s, o.in.x, o.in.r, o.in.s);
    #1 begin
      st = $sscanf("5", "%d", c.x);
      st += $sscanf("2.5", "%f", c.r);
      st += $sscanf("hi", "%s", c.s);
      $display("st1=%0d", st);
    end
    #1 begin
      st = $sscanf("7", "%d", o.in.x);
      st += $sscanf("3.5", "%f", o.in.r);
      st += $sscanf("yo", "%s", o.in.s);
      $display("st2=%0d", st);
    end
    #1;
  end
endmodule

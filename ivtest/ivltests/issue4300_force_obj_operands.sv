// IEEE 1800-2023 37.79 (ruling on #3057, issue #4300): the operands of an
// object-backed force statement must be exposed through vpiLhs/vpiRhs on
// its statement-tree node: scalar static class handles (null and signal
// sources), singular members of an unpacked struct variable (integral and
// real), and a whole net of a user-defined struct nettype.
module t;
  typedef struct { int i; real r; } pair_t;
  typedef struct { int a; logic [3:0] b; } st_t;

  class Src;
    int v = 3;
  endclass

  nettype st_t ns;

  Src    obj;
  Src    src;
  pair_t s;
  st_t   v1, v2;
  ns     f;

  assign f = v1;

  task automatic do_force;
    obj = new;
    src = new;
    force obj = null;
    force obj = src;
    force s.i = 7;
    force s.r = 2.5;
    release obj;
    release s.i;
    release s.r;
    s.i = 1; s.r = 1.5;
  endtask

  task automatic do_nettype;
    v1.a = 1; v1.b = 4'h2;
    v2.a = 7; v2.b = 4'h8;
    force f = v2;
    release f;
  endtask

  initial begin
    string got;
    do_force;
    do_nettype;
    got = $ivl_force_operands("t.do_force");
    if (got != "L=ClassVar:obj|R=Constant:null;L=ClassVar:obj|R=ClassVar:src;L=IntVar:i=1|R=Constant;L=RealVar:r=1.5|R=Constant") begin
      $display("VPI FORCE OBJ OPERANDS FAILED: '%s'", got);
      $fatal(1);
    end
    got = $ivl_force_operands("t.do_nettype");
    if (got != "L=StructVar:f|R=StructVar:v2") begin
      $display("VPI FORCE OBJ OPERANDS FAILED: '%s'", got);
      $fatal(1);
    end
    $display("VPI FORCE OBJ OPERANDS PASS");
    $display("ran ok");
    $finish;
  end
endmodule

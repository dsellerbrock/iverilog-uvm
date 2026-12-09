// Issue #4300 (part 5 of #3057): the operands of the object-backed force
// statements must be exposed through vpiLhs/vpiRhs on the statement-tree
// node (IEEE 1800-2017 37.77 / 1800-2023 37.79): a scalar static class
// handle forced from null and from a class variable, the singular integral
// and real members of an unpacked struct variable, and a whole net of a
// struct nettype. $ivl_force_operands is the built-in operand query that
// ships with the fix, so this file does not compile on an unpatched build.
module issue4300_force_obj_operands_test;

  typedef struct { int i; real r; } pair_t;
  typedef struct { int a; logic [3:0] b; } st_t;

  class Src;
    int v;
  endclass

  nettype st_t ns;

  Src    obj;
  Src    src;
  pair_t s;
  st_t   v1, v2;
  ns     f;

  assign f = v1;

  int bad = 0;

  task automatic do_class_forces;
    obj = new;
    src = new;
    src.v = 5;
    force obj = null;
    if (obj != null) $fatal(1, "class force to null did not null the handle");
    force obj = src;
    if (obj == null || obj.v != 5)
      $fatal(1, "class force from src did not attach the source object");
    src.v = 9;
    if (obj.v != 9) $fatal(1, "forced class handle did not track the source");
    release obj;
    if (obj == null) $fatal(1, "release dropped a live class handle");
  endtask

  task automatic do_member_forces;
    s.i = 1; s.r = 1.5;
    force s.i = 7;
    if (s.i !== 7) $fatal(1, "integral struct member force failed");
    force s.r = 2.5;
    if (s.r != 2.5) $fatal(1, "real struct member force failed");
    release s.i;
    release s.r;
    s.i = 3; s.r = 3.5;
    if (s.i !== 3 || s.r != 3.5)
      $fatal(1, "struct members did not accept assignments after release");
  endtask

  task automatic do_nettype_force;
    v1.a = 1; v1.b = 4'h2;
    v2.a = 7; v2.b = 4'h8;
    #1;
    if (f.a !== 1 || f.b !== 4'h2)
      $fatal(1, "struct nettype continuous driver failed");
    force f = v2;
    if (f.a !== 7 || f.b !== 4'h8)
      $fatal(1, "struct nettype force failed");
    release f;
    #1;
    if (f.a !== 1 || f.b !== 4'h2)
      $fatal(1, "struct nettype did not return to its driver after release");
  endtask

  task automatic check(input string what, string got, string want);
    if (got != want) begin
      $display("FAIL %s: got '%s' want '%s'", what, got, want);
      bad += 1;
    end
  endtask

  initial begin
    string got;
    do_class_forces;
    do_member_forces;
    do_nettype_force;

    got = $ivl_force_operands("issue4300_force_obj_operands_test.do_class_forces");
    check("class forces", got,
	  "L=ClassVar:obj|R=Constant:null;L=ClassVar:obj|R=ClassVar:src");
    got = $ivl_force_operands("issue4300_force_obj_operands_test.do_member_forces");
    check("member forces", got,
	  "L=IntVar:i=3|R=Constant;L=RealVar:r=3.5|R=Constant");
    got = $ivl_force_operands("issue4300_force_obj_operands_test.do_nettype_force");
    check("nettype force", got, "L=StructVar:f|R=StructVar:v2");

    if (bad != 0)
      $fatal(1, "%0d operand check failures", bad);
    $display("PASS: force operands exposed through vpiLhs/vpiRhs (issue4300)");
    $finish(0);
  end
endmodule

// IEEE 1800-2017/2023 3.13, 23.9, 26.3: local non-checker declarations and
// imports hide outer checkers, and an import in an included file must still
// precede its use.
package p1_int;
  int cp;
endpackage
package p2_checker;
  checker cp();
  endchecker
endpackage
package p_late;
  checker ci();
  endchecker
endpackage

checker cu();
endchecker

module shadow_by_generate;
  checker cg();
  endchecker
  if (1) begin : g
    int cg;
    cg u();
  end
endmodule

module shadow_by_module;
  int cu;
  cu u();
endmodule

module shadow_by_explicit;
  import p2_checker::*;
  if (1) begin : g
    import p1_int::cp;
    cp u();
  end
endmodule

module shadow_by_wildcard;
  import p2_checker::*;
  if (1) begin : g
    import p1_int::*;
    cp u();
  end
endmodule

module late_include;
  checker outer();
    ci u();
  endchecker
  `include "ivltests/issue4542_late_import.svh"
  outer o();
endmodule

module issue4542_checker_shadow_fail;
  shadow_by_generate a();
  shadow_by_module b();
  shadow_by_explicit c();
  shadow_by_wildcard d();
  late_include e();
endmodule

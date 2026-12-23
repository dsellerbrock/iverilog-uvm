// IEEE 1800-2017/2023 26.2, 26.3, 26.6:
// checker-body name lookup stays in its declaration scope, imports are
// visible only before their use, explicit imports win over wildcard imports,
// and local declarations shadow wildcard-imported checkers.
package p1;
  checker c();
  endchecker
endpackage

package p2;
  checker c();
  endchecker
endpackage

package leak;
  import p1::*;
  export p1::*;
endpackage

package body;
  checker c();
    helper u();
  endchecker
endpackage

package p1_int;
  int c;
endpackage

module wildcard_leak;
  import leak::*;
  c u();
endmodule

module use_before_import;
  checker outer();
    c u();
  endchecker
  outer o();
  import p1::*;
endmodule

module package_body_uses_caller;
  checker helper();
  endchecker
  body::c i();
endmodule

module explicit_beats_wildcard;
  import p1_int::*;
  import p1_int::c;
  import p2::*;
  c u();
endmodule

module local_shadow;
  import p2::*;
  if (1) begin : g
    int c;
    c u();
  end
endmodule

module issue4539_elaboration_fail;
  wildcard_leak w();
  use_before_import u();
  package_body_uses_caller p();
  explicit_beats_wildcard e();
  local_shadow l();
endmodule

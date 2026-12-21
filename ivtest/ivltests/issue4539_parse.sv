// IEEE 1800-2017/2023 26.3, 26.6, 17.3:
// a wildcard export does not re-export an unreferenced import, and a
// wildcard import ambiguity includes non-checker declarations.
package p1;
  checker c();
  endchecker
endpackage

package p1_int;
  int c;
endpackage

package p2;
  checker c();
  endchecker
endpackage

package leak;
  import p1::*;
  export p1::*;
endpackage

module direct_leak;
  leak::c u();
endmodule

module explicit_leak;
  import leak::c;
endmodule

module mixed_wildcard_ambiguity;
  import p1_int::*;
  import p2::*;
  c u();
endmodule

module issue4539_parse_fail;
  direct_leak d();
  explicit_leak e();
  mixed_wildcard_ambiguity m();
endmodule

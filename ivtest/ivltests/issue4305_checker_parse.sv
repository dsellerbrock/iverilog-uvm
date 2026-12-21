package p1;
  checker c();
  endchecker
endpackage

package p2;
  checker c();
  endchecker
endpackage

module ambiguity;
  import p1::*;
  import p2::*;
  c u();
endmodule

module declaration_after_use;
  import p1::*;
  c u();
  int c;
endmodule

module issue4305_package_checkers_parse_fail;
  ambiguity a();
  declaration_after_use d();
endmodule

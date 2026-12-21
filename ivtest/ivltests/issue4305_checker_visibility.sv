package p;
  checker c();
  endchecker
endpackage

module no_import;
  c u();
endmodule

module before_import;
  c u();
  import p::*;
endmodule

module wildcard_bind_target;
  import p::*;
endmodule
bind wildcard_bind_target c wildcard_bound();

module caller_only_target;
endmodule
module caller_only;
  import p::*;
  bind caller_only_target c caller_bound();
endmodule

module issue4305_package_checkers_fail;
  no_import u1();
  before_import u2();
  wildcard_bind_target u3();
  caller_only_target u4();
  caller_only u5();
endmodule

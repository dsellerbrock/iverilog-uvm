// IEEE 1800-2017/2023 26.3, 23.11:
// a same-named global UDP does not block binding an imported checker, and
// an explicit import is realized even when the same package is wildcard
// imported.
primitive c(o, i);
  output o;
  input i;
  table
    0 : 0 ;
    1 : 0 ;
  endtable
endprimitive

package p_checker;
  checker c();
  endchecker
endpackage

package p_wild;
  checker c();
  endchecker
endpackage

module udp_import_target;
  import p_checker::c;
endmodule
bind udp_import_target c udp_bound();

module wildcard_explicit_target;
  import p_wild::*;
  import p_wild::c;
endmodule
bind wildcard_explicit_target c wildcard_bound();

module issue4539_bind_visibility;
  udp_import_target u();
  wildcard_explicit_target w();
  initial begin
    $display("ok");
    $finish(0);
  end
endmodule

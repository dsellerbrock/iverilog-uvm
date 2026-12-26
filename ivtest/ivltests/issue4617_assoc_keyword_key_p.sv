// IEEE 1800-2017/2023 21.2.1.7/21.2.1.6: %p string keys that are
// SystemVerilog keywords need quotes so the assignment pattern is legal;
// ordinary identifier-like keys remain bare.
class C;
  int m[string];
endclass

module issue4617_assoc_keyword_key_p;
  int m[string];
  C c;

  initial begin
    m["new"] = 1;
    m["function"] = 2;
    m["static"] = 3;
    m["int"] = 4;
    m["local"] = 5;
    m["module"] = 6;
    m["simple"] = 7;
    m["default"] = 8;
    c = new;
    c.m["new"] = 1;
    c.m["function"] = 2;
    c.m["static"] = 3;
    c.m["int"] = 4;
    c.m["local"] = 5;
    c.m["module"] = 6;
    c.m["simple"] = 7;
    c.m["default"] = 8;
    $display("M %p", m);
    $display("C %p", c);
    $display("DONE");
  end
endmodule

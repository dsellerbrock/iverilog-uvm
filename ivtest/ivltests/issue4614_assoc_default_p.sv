// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of an associative array
// with an explicit default must include the default in the assignment pattern.
// Cover top-level arrays and string-keyed class properties.
class issue4614_holder;
  int ai[int];
  int as[string];
  string ss[string];
endclass

module issue4614_assoc_default_p;
  int ai[int];
  int as[string];
  int a0[int];

  initial begin
    automatic issue4614_holder h = new;

    ai = '{default:7};
    as = '{default:9};
    a0 = '{default:42};
    $display("AI0 %p", ai);
    $display("AS0 %p", as);
    $display("A00 %p", a0);

    ai[3] = 4;
    as["k"] = 5;
    $display("AI1 %p", ai);
    $display("AS1 %p", as);

    h.ai = '{default:7};
    h.as = '{default:9};
    h.ss = '{default:"z\"q"};
    $display("H %p", h);
    $display("HAI %p", h.ai);
    $display("HAS %p", h.as);
    $display("HSS %p", h.ss);
    $display("DONE");
  end
endmodule

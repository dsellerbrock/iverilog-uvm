// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of an associative array
// with a string key "default" must quote that key so it cannot be read as the
// assignment-pattern default entry.
class issue4615_holder;
  int m[string];
endclass

module issue4615_assoc_default_key_p;
  int n[string];
  int m[string];
  int sm[int][string];
  int x[string];

  initial begin
    automatic issue4615_holder c = new;

    n["default"] = 5;
    n["simple"] = 6;

    m = '{default:7};
    m["default"] = 1;
    m["simple"] = 2;

    sm[1]["default"] = 8;
    sm[1]["simple"] = 9;

    x["default"] = 4;
    x["a b"] = 3;

    c.m = '{default:9};
    c.m["default"] = 3;
    c.m["simple"] = 4;

    $display("N %p", n);
    $display("M %p", m);
    $display("SM %p", sm);
    $display("X %p", x);
    $display("CM %p", c.m);
    $display("C %p", c);
    $display("DONE");
  end
endmodule

// Issue #4612: %p string values must escape quotes, backslashes, and
// non-printable characters in every container and class property path.
class issue4612_holder;
  string s;
  string q[$];
  string a[string];
endclass

module issue4612_p_string_escaping;
  string s;
  string q[$];
  string d[];
  issue4612_holder c;

  initial begin
    s = "x\"y";
    q = {"a\"b", "c\\d", "e\nf", "g h"};
    d = new[2];
    d[0] = "q\"r";
    d[1] = "s\\t";
    c = new;
    c.s = s;
    c.q = q;
    c.a["k\"1"] = "v\n2";
    $display("S %p", s);
    $display("Q %p", q);
    $display("D %p", d);
    $display("C %p", c);
    $display("DONE");
  end
endmodule

// Issue #4612: %p string values must escape quotes, backslashes, and
// non-printable characters in every container and class property path.
class issue4612_holder;
  string s;
  string q[$];
  string a[string];
endclass
class issue4612_entry;
  string name;
endclass
typedef struct {
  string s;
  string q[$];
} issue4612_struct;
module issue4612_p_string_escaping;
  string s;
  string q[$];
  string d[];
  issue4612_holder c;
  issue4612_struct st;
  issue4612_entry hq[$];
  issue4612_entry e;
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
    st.s = "u\"v";
    st.q = '{"a\\b", "j\nk"};
    e = new; e.name = "z\"w";
    hq.push_back(e);
    $display("S %p", s);
    $display("Q %p", q);
    $display("D %p", d);
    $display("C %p", c);
    $display("ST %p", st);
    $display("HQ %p", hq);
    $display("DONE");
  end
endmodule

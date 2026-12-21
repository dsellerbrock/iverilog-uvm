// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p renders class
// associative-array properties with their declared value type, including
// signed leaves, nested maps, class handles, null handles and empty maps.
class leaf_t;
  int x = 7;
endclass
class holder_t;
  int m[string][string];
  int sm[string][string];
  bit [31:0] um[string][string];
  leaf_t handles[string][string];
  leaf_t live;
  leaf_t none;
  int empty[string][string];
  function new(); live = new; endfunction
endclass
module issue4127_class_assoc_p;
  holder_t c;
  function automatic holder_t get_c(holder_t arg); return arg; endfunction
  initial begin
    c = new;
    c.m["a"]["b"] = 1;
    c.m["a"]["c"] = 2;
    c.m["key with space"]["b"] = 3;
    c.sm["a"]["b"] = -1;
    c.um["a"]["b"] = 4294967295;
    c.handles["a"]["live"] = c.live;
    c.handles["a"]["none"] = null;
    $display("prop=%p", c.m);
    $display("sel=%p", c.m["a"]);
    $display("expr=%p", get_c(c).m);
    $display("expr_signed=%p", get_c(c).sm);
    $display("signed=%p", c.sm);
    $display("signed_sel=%p", c.sm["a"]);
    $display("unsigned=%p", c.um);
    $display("handles=%p", c.handles);
    $display("empty=%p", c.empty);
    $display("obj=%p", c);
    $display("sformat=%s", $sformatf("%p", c.m["a"]));
  end
endmodule

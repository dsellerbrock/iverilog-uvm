// Issue #4186: a bodiless constraint prototype is an implicit empty
// constraint block (IEEE 1800-2017/2023 18.5.1), so it is a real constraint
// and constraint_mode() must resolve and work on it (18.8). It must not
// disturb the class's other constraints.

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

class proto_only;
  rand bit [3:0] x;
  constraint p3;
  constraint low { x < 3; }
endclass

module t;
  int errors = 0;

  initial begin
    proto_only c;
    int ok;
    int i;

    c = new;
    `CHECK(c.p3.constraint_mode() == 1, "initial mode on");

    ok = c.randomize();
    `CHECK(ok == 1, "randomize with empty prototype");
    `CHECK(c.x < 3, "other constraint still applies");

    c.p3.constraint_mode(0);
    `CHECK(c.p3.constraint_mode() == 0, "mode off read back");
    for (i = 0; i < 20; i += 1) begin
      ok = c.randomize();
      `CHECK(ok == 1, "randomize with prototype disabled");
      `CHECK(c.x < 3, "other constraint applies when prototype off");
    end

    c.p3.constraint_mode(1);
    `CHECK(c.p3.constraint_mode() == 1, "mode restored");
    `CHECK(c.randomize() == 1, "randomize after restore");

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule

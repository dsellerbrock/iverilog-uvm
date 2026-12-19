// IEEE 1800-2017/2023 7.6, 7.9.11: associative map values with multiple
// fixed unpacked dimensions preserve each declared dimension for reads,
// writes, defaults, mixed declared directions, and copies.
typedef int matrix_t[4:2][1:0];
typedef int mixed_t[1:0][4:2];

class holder4373;
  matrix_t m[int];
  mixed_t x[int];
endclass

module issue4373_fixed_matrix;
  matrix_t sm[int];
  matrix_t copy_m[int];
  mixed_t sx[int];
  holder4373 c, d;
  int fails;

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      fails++;
      $display("FAIL: %s", what);
    end
  endtask

  initial begin
    c = new; d = new;

    c.m = '{7:'{'{1,2},'{3,4},'{5,6}}};
    check("class pos 4:1", c.m[7][4][1] === 1);
    check("class pos 4:0", c.m[7][4][0] === 2);
    check("class pos 3:1", c.m[7][3][1] === 3);
    check("class pos 3:0", c.m[7][3][0] === 4);
    check("class pos 2:1", c.m[7][2][1] === 5);
    check("class pos 2:0", c.m[7][2][0] === 6);
    c.m[7][4][1] = 9;
    check("class write 4:1", c.m[7][4][1] === 9);
    check("class write keeps 4:0", c.m[7][4][0] === 2);
    check("class write keeps 2:0", c.m[7][2][0] === 6);
    c.m[7][3][0] = 8;
    check("class write 3:0", c.m[7][3][0] === 8);
    check("class write keeps 3:1", c.m[7][3][1] === 3);

    c.m = '{default:'{'{10,20},'{30,40},'{50,60}}};
    check("class default empty", c.m.num() == 0);
    check("class default 4:1", c.m[5][4][1] === 10);
    check("class default 4:0", c.m[5][4][0] === 20);
    check("class default 3:1", c.m[5][3][1] === 30);
    check("class default 3:0", c.m[5][3][0] === 40);
    check("class default 2:1", c.m[5][2][1] === 50);
    check("class default 2:0", c.m[5][2][0] === 60);

    c.x = '{3:'{'{1,2,3},'{4,5,6}}};
    check("mixed 1:4", c.x[3][1][4] === 1);
    check("mixed 1:3", c.x[3][1][3] === 2);
    check("mixed 1:2", c.x[3][1][2] === 3);
    check("mixed 0:4", c.x[3][0][4] === 4);
    check("mixed 0:3", c.x[3][0][3] === 5);
    check("mixed 0:2", c.x[3][0][2] === 6);
    c.x[3][0][3] = 55;
    check("mixed write", c.x[3][0][3] === 55);
    check("mixed write keeps", c.x[3][1][3] === 2);

    c.m = '{7:'{'{1,2},'{3,4},'{5,6}}};
    d.m = c.m;
    check("copy value", d.m[7][4][1] === 1 && d.m[7][2][0] === 6);
    d.m[7][4][1] = 77;
    check("copy isolation dst", d.m[7][4][1] === 77);
    check("copy isolation src", c.m[7][4][1] === 1);
    check("copy isolation sibling", c.m[7][3][1] === 3);

    sm = '{7:'{'{1,2},'{3,4},'{5,6}}};
    check("signal 4:1", sm[7][4][1] === 1);
    check("signal 4:0", sm[7][4][0] === 2);
    check("signal 3:1", sm[7][3][1] === 3);
    check("signal 3:0", sm[7][3][0] === 4);
    check("signal 2:1", sm[7][2][1] === 5);
    check("signal 2:0", sm[7][2][0] === 6);
    sm[7][4][1] = 9;
    check("signal write 4:1", sm[7][4][1] === 9);
    check("signal write keeps 4:0", sm[7][4][0] === 2);
    check("signal write keeps 3:1", sm[7][3][1] === 3);
    sm[7][3][0] = 8;
    check("signal write 3:0", sm[7][3][0] === 8);
    check("signal write keeps 3:1b", sm[7][3][1] === 3);

    sm = '{7:'{'{1,2},'{3,4},'{5,6}}};
    copy_m = sm;
    check("signal copy value", copy_m[7][4][1] === 1
          && copy_m[7][2][0] === 6);
    copy_m[7][4][1] = 77;
    check("signal copy isolation dst", copy_m[7][4][1] === 77);
    check("signal copy isolation src", sm[7][4][1] === 1);

    sx = '{3:'{'{1,2,3},'{4,5,6}}};
    check("signal mixed 1:4", sx[3][1][4] === 1);
    check("signal mixed 0:3", sx[3][0][3] === 5);
    sx[3][0][3] = 55;
    check("signal mixed write", sx[3][0][3] === 55);
    check("signal mixed keeps", sx[3][1][3] === 2);

    if (fails) begin
      $display("FAIL: %0d checks failed", fails);
      $fatal(1, "checks failed");
    end else
      $display("PASS");
  end
endmodule

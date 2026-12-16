// IEEE 1800-2017/2023 6.22.2, 7.6, 7.9.11, 10.9.1: a dynamic array or
// queue of fixed rows can fill an associative map of fixed matrices. The
// slowest-varying array kind may differ, while every fixed suffix dimension
// must be equivalent and copied in declared order. Runtime lengths must match
// before any destination key or default is replaced.
typedef int row_t[1:0];
typedef int matrix_t[4:2][1:0];
typedef row_t row_arr_t[];
typedef row_t row_q_t[$];

class holder4374;
  matrix_t m[int];
  matrix_t maps[2][int];
endclass

module issue4374_fixed_map_variable_sources;
  holder4374 c;
  row_t d[];
  row_t q[$];
  int fails;

  function automatic row_arr_t make_d();
    row_t tmp[];
    tmp = new[3];
    tmp[0][1] = 110; tmp[0][0] = 111;
    tmp[1][1] = 120; tmp[1][0] = 121;
    tmp[2][1] = 130; tmp[2][0] = 131;
    return tmp;
  endfunction

  function automatic row_q_t make_q();
    row_t tmp[$];
    tmp.push_back('{140,141});
    tmp.push_back('{150,151});
    tmp.push_back('{160,161});
    return tmp;
  endfunction

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      fails++;
      $display("FAIL: %s", what);
    end
  endtask

`define CHECK_MATRIX(TAG,V,BASE) begin \
    check({TAG," 4:1"}, V[4][1] === (BASE) + 0); \
    check({TAG," 4:0"}, V[4][0] === (BASE) + 1); \
    check({TAG," 3:1"}, V[3][1] === (BASE) + 10); \
    check({TAG," 3:0"}, V[3][0] === (BASE) + 11); \
    check({TAG," 2:1"}, V[2][1] === (BASE) + 20); \
    check({TAG," 2:0"}, V[2][0] === (BASE) + 21); \
  end

  initial begin
    c = new;
    d = new[3];
    d[0][1] = 10; d[0][0] = 11;
    d[1][1] = 20; d[1][0] = 21;
    d[2][1] = 30; d[2][0] = 31;
    q.push_back('{40,41});
    q.push_back('{50,51});
    q.push_back('{60,61});

    c.m = '{7:d};
    check("keyed d num", c.m.num() == 1);
    `CHECK_MATRIX("keyed d", c.m[7], 10);

    c.m = '{8:q};
    check("keyed q num", c.m.num() == 1);
    `CHECK_MATRIX("keyed q", c.m[8], 40);

    c.m = '{default:d};
    check("default d num", c.m.num() == 0);
    `CHECK_MATRIX("default d", c.m[55], 10);
    d[0][1] = 999; d[1][0] = 999;
    `CHECK_MATRIX("default d isolated", c.m[66], 10);

    c.m = '{default:q};
    check("default q num", c.m.num() == 0);
    `CHECK_MATRIX("default q", c.m[-3], 40);

    c.maps[0] = '{3:'{'{210,211},'{220,221},'{230,231}}};
    c.maps[1] = '{4:'{'{240,241},'{250,251},'{260,261}}};
    c.maps[1] = '{default:q};
    check("selected maps[1] num", c.maps[1].num() == 0);
    `CHECK_MATRIX("selected maps[1]", c.maps[1][42], 40);
    check("maps[0] old key", c.maps[0].num() == 1 && c.maps[0].exists(3));
    check("maps[0] old 4:1", c.maps[0][3][4][1] === 210);
    check("maps[0] old 2:0", c.maps[0][3][2][0] === 231);
    q[0][1] = 999; q[0][0] = 998; q[1][1] = 999;
    q[2][1] = 999; q[2][0] = 998;
    `CHECK_MATRIX("default q isolated", c.m[99], 40);
    `CHECK_MATRIX("selected maps[1] isolated", c.maps[1][77], 40);

    c.m = '{4:make_d()};
    check("function d num", c.m.num() == 1);
    `CHECK_MATRIX("function d", c.m[4], 110);
    c.m = '{default:make_q()};
    check("function q num", c.m.num() == 0);
    `CHECK_MATRIX("function q", c.m[88], 140);

    c.m = '{default:'{'{290,291},'{300,301},'{310,311}}, 5:'{'{250,251},'{260,261},'{270,271}}};
    check("seed num", c.m.num() == 1 && c.m.exists(5));
    `CHECK_MATRIX("seed key 5", c.m[5], 250);
    `CHECK_MATRIX("seed default", c.m[9], 290);

    begin
      row_t short_q[$];
      row_t long_d[];
      short_q.push_back('{90,91});
      short_q.push_back('{92,93});
      long_d = new[4];
      long_d[0][1] = 30; long_d[0][0] = 31;
      long_d[1][1] = 32; long_d[1][0] = 33;
      long_d[2][1] = 34; long_d[2][0] = 35;
      long_d[3][1] = 36; long_d[3][0] = 37;

      c.m = '{6:d, 1:short_q};
      check("short preserves num", c.m.num() == 1 && c.m.exists(5)
            && !c.m.exists(6) && !c.m.exists(1));
      `CHECK_MATRIX("short preserves key 5", c.m[5], 250);
      `CHECK_MATRIX("short preserves default", c.m[9], 290);

      c.m = '{default:d, 2:long_d};
      check("long preserves num", c.m.num() == 1 && c.m.exists(5)
            && !c.m.exists(2));
      `CHECK_MATRIX("long preserves key 5", c.m[5], 250);
      `CHECK_MATRIX("long preserves default", c.m[9], 290);
    end

    if (fails) begin
      $display("FAIL: %0d checks failed", fails);
      $fatal(1, "checks failed");
    end else
      $display("PASS");
  end
endmodule

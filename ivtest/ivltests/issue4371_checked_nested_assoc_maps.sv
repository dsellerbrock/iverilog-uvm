// IEEE 1800-2017/2023 7.6, 7.8.7, 7.9.9, 7.9.11, 10.9.1: replacement of an
// associative map whose keyed or default RHS value is itself a checked map
// pattern must stage the whole candidate behind one failure flag. Nested
// markers use their own declared fixed-row count, every item is evaluated,
// and failure leaves old outer/inner keys and defaults untouched.
typedef int row_t[2];
typedef int row_arr_t[];
typedef row_t map_t[int];
typedef map_t outer_t[int];
typedef outer_t outer2_t[int];
typedef outer2_t outer3_t[int];

class C;
  outer_t maps;
  outer3_t deep;
  int calls;
  function automatic row_arr_t src(int k, input int sz);
    row_arr_t tmp;
    calls++;
    tmp = new[sz];
    if (sz > 0) tmp[0] = k * 10;
    if (sz > 1) tmp[1] = k * 10 + 1;
    return tmp;
  endfunction
endclass

module issue4371_checked_nested_assoc_maps;
  C c;
  outer_t smaps;
  int oldrow[2], olddef[2], oldout[2];
  row_arr_t short_q, d, q;
  int fails;
  int mcalls;

  function automatic row_arr_t msrc(int k, input int sz);
    row_arr_t tmp;
    mcalls++;
    tmp = new[sz];
    if (sz > 0) tmp[0] = k * 10;
    if (sz > 1) tmp[1] = k * 10 + 1;
    return tmp;
  endfunction

  task automatic ck(input string what, input bit ok);
    if (!ok) begin fails++; $display("FAIL: %s", what); end
  endtask

  initial begin
    c = new;
    oldrow = '{100,101}; olddef = '{110,111}; oldout = '{900,901};
    short_q = new[1]; short_q[0] = 9;
    d = new[2]; d[0] = 1; d[1] = 2;
    q = new[2]; q[0] = 3; q[1] = 4;

    // Whole class-property replacement: explicit entries and defaults.
    c.maps = '{default:'{default:'{1,2}}};
    c.maps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    ck("class seed key", c.maps.exists(10) && c.maps[10][1][0] == 100);
    ck("class seed inner default", c.maps[10][2][0] == 110);
    ck("class seed outer default", c.maps[55][1][0] == 900);

    c.calls = 0;
    c.maps = '{7:'{1:c.src(7,2), default:c.src(8,2)}, default:'{default:c.src(9,2)}};
    ck("class success calls", c.calls == 3);
    ck("class success old removed", !c.maps.exists(10));
    ck("class success key7", c.maps.exists(7) && c.maps.num() == 1);
    ck("class success explicit", c.maps[7][1][0] == 70 && c.maps[7][1][1] == 71);
    ck("class success inner default", c.maps[7][99][0] == 80 && c.maps[7][99][1] == 81);
    ck("class success outer default", c.maps[55][99][0] == 90 && c.maps[55][99][1] == 91);

    // Independent copies from dynamic-array sources.
    c.maps = '{7:'{1:d, default:q}, default:'{default:q}};
    d[0] = 777; q[1] = 888;
    ck("class copy explicit", c.maps[7][1][0] == 1 && c.maps[7][1][1] == 2);
    ck("class copy inner default", c.maps[7][5][0] == 3 && c.maps[7][5][1] == 4);
    ck("class copy outer default", c.maps[55][5][0] == 3 && c.maps[55][5][1] == 4);
    d[0] = 1; d[1] = 2; q[0] = 3; q[1] = 4;

    // Default-only parent replacement.
    c.calls = 0;
    c.maps = '{default:'{default:c.src(11,2)}};
    ck("class default-only calls", c.calls == 1);
    ck("class default-only empty", c.maps.num() == 0);
    ck("class default-only value", c.maps[42][99][0] == 110 && c.maps[42][99][1] == 111);

    // Later item failure keeps old outer/inner maps and defaults.
    c.maps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    c.calls = 0;
    c.maps = '{7:'{1:c.src(21,2)}, 8:'{2:c.src(22,1)}, default:'{default:c.src(23,2)}};
    ck("class fail calls", c.calls == 3);
    ck("class fail old key", c.maps.exists(10) && c.maps.num() == 1);
    ck("class fail old explicit", c.maps[10][1][0] == 100 && c.maps[10][1][1] == 101);
    ck("class fail old inner default", c.maps[10][2][0] == 110 && c.maps[10][2][1] == 111);
    ck("class fail old outer default", c.maps[55][1][0] == 900 && c.maps[55][1][1] == 901);
    ck("class fail missing keys", !c.maps.exists(7) && !c.maps.exists(8));

    // Default-only parent failure also preserves the old map.
    c.calls = 0;
    c.maps = '{default:'{default:c.src(24,1)}};
    ck("class default-only fail calls", c.calls == 1);
    ck("class default-only fail old", c.maps.exists(10) && c.maps.num() == 1);
    ck("class default-only fail old value", c.maps[10][1][0] == 100 && c.maps[10][2][0] == 110);
    ck("class default-only fail old outer default", c.maps[55][1][0] == 900);

    // Selected class property: one-index store and failure.
    c.maps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    c.maps[7] = '{1:d, default:q};
    ck("class selected success", c.maps.exists(7) && c.maps[7][1][0] == 1 && c.maps[7][5][1] == 4);
    ck("class selected keeps old", c.maps.exists(10) && c.maps[10][1][0] == 100);
    c.maps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    c.calls = 0;
    c.maps[7] = '{1:c.src(25,2), default:c.src(26,1)};
    ck("class selected fail calls", c.calls == 2);
    ck("class selected fail missing", !c.maps.exists(7));
    ck("class selected fail old", c.maps.exists(10) && c.maps[10][1][0] == 100);
    ck("class selected fail old default", c.maps[55][1][0] == 900);

    // Two-index nested selected parent uses the $ivl_assoc$store2 transaction.
    c.deep[10][1] = '{2:'{3:'{100,101}}};
    c.calls = 0;
    c.deep[7][1] = '{2:'{3:c.src(7,2)}, default:'{default:c.src(8,2)}};
    ck("store2 success calls", c.calls == 2);
    ck("store2 success keys", c.deep.exists(7) && c.deep[7].exists(1));
    ck("store2 success explicit", c.deep[7][1][2][3][0] == 70 && c.deep[7][1][2][3][1] == 71);
    ck("store2 success default", c.deep[7][1][99][99][0] == 80 && c.deep[7][1][99][99][1] == 81);
    ck("store2 success old", c.deep.exists(10) && c.deep[10][1][2][3][0] == 100);
    c.calls = 0;
    c.deep[9][1] = '{2:'{3:c.src(27,2)}, default:'{default:c.src(28,1)}};
    ck("store2 fail calls", c.calls == 2);
    ck("store2 fail missing outer", !c.deep.exists(9));
    ck("store2 fail keeps old", c.deep.exists(10) && c.deep.exists(7));
    ck("store2 fail old value", c.deep[10][1][2][3][0] == 100 && c.deep[7][1][2][3][0] == 70);

    // Whole module signal replacement, success and failure.
    smaps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    mcalls = 0;
    smaps = '{7:'{1:msrc(7,2), default:msrc(8,2)}, default:'{default:msrc(9,2)}};
    ck("signal success calls", mcalls == 3);
    ck("signal success key7", smaps.exists(7) && !smaps.exists(10) && smaps.num() == 1);
    ck("signal success explicit", smaps[7][1][0] == 70 && smaps[7][1][1] == 71);
    ck("signal success inner default", smaps[7][99][0] == 80 && smaps[7][99][1] == 81);
    ck("signal success outer default", smaps[55][99][0] == 90 && smaps[55][99][1] == 91);

    smaps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    mcalls = 0;
    smaps = '{7:'{1:msrc(7,2)}, default:'{default:msrc(8,1)}};
    ck("signal fail calls", mcalls == 2);
    ck("signal fail old key", smaps.exists(10) && smaps.num() == 1);
    ck("signal fail old explicit", smaps[10][1][0] == 100 && smaps[10][1][1] == 101);
    ck("signal fail old defaults", smaps[10][2][0] == 110 && smaps[55][1][0] == 900);
    ck("signal fail missing key", !smaps.exists(7));

    // Selected module signal assignment and failure.
    smaps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    smaps[7] = '{1:d, default:q};
    ck("signal selected success", smaps.exists(7) && smaps[7][1][0] == 1 && smaps[7][5][0] == 3);
    smaps = '{10:'{1:oldrow, default:olddef}, default:'{default:oldout}};
    smaps[7] = '{1:d, default:short_q};
    ck("signal selected fail missing", !smaps.exists(7));
    ck("signal selected fail old", smaps.exists(10) && smaps[10][1][0] == 100);
    ck("signal selected fail old default", smaps[55][1][0] == 900);

    if (fails) begin
      $display("FAIL: %0d checks failed", fails);
      $fatal(1, "checks failed");
    end else
      $display("PASS");
  end
endmodule

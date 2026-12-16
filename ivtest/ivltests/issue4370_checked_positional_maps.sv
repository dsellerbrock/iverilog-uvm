// IEEE 1800-2017/2023 7.6, 7.9.11, 8.12, 10.9.1: a fixed array, dynamic
// array, or queue of maps can be replaced by a positional pattern whose map
// items carry variable-size fixed-row values. The complete candidate is
// staged behind one shared failure flag; a size mismatch in any item leaves
// every destination slot and the outer length unchanged after all items run.
typedef int row_t[2];
typedef row_t map_t[int];
typedef int row_arr_t[];

class C;
  map_t maps[2];
  map_t qmaps[$];
  map_t dmaps[];
  C peer;
  int calls;
  int bad;
  function automatic row_arr_t src(int k);
    row_arr_t tmp;
    calls++;
    if (peer != null) begin
      C next;
      next = peer;
      peer = null;
      next.install();
    end
    tmp = new[(bad == 1 || (bad == 2 && k == 1)) ? 1 : 2];
    tmp[0] = k ? 41 : 31;
    tmp[1] = k ? 42 : 32;
    return tmp;
  endfunction
  function automatic void install();
    maps = '{'{10:src(0)}, '{20:src(1)}};
  endfunction
endclass

class H;
  int v;
  function new(int x); v = x; endfunction
endclass

module issue4370_checked_positional_maps;
  C c, c2;
  map_t smaps[2], sqmaps[$], sdmaps[];
  int d[];
  int q[$];
  int fails;
  H h0, h1, h2;
  H hs[];
  typedef H hrow_t[2];
  typedef hrow_t hmap_t[int];
  hmap_t hmaps[2];

  task automatic check(input string what, input bit ok);
    if (!ok) begin fails++; $display("FAIL: %s", what); end
  endtask
  task automatic check_map(input string tag, input map_t m,
                           input int key, input int a, input int b);
    check({tag," exists"}, m.exists(key));
    check({tag," a"}, m[key][0] === a);
    check({tag," b"}, m[key][1] === b);
  endtask

  initial begin
    c = new; c2 = new;
    d = new[2]; d[0] = 1; d[1] = 2;
    q.push_back(5); q.push_back(6);

    // A source function reenters the same assignment on a separate object.
    c.peer = c2;
    c.install();
    check("reentrant c calls", c.calls == 2);
    check("reentrant c2 calls", c2.calls == 2);
    check_map("reentrant c[0]", c.maps[0], 10, 31, 32);
    check_map("reentrant c[1]", c.maps[1], 20, 41, 42);
    check_map("reentrant c2[0]", c2.maps[0], 10, 31, 32);
    check_map("reentrant c2[1]", c2.maps[1], 20, 41, 42);

    // The inner reentrant replacement fails while the outer one succeeds.
    c2.maps = '{'{70:d}, '{71:d}};
    c2.bad = 2; c.calls = 0; c2.calls = 0; c.peer = c2;
    c.install();
    check("reentrant fail calls", c.calls == 2 && c2.calls == 2);
    check_map("reentrant fail old0", c2.maps[0], 70, 1, 2);
    check_map("reentrant fail old1", c2.maps[1], 71, 1, 2);
    check_map("reentrant fail new0", c.maps[0], 10, 31, 32);
    check_map("reentrant fail new1", c.maps[1], 20, 41, 42);
    c2.bad = 0;

    c.qmaps.push_back('{91:'{90,91}});
    c.qmaps.push_back('{92:'{920,921}});
    c.qmaps.push_back('{93:'{930,931}});
    c.dmaps = new[3];
    c.dmaps[0] = '{94:'{940,941}};
    c.dmaps[1] = '{95:'{950,951}};
    c.dmaps[2] = '{96:'{960,961}};
    smaps[0] = '{71:'{710,711}}; smaps[1] = '{72:'{720,721}};
    sqmaps.push_back('{81:'{810,811}}); sqmaps.push_back('{82:'{820,821}});
    sdmaps = new[2]; sdmaps[0] = '{83:'{830,831}}; sdmaps[1] = '{84:'{840,841}};

    // A good earlier map followed by a short row keeps every old slot.
    begin
      int short_q[$];
      short_q.push_back(9);
      c.maps = '{'{1:d}, '{2:short_q}};
      check_map("fixed fail old0", c.maps[0], 10, 31, 32);
      check_map("fixed fail old1", c.maps[1], 20, 41, 42);
      check("fixed fail old keys", !c.maps[0].exists(1) && !c.maps[1].exists(2));

      c.qmaps = '{'{1:d}, '{2:short_q}};
      check("qmaps fail len", c.qmaps.size() == 3);
      check_map("qmaps fail old0", c.qmaps[0], 91, 90, 91);
      check_map("qmaps fail old2", c.qmaps[2], 93, 930, 931);

      c.dmaps = '{'{1:d}, '{2:short_q}};
      check("dmaps fail len", c.dmaps.size() == 3);
      check_map("dmaps fail old0", c.dmaps[0], 94, 940, 941);
      check_map("dmaps fail old2", c.dmaps[2], 96, 960, 961);

      smaps = '{'{1:d}, '{2:short_q}};
      c.maps = '{'{default:d}, '{2:short_q}};
      check_map("default fail old0", c.maps[0], 10, 31, 32);
      check_map("default fail old1", c.maps[1], 20, 41, 42);

      check_map("smaps fail old0", smaps[0], 71, 710, 711);
      check_map("smaps fail old1", smaps[1], 72, 720, 721);
      sqmaps = '{'{1:d}, '{2:short_q}};
      check("sqmaps fail len", sqmaps.size() == 2);
      check_map("sqmaps fail old0", sqmaps[0], 81, 810, 811);
      sdmaps = '{'{1:d}, '{2:short_q}};
      check("sdmaps fail len", sdmaps.size() == 2);
      check_map("sdmaps fail old0", sdmaps[0], 83, 830, 831);
    end

    // Successful replacements remove stale keys, copy rows by value, and keep
    // declared key order and class-handle identity.
    c.maps = '{'{1:d}, '{2:q}};
    check_map("fixed ok0", c.maps[0], 1, 1, 2);
    check_map("fixed ok1", c.maps[1], 2, 5, 6);
    d[0] = 777; q[1] = 888;
    check_map("fixed isolated d", c.maps[0], 1, 1, 2);
    check_map("fixed isolated q", c.maps[1], 2, 5, 6);
    d[0] = 1; q[1] = 6;
    begin
      int kk;
      check("map order1", c.maps[0].first(kk) == 1 && kk == 1);
      check("map order2", c.maps[1].first(kk) == 1 && kk == 2);
    end

    c.maps = '{'{default:d}, '{2:q}};
    check("default ok num", c.maps[0].num() == 0);
    check("default ok val0", c.maps[0][55][0] === 1);
    check("default ok val1", c.maps[0][55][1] === 2);
    check_map("default ok explicit", c.maps[1], 2, 5, 6);

    c.qmaps = '{'{3:d}, '{4:q}};
    check("qmaps ok len", c.qmaps.size() == 2);
    check_map("qmaps ok0", c.qmaps[0], 3, 1, 2);
    check_map("qmaps ok1", c.qmaps[1], 4, 5, 6);
    c.dmaps = '{'{5:d}, '{6:q}};
    check("dmaps ok len", c.dmaps.size() == 2);
    check_map("dmaps ok0", c.dmaps[0], 5, 1, 2);
    check_map("dmaps ok1", c.dmaps[1], 6, 5, 6);
    smaps = '{'{7:d}, '{8:q}};
    check_map("smaps ok0", smaps[0], 7, 1, 2);
    check_map("smaps ok1", smaps[1], 8, 5, 6);
    sqmaps = '{'{9:d}, '{10:q}};
    check("sqmaps ok len", sqmaps.size() == 2);
    check_map("sqmaps ok0", sqmaps[0], 9, 1, 2);
    check_map("sqmaps ok1", sqmaps[1], 10, 5, 6);
    sdmaps = '{'{11:d}, '{12:q}};
    check("sdmaps ok len", sdmaps.size() == 2);
    check_map("sdmaps ok0", sdmaps[0], 11, 1, 2);
    check_map("sdmaps ok1", sdmaps[1], 12, 5, 6);

    h0 = new(1); h1 = new(2); h2 = new(3);
    hs = new[2]; hs[0] = h0; hs[1] = h1;
    hmaps = '{'{1:hs}, '{2:hs}};
    check("handle id0", hmaps[0][1][0] == h0);
    check("handle id1", hmaps[0][1][1] == h1);
    check("handle id2", hmaps[1][2][0] == h0);
    hs[0] = h2;
    check("handle shared", hmaps[1][2][0] == h0);
    check("handle identity", hmaps[1][2][0] != h2);
    h0.v = 77;
    check("handle object shared", hmaps[1][2][0] == h0);

    // Independent forked assignments against separate objects.
    d = new[2]; d[0] = 211; d[1] = 212;
    q.delete(); q.push_back(311); q.push_back(312);
    fork
      c.maps = '{'{21:d}, '{22:d}};
      c2.maps = '{'{31:q}, '{32:q}};
    join
    check("fork c", c.maps[0][21][0] == 211 && c.maps[1][22][1] == 212);
    check("fork c2", c2.maps[0][31][0] == 311 && c2.maps[1][32][1] == 312);

    if (fails) begin
      $display("FAIL: %0d checks failed", fails);
      $fatal(1, "checks failed");
    end else
      $display("PASS");
  end
endmodule

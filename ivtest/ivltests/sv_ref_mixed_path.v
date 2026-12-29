module sv_ref_mixed_path;
  class C;
    int x;
    int cf[3:2];
    int cq[$];
    int rq[2][$];
    int rows[2][3:2];
    int fq[3:2][$];
    function new(int v);
      x = v;
    endfunction
  endclass

  int q[3:2][$];
  int qf[$][3:2];
  C h[3:2];
  C hf[3:2];
  C qc[$];
  integer bad;
  logic [95:0] wide;
  logic signed [1:0] neg;

  task automatic take(ref int v);
    v = 99;
  endtask

  task automatic check_alias_q(ref int v);
    q[3].push_front(42);
    if (v !== 2)
      $fatal(1, "q alias value was %0d", v);
    v = 77;
    if (q[3][0] !== 42 || q[3][1] !== 1 || q[3][2] !== 77
        || q[2].size() != 1)
      $fatal(1, "q alias shift failed: %0d %0d %0d size %0d",
             q[3][0], q[3][1], q[3][2], q[2].size());
  endtask

  task automatic check_alias_qf(ref int v);
    if (v !== 10)
      $fatal(1, "qf alias value was %0d", v);
    v = 66;
    if (qf[0][3] !== 66 || qf[0][2] !== 20
        || qf[1][3] !== 30 || qf[1][2] !== 40)
      $fatal(1, "qf alias write failed: %0d %0d %0d %0d",
             qf[0][3], qf[0][2], qf[1][3], qf[1][2]);
  endtask

  task automatic check_alias_h(ref int v, C old_c);
    h[3] = new(5);
    if (v !== 4 || old_c.x !== 4)
      $fatal(1, "h receiver alias changed: %0d %0d", v, old_c.x);
    v = 55;
    if (old_c.x !== 55 || h[3].x === 55)
      $fatal(1, "h receiver alias wrote wrong object: old=%0d new=%0d",
             old_c.x, h[3].x);
  endtask

  task automatic check_alias_hcq(ref int v, C old_c);
    old_c.cq.push_front(3);
    if (v !== 2)
      $fatal(1, "hcq alias value was %0d", v);
    v = 88;
    if (old_c.cq[0] !== 3 || old_c.cq[1] !== 1 || old_c.cq[2] !== 88)
      $fatal(1, "hcq alias shift failed: %0d %0d %0d",
             old_c.cq[0], old_c.cq[1], old_c.cq[2]);
  endtask

  task automatic check_alias_hcf(ref int v, C old_c);
    h[3] = new(6);
    if (v !== 7 || old_c.cf[3] !== 7)
      $fatal(1, "hcf receiver alias changed: %0d %0d", v, old_c.cf[3]);
    v = 91;
    if (old_c.cf[3] !== 91 || h[3].cf[3] === 91)
      $fatal(1, "hcf receiver alias wrote wrong object");
  endtask

  task automatic check_alias_qcx(ref int v, C old_c);
    qc[0] = new(8);
    if (v !== 9 || old_c.x !== 9)
      $fatal(1, "qcx receiver alias changed: %0d %0d", v, old_c.x);
    v = 92;
    if (old_c.x !== 92 || qc[0].x === 92)
      $fatal(1, "qcx receiver alias wrote wrong object");
  endtask

  task automatic write_only(ref int v);
    v = 123;
  endtask

  initial begin
    C old_c;
    int cq3_before, cf3_before, row3_before, fq3_before;

    // Fixed array slot of a queue, following a queue shift.
    q[3] = '{1, 2};
    q[2] = '{5};
    check_alias_q(q[3][1]);
    if (q[3][0] !== 42 || q[3][1] !== 1 || q[3][2] !== 77)
      $fatal(1, "q fixed slot failed");

    // Fixed word inside a variable-size queue element.
    qf = '{'{10, 20}, '{30, 40}};
    check_alias_qf(qf[0][3]);

    // Indexed class receiver: property must stay tied to the old handle
    // when the fixed-array slot is reassigned while the alias is live.
    h[3] = new(4);
    old_c = h[3];
    check_alias_h(h[3].x, old_c);

    // Indexed class receiver with a fixed-array property word.
    h[3] = new(7);
    old_c = h[3];
    old_c.cf[3] = 7;
    check_alias_hcf(h[3].cf[3], old_c);

    // Indexed class receiver with a queue property element.
    h[3] = new(8);
    old_c = h[3];
    old_c.cq = '{1, 2};
    check_alias_hcq(h[3].cq[1], old_c);

    // Queue-selected class receiver reassigned while the alias is live.
    old_c = new(9);
    qc.push_back(old_c);
    check_alias_qcx(qc[0].x, old_c);

    // Fixed class array selected receiver, fixed-array property word.
    hf[3] = new(10);
    hf[3].cf[3] = 11;
    take(hf[3].cf[3]);
    if (hf[3].cf[3] !== 99 || hf[3].cf[2] !== 0)
      $fatal(1, "hf fixed property word failed");

    // Fixed property queue row and queue row element.
    h[3] = new(12);
    h[3].rq[0] = '{13, 14};
    take(h[3].rq[0][1]);
    if (h[3].rq[0][1] !== 99 || h[3].rq[0][0] !== 13)
      $fatal(1, "rq row element failed");
    h[3].fq[3] = '{17, 18};
    take(h[3].fq[3][1]);
    if (h[3].fq[3][0] !== 17 || h[3].fq[3][1] !== 99)
      $fatal(1, "fq row element failed");

    // Fixed property scalar and multi-dimensional scalar words.
    h[3].rows[0][3] = 15;
    h[3].rows[0][2] = 16;
    take(h[3].rows[0][3]);
    if (h[3].rows[0][3] !== 99 || h[3].rows[0][2] !== 16)
      $fatal(1, "rows fixed word failed");

    // Invalid fixed indices must not select any valid slot.
    cq3_before = h[3].cq.size();
    cf3_before = h[3].cf[3];
    row3_before = h[3].rows[0][3];
    fq3_before = h[3].fq[3][1];

    bad = 'x;
    write_only(q[bad][1]);
    write_only(h[bad].x);
    write_only(hf[bad].cf[3]);
    write_only(h[3].cf[bad]);
    write_only(h[3].rq[bad][1]);
    write_only(h[3].fq[bad][1]);
    write_only(h[3].rows[0][bad]);
    write_only(h[3].rows[bad][3]);
    write_only(qf[bad][3]);

    bad = 5;
    write_only(q[bad][1]);
    write_only(h[bad].x);
    write_only(hf[bad].cf[3]);
    write_only(h[3].cf[bad]);
    write_only(h[3].rq[bad][1]);
    write_only(h[3].fq[bad][1]);
    write_only(h[3].rows[0][bad]);
    write_only(h[3].rows[bad][3]);
    write_only(qf[bad][3]);

    bad = -1;
    write_only(q[bad][1]);
    write_only(h[bad].x);
    write_only(hf[bad].cf[3]);
    write_only(h[3].cf[bad]);
    write_only(h[3].rq[bad][1]);
    write_only(h[3].fq[bad][1]);
    write_only(h[3].rows[0][bad]);
    write_only(h[3].rows[bad][3]);
    write_only(qf[bad][3]);

    wide = 96'h1_0000_0000;
    write_only(q[wide][1]);
    write_only(h[wide].x);
    write_only(hf[wide].cf[3]);

    neg = -2;
    write_only(q[neg][1]);
    write_only(h[neg].x);

    if (q[3][1] !== 1 || q[3][2] !== 77 || q[2][0] !== 5)
      $fatal(1, "invalid index changed q");
    if (qf[0][3] !== 66 || qf[0][2] !== 20
        || qf[1][3] !== 30 || qf[1][2] !== 40)
      $fatal(1, "invalid index changed qf: %0d %0d %0d %0d",
             qf[0][3], qf[0][2], qf[1][3], qf[1][2]);
    if (h[3].x !== 12 || h[3].cf[3] !== cf3_before
        || h[3].cq.size() != cq3_before || h[3].rq[0][1] !== 99
        || h[3].fq[3][1] !== fq3_before
        || h[3].rows[0][3] !== row3_before
        || h[3].rows[0][2] !== 16)
      $fatal(1, "invalid index changed h storage: x=%0d cf3=%0d cqsize=%0d rq01=%0d fq31=%0d rows03=%0d rows02=%0d",
             h[3].x, h[3].cf[3], h[3].cq.size(), h[3].rq[0][1],
             h[3].fq[3][1], h[3].rows[0][3], h[3].rows[0][2]);
    if (hf[3].cf[3] !== 99 || hf[3].cf[2] !== 0)
      $fatal(1, "invalid index changed hf");

    $display("PASS");
  end
endmodule

module top;
  class holder;
    shortreal cq[$];
    shortreal cd[];
    shortreal caa[string];
    shortreal cda[];
  endclass

  shortreal q[$];
  shortreal qb[$:2];
  shortreal d[];
  shortreal aa[string];
  shortreal aad[string];
  shortreal da[];
  shortreal fix[0:2];
  real r[$];
  real rd[];
  real ra[int];
  holder h;
  shortreal s01, s02, s03, sbig;
  real r01, rbig;

  task automatic check(real actual, real expected, string what);
    if (actual != expected)
      $fatal(1, "%s: got %.12f expected %.12f", what, actual, expected);
  endtask

  initial begin
    s01 = 0.1;
    s02 = 0.2;
    s03 = 0.3;
    sbig = 16777217;
    r01 = 0.1;
    rbig = 16777217;

    q = '{0.1, 16777217};
    check(q[0], s01, "queue literal element");
    check(q[1], sbig, "queue literal rounding");
    q.push_back(0.2);
    q.push_front(0.3);
    q.insert(1, 0.1);
    check(q[0], s03, "queue push_front");
    check(q[1], s01, "queue insert");
    check(q[4], s02, "queue push_back");

    q.delete();
    q.push_back(0.1);
    q.push_back(16777217);
    check(q[0], s01, "queue push_back shortreal");
    check(q[1], sbig, "queue push_back rounding");

    q = '{0.1, 0.2, 0.3, 16777217};
    qb = q;
    check(qb.size(), 3, "bounded queue assignment size");
    check(qb[0], s01, "bounded queue element");
    check(qb[2], s03, "bounded queue trimmed rounding");

    d = new[2];
    d[0] = 0.1;
    d[1] = 16777217;
    check(d[0], s01, "dynamic array write");
    check(d[1], sbig, "dynamic array rounding");
    d = new[3](d);
    check(d.size(), 3, "dynamic array new[3] size");
    check(d[0], s01, "dynamic array copy element");
    check(d[1], sbig, "dynamic array copy rounding");
    check(d[2], 0.0, "dynamic array new element default");

    da = new[1];
    da[0] = 0.1;
    check(da[0], s01, "second dynamic array write");

    aa["a"] = 0.1;
    aa["b"] = 16777217;
    check(aa["a"], s01, "associative write");
    check(aa["b"], sbig, "associative rounding");
    aad = '{default: 0.1};
    aad["x"] = 16777217;
    check(aad["x"], sbig, "associative explicit entry");
    check(aad["missing"], s01, "associative explicit default");
    aad = aa;
    check(aad["a"], s01, "associative copy");
    check(aad["b"], sbig, "associative copy rounding");

    fix[0] = 0.1;
    fix[1] = 0.2;
    fix[2] = 16777217;
    qb.delete();
    qb = fix;
    check(qb.size(), 3, "fixed-to-queue size");
    check(qb[0], s01, "fixed-to-queue element");
    check(qb[1], s02, "fixed-to-queue second element");
    check(qb[2], sbig, "fixed-to-queue rounding");
    d = new[3](fix);
    check(d.size(), 3, "fixed-to-dynamic size");
    check(d[0], s01, "fixed-to-dynamic element");
    check(d[1], s02, "fixed-to-dynamic second element");
    check(d[2], sbig, "fixed-to-dynamic rounding");

    h = new;
    h.cq = '{0.1, 16777217};
    h.cq.push_back(0.2);
    check(h.cq[0], s01, "class queue element");
    check(h.cq[1], sbig, "class queue rounding");
    check(h.cq[2], s02, "class queue mutation");
    h.cd = new[2];
    h.cd[0] = 0.1;
    h.cd[1] = 16777217;
    check(h.cd[0], s01, "class dynamic array element");
    check(h.cd[1], sbig, "class dynamic array rounding");
    h.caa["k"] = 0.1;
    check(h.caa["k"], s01, "class associative element");
    h.cda = new[3](fix);
    check(h.cda[0], s01, "class fixed-to-dynamic element");
    check(h.cda[2], sbig, "class fixed-to-dynamic rounding");

    r = '{0.1, 16777217};
    r.push_back(0.2);
    check(r[0], r01, "real queue control");
    check(r[1], rbig, "real queue double precision");
    rd = new[2];
    rd[0] = 0.1;
    rd[1] = 16777217;
    check(rd[0], r01, "real dynamic array control");
    check(rd[1], rbig, "real dynamic array double precision");
    ra[0] = 16777217;
    check(ra[0], rbig, "real associative control");

    q.delete();
    q.push_back(0.0);
    d = new[1];
    d[0] = 0.0;
    da = new[1];
    da[0] = 0.0;
    aa.delete();
    aa["k"] = 0.0;
    r.delete();
    r.push_back(0.0);
    ra[0] = 0.0;

    $vpi_write_cases;

    check(q[0], s01, "VPI shortreal queue write");
    check(d[0], sbig, "VPI shortreal dynamic array write");
    check(da[0], s01, "VPI shortreal dynamic array write 2");
    check(aa["k"], sbig, "VPI shortreal associative write");
    check(r[0], r01, "VPI real queue control");
    check(ra[0], rbig, "VPI real associative control");

    $display("PASSED");
    $finish;
  end
endmodule

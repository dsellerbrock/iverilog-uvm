class finite_active;
  rand real q[$];
  rand real da[];
  constraint shape { q.size() == 2; da.size() == 2; }
  constraint domains {
    q[0] inside {1.25, 1.5};
    q[1] inside {1.25, 1.75, 2.25};
    da[0] inside {2.5, 3.5};
    da[1] inside {2.5, 4.5};
  }
  constraint distinct { unique {q}; unique {da}; }
endclass

class mixed_active;
  rand real q[$];
  rand real peer;
  real frozen;
  constraint shape {
    q.size() == 1;
    q[0] inside {1.25, 1.5};
    peer inside {1.25, 1.5, 1.75};
  }
  constraint distinct { unique {q, peer, frozen}; }
endclass

class frozen_active;
  rand real q[$];
  constraint shape {
    q.size() == 2;
    q[0] inside {1.25, 1.5};
    q[1] inside {1.25, 1.5};
  }
  constraint distinct { unique {q}; }
endclass

class no_size_active;
  rand real q[$];
  constraint shape {
    q[0] inside {1.25, 1.5};
    q[1] inside {1.25, 1.5};
  }
  constraint distinct { unique {q}; }
endclass

class exhausted_active;
  rand real q[$];
  constraint shape {
    q.size() == 2;
    foreach (q[i]) q[i] inside {1.25};
  }
  constraint distinct { unique {q}; }
endclass

class interval_active;
  rand real q[$];
  constraint shape {
    q.size() == 2;
    foreach (q[i]) q[i] inside {[0.25:0.75]};
    q[0] < q[1];
  }
  constraint distinct { unique {q}; }
endclass

class bounded_active;
  rand real bq[$:1];
  constraint shape {
    bq.size() == 2;
    foreach (bq[i]) bq[i] inside {1.0, 2.0};
  }
  constraint distinct { unique {bq}; }
endclass

module issue4034_active_real_unique;
  finite_active f;
  mixed_active m;
  frozen_active z;
  no_size_active s;
  exhausted_active e;
  interval_active n;
  bounded_active b;
  integer qseen[2][3];
  integer dseen[2][2];
  integer i, j, low_count;
  string saved_rng;

  initial begin
    f = new;
    f.srandom(4034);
    foreach (qseen[i,j]) begin qseen[i][j] = 0; dseen[i][j] = 0; end
    repeat (400) begin
      if (!f.randomize()) $fatal(1, "Active finite real uniqueness failed");
      if (f.q.size() != 2 || f.da.size() != 2)
        $fatal(1, "Active real container size was not resized");
      if (f.q[0] == 1.25) i = 0;
      else if (f.q[0] == 1.5) i = 1;
      else $fatal(1, "Queue first value outside domain");
      if (f.q[1] == 1.25) j = 0;
      else if (f.q[1] == 1.75) j = 1;
      else if (f.q[1] == 2.25) j = 2;
      else $fatal(1, "Queue second value outside domain");
      if (f.q[0] == f.q[1] || (i == 0 && j == 0))
        $fatal(1, "Queue duplicate accepted");
      qseen[i][j]++;
      if (f.da[0] == 2.5) i = 0;
      else if (f.da[0] == 3.5) i = 1;
      else $fatal(1, "Dynamic-array first value outside domain");
      if (f.da[1] == 2.5) j = 0;
      else if (f.da[1] == 4.5) j = 1;
      else $fatal(1, "Dynamic-array second value outside domain");
      if (f.da[0] == f.da[1])
        $fatal(1, "Dynamic-array duplicate accepted");
      dseen[i][j]++;
    end
    if (qseen[0][0] != 0 || dseen[0][0] != 0
        || qseen[0][1] == 0 || qseen[0][2] == 0
        || qseen[1][0] == 0 || qseen[1][1] == 0 || qseen[1][2] == 0
        || dseen[0][1] == 0 || dseen[1][0] == 0 || dseen[1][1] == 0)
      $fatal(1, "Incorrect legal support for active real uniqueness");
    low_count = qseen[0][1] + qseen[0][2];
    if (low_count < 110 || low_count > 210)
      $fatal(1, "Expected 2/5 of queue draws at 1.25, got %0d/400", low_count);

    m = new;
    m.frozen = 1.25;
    m.srandom(4034);
    repeat (16) begin
      if (!m.randomize() || m.q.size() != 1)
        $fatal(1, "Mixed active/state real uniqueness failed");
      if (m.frozen != 1.25 || m.q[0] != 1.5 || m.peer != 1.75)
        $fatal(1, "Frozen state peer did not exclude active leaves");
    end

    z = new;
    z.q = {1.25, 1.25};
    z.q[1].rand_mode(0);
    z.srandom(4034);
    if (!z.randomize() || z.q[0] != 1.5 || z.q[1] != 1.25)
      $fatal(1, "Frozen element was not preserved or excluded");
    z.q[0] = 1.25;
    z.q[0].rand_mode(0);
    saved_rng = z.get_randstate();
    if (z.randomize())
      $fatal(1, "Colliding frozen active elements were accepted");
    if (z.q[0] != 1.25 || z.q[1] != 1.25
        || z.get_randstate() != saved_rng)
      $fatal(1, "Failed active uniqueness changed values or RNG state");

    s = new;
    s.q = {1.25, 1.25};
    s.srandom(4034);
    repeat (8) begin
      if (!s.randomize() || s.q.size() != 2 || s.q[0] == s.q[1])
        $fatal(1, "Active uniqueness without a size constraint failed");
    end

    e = new;
    e.q = {3.0, 4.0};
    saved_rng = e.get_randstate();
    if (e.randomize())
      $fatal(1, "Exhausted active real uniqueness was accepted");
    if (e.q.size() != 2 || e.q[0] != 3.0 || e.q[1] != 4.0
        || e.get_randstate() != saved_rng)
      $fatal(1, "Exhausted active uniqueness changed values or RNG state");

    n = new;
    n.srandom(4034);
    repeat (24) begin
      if (!n.randomize() || n.q.size() != 2)
        $fatal(1, "Interval active real uniqueness failed");
      if (n.q[0] < 0.25 || n.q[0] > 0.75
          || n.q[1] < 0.25 || n.q[1] > 0.75
          || !(n.q[0] < n.q[1]))
        $fatal(1, "Interval/inequality predicate violated");
    end

    b = new;
    b.srandom(4034);
    repeat (16) begin
      if (!b.randomize() || b.bq.size() != 2)
        $fatal(1, "Bounded active real queue failed");
      if (b.bq[0] == b.bq[1]
          || (b.bq[0] != 1.0 && b.bq[0] != 2.0)
          || (b.bq[1] != 1.0 && b.bq[1] != 2.0))
        $fatal(1, "Bounded queue uniqueness or domain violated");
    end
    $display("PASSED");
  end
endmodule

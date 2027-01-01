class real_containers_3931;
  rand real da[];
  rand real q[$];
  rand real db[];

  function new();
    da = new[3];
    q = new[2];
    db = new[3];
    foreach (da[i]) da[i] = 0.0;
    foreach (q[i]) q[i] = 0.0;
    foreach (db[i]) db[i] = 0.0;
  endfunction

  constraint array_ranges {
    foreach (da[i]) {
      if (i == 0)
        da[i] inside {[10.25:10.75], [-4.5:-4.0]};
      else if (i == 1)
        da[i] inside {[i + 1.375 : i + 1.375]};
      else
        da[i] inside {[i + 0.125 : i + 0.875], [-(i + 1.5) : -(i + 1.0)]};
    }
  }

  constraint queue_ranges {
    foreach (q[i]) {
      if (i == 0)
        q[i] inside {[-3.75:-2.25], [2.5:2.75]};
      else
        q[i] inside {7.5, [i + 0.25 : i + 0.75]};
    }
  }

  constraint alias_ranges {
    foreach (db[i]) {
      if (i == 0)
        db[i] inside {[-10.0:-9.5], [20.25:20.5]};
      else
        db[i] inside {[i + 0.5 : i + 1.0]};
    }
  }
endclass

class real_dynamic_unsupported;
  rand real a[];
  rand real q[$];
  rand bit arm;

  function new();
    a = new[2];
    q = new[2];
    a[0] = 0.0; a[1] = 0.0;
    q[0] = 0.0; q[1] = 0.0;
  endfunction

  constraint ranges {
    foreach (a[i]) a[i] inside {[0.25:0.75], [-1.5:-1.0]};
    foreach (q[i]) q[i] inside {0.5, 1.5};
  }
  constraint coupled { a[0] < a[1]; }
  constraint dependent { arm == (a[0] < 0.5); }
  constraint preferred { soft q[0] < 1.0; }
endclass

module test;
  real_containers_3931 a, b;
  real_dynamic_unsupported u;
  string rng_before;
  real save_da0, save_da2, save_q1, save_db0, save_db1, save_db2;
  bit saw_da_low, saw_da_high;
  bit saw_q_low, saw_q_high;
  bit saw_db_low, saw_db_high;
  integer i;

  initial begin
    a = new;
    b = new;
    a.srandom(3931);
    b.srandom(3931);
    repeat (32) begin
      if (!a.randomize() || !b.randomize())
        $fatal(1, "Finite real container solve failed");
      if (a.da.size() != 3 || a.q.size() != 2 || a.db.size() != 3
          || b.da.size() != 3 || b.q.size() != 2 || b.db.size() != 3)
        $fatal(1, "Randomization changed a container size");
      for (i = 0; i < 3; i++) begin
        if ($realtobits(a.da[i]) !== $realtobits(b.da[i]))
          $fatal(1, "Replay diverged for dynamic array element %0d", i);
        if ($realtobits(a.db[i]) !== $realtobits(b.db[i]))
          $fatal(1, "Replay diverged for aliased array element %0d", i);
      end
      for (i = 0; i < 2; i++)
        if ($realtobits(a.q[i]) !== $realtobits(b.q[i]))
          $fatal(1, "Replay diverged for queue element %0d", i);

      if (!(a.da[0] >= 10.25 && a.da[0] <= 10.75)
          && !(a.da[0] >= -4.5 && a.da[0] <= -4.0))
        $fatal(1, "da[0] outside its union (%g)", a.da[0]);
      if (a.da[0] < 0.0) saw_da_low = 1; else saw_da_high = 1;
      if (a.da[1] != 2.375)
        $fatal(1, "Indexed singleton da[1] changed (%g)", a.da[1]);
      if (!(a.da[2] >= 2.125 && a.da[2] <= 2.875)
          && !(a.da[2] >= -3.5 && a.da[2] <= -3.0))
        $fatal(1, "da[2] outside its union (%g)", a.da[2]);

      if (!(a.q[0] >= -3.75 && a.q[0] <= -2.25)
          && !(a.q[0] >= 2.5 && a.q[0] <= 2.75))
        $fatal(1, "q[0] outside its union (%g)", a.q[0]);
      if (a.q[0] < 0.0) saw_q_low = 1; else saw_q_high = 1;
      if (a.q[1] != 7.5
          && !(a.q[1] >= 1.25 && a.q[1] <= 1.75))
        $fatal(1, "q[1] outside its union (%g)", a.q[1]);

      if (!(a.db[0] >= -10.0 && a.db[0] <= -9.5)
          && !(a.db[0] >= 20.25 && a.db[0] <= 20.5))
        $fatal(1, "db[0] outside its aliased union (%g)", a.db[0]);
      if (a.db[0] < 0.0) saw_db_low = 1; else saw_db_high = 1;
      if (!(a.db[1] >= 1.5 && a.db[1] <= 2.0))
        $fatal(1, "db[1] outside its interval (%g)", a.db[1]);
      if (!(a.db[2] >= 2.5 && a.db[2] <= 3.0))
        $fatal(1, "db[2] outside its interval (%g)", a.db[2]);
    end
    if (!saw_da_low || !saw_da_high || !saw_q_low || !saw_q_high
        || !saw_db_low || !saw_db_high)
      $fatal(1, "A disjoint union branch was never sampled");

    a.da[1] = 2.375;
    a.da[1].rand_mode(0);
    a.q[0] = 2.625;
    a.q[0].rand_mode(0);
    if (!a.randomize())
      $fatal(1, "In-range disabled container leaf was rejected");
    if (a.da[1] != 2.375 || a.q[0] != 2.625)
      $fatal(1, "In-range disabled container leaf changed");

    a.da[1] = 5.0;
    save_da0 = a.da[0];
    save_da2 = a.da[2];
    save_q1 = a.q[1];
    save_db0 = a.db[0];
    save_db1 = a.db[1];
    save_db2 = a.db[2];
    rng_before = a.get_randstate();
    if (a.randomize())
      $fatal(1, "Out-of-range disabled container leaf was accepted");
    if (a.da.size() != 3 || a.q.size() != 2 || a.db.size() != 3)
      $fatal(1, "Failed solve changed a container size");
    if ($realtobits(a.da[0]) !== $realtobits(save_da0)
        || $realtobits(a.da[2]) !== $realtobits(save_da2)
        || $realtobits(a.q[1]) !== $realtobits(save_q1)
        || $realtobits(a.db[0]) !== $realtobits(save_db0)
        || $realtobits(a.db[1]) !== $realtobits(save_db1)
        || $realtobits(a.db[2]) !== $realtobits(save_db2)
        || a.da[1] != 5.0 || a.q[0] != 2.625)
      $fatal(1, "Failed solve changed a leaf");
    if (a.get_randstate() != rng_before)
      $fatal(1, "Failed solve changed the RNG state");

    u = new;
    u.srandom(3931);
    u.a[0] = 0.375;
    u.a[1] = -1.25;
    u.q[0] = 0.5;
    u.q[1] = 1.5;
    u.arm = 0;
    u.coupled.constraint_mode(0);
    u.dependent.constraint_mode(0);
    u.preferred.constraint_mode(0);
    if (!u.randomize())
      $fatal(1, "Independent real container ranges failed");
    u.a = '{0.375, -1.25};
    u.q = '{0.5, 1.5};
    u.arm = 0;
    u.coupled.constraint_mode(1);
    if (u.randomize())
      $fatal(1, "Coupled real container leaves were accepted");
    u.coupled.constraint_mode(0);
    u.dependent.constraint_mode(1);
    if (u.randomize())
      $fatal(1, "Container leaf coupled to an integral variable was accepted");
    u.dependent.constraint_mode(0);
    u.preferred.constraint_mode(1);
    if (u.randomize())
      $fatal(1, "Real container leaf with a soft preference was accepted");
    if (u.a[0] != 0.375 || u.a[1] != -1.25
        || u.q[0] != 0.5 || u.q[1] != 1.5 || u.arm != 0)
      $fatal(1, "Unsupported real container solve changed the object");
    $display("PASSED");
  end
endmodule

// IEEE 1800-2017/2023 7.10.1, 10.4.1 and 11.4.2: queue `$' l-values and
// ++/-- must use the receiver handle already selected, including receivers
// that are array elements or are replaced by a right-hand-side function.
module issue4595_queue_last_lval_and_inc;
  class box;
    int values[$];
  endclass

  box boxes[$];
  box fixed_boxes[2];
  box dyn_boxes[];
  box assoc_boxes[int];
  box qb, b0, b1, b2, old;
  int errors = 0;
  int x, y, idx;

  task automatic check(input string name, input int got, input int exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0d exp=%0d", name, got, exp);
      errors = errors + 1;
    end
  endtask

  function int pick_box();
    return 1;
  endfunction

  function int replace_queue_slot();
    boxes[1] = b2;
    return 99;
  endfunction

  function int replace_qb();
    qb = b2;
    return 77;
  endfunction

  function int replace_fixed_slot();
    fixed_boxes[1] = b2;
    return 88;
  endfunction

  function int replace_dyn_slot();
    dyn_boxes[1] = b2;
    return 66;
  endfunction

  function int replace_assoc_slot();
    assoc_boxes[1] = b2;
    return 55;
  endfunction

  initial begin
    b0 = new;
    b1 = new;
    b2 = new;
    b0.values = {1, 2, 3};
    b1.values = {4, 5, 6};
    b2.values = {40};

    // Item 1: the index and the store must both use the receiver loaded
    // before the right-hand side replaces the queue slot.
    boxes = {b0, b1};
    boxes[1].values[$] = replace_queue_slot();
    check("item1-b1-first", b1.values[0], 4);
    check("item1-b1-second", b1.values[1], 5);
    check("item1-b1-last", b1.values[2], 99);
    check("item1-b2-first", b2.values[0], 40);

    // A function-call receiver index still permits a queue `$' store.
    b1.values = {4, 5, 6};
    boxes = {b0, b1};
    boxes[pick_box()].values[$] = 88;
    check("func-receiver-last", b1.values[2], 88);

    // Item 2: ++/-- must write the queue element back.
    b1.values = {4, 5, 6};
    boxes = {b0, b1};
    x = ++boxes[1].values[$];
    check("item2-prefix-x", x, 7);
    check("item2-prefix-first", b1.values[0], 4);
    check("item2-prefix-last", b1.values[2], 7);
    y = boxes[1].values[$]--;
    check("item2-postfix-y", y, 7);
    check("item2-postfix-last", b1.values[2], 6);
    x = --boxes[1].values[$];
    check("item2-predecrement-x", x, 5);
    check("item2-predecrement-last", b1.values[2], 5);
    boxes[1].values[$]++;
    check("item2-statement-last", b1.values[2], 6);

    // Item 3: unindexed receiver, store.
    qb = b1;
    b1.values = {4, 5, 6};
    b2.values = {40};
    old = qb;
    qb.values[$] = replace_qb();
    check("item3-store-old-first", old.values[0], 4);
    check("item3-store-old-last", old.values[2], 77);
    check("item3-store-size", old.values.size(), 3);
    check("item3-store-new-size", qb.values.size(), 1);
    check("item3-store-new-first", qb.values[0], 40);

    // Item 3: unindexed receiver, ++/--.
    qb = b1;
    qb.values = {4, 5, 6};
    x = ++qb.values[$];
    check("item3-prefix-x", x, 7);
    check("item3-prefix-last", qb.values[2], 7);
    y = qb.values[$]--;
    check("item3-postfix-y", y, 7);
    check("item3-postfix-last", qb.values[2], 6);
    qb.values[$]--;
    check("item3-statement-last", qb.values[2], 5);

    // Fixed, dynamic and associative array receivers with a variable index.
    b1.values = {10, 20, 30};
    b2.values = {40};
    fixed_boxes[0] = b0;
    fixed_boxes[1] = b1;
    idx = 1;
    fixed_boxes[idx].values[$] = replace_fixed_slot();
    check("fixed-store-old-last", b1.values[2], 88);
    check("fixed-store-new-first", fixed_boxes[idx].values[0], 40);

    b1.values = {10, 20, 30};
    b2.values = {40};
    dyn_boxes = new[2];
    dyn_boxes[0] = b0;
    dyn_boxes[1] = b1;
    idx = 1;
    dyn_boxes[idx].values[$] = replace_dyn_slot();
    check("dyn-store-old-last", b1.values[2], 66);
    check("dyn-store-new-first", dyn_boxes[idx].values[0], 40);

    b1.values = {10, 20, 30};
    b2.values = {40};
    assoc_boxes[1] = b1;
    idx = 1;
    assoc_boxes[idx].values[$] = replace_assoc_slot();
    check("assoc-store-old-last", b1.values[2], 55);
    check("assoc-store-new-first", assoc_boxes[idx].values[0], 40);

    b1.values = {1, 2};
    fixed_boxes[1] = b1;
    idx = 1;
    x = ++fixed_boxes[idx].values[$];
    check("fixed-inc-x", x, 3);
    check("fixed-inc-last", b1.values[1], 3);

    b1.values = {1, 2};
    dyn_boxes[1] = b1;
    x = ++dyn_boxes[idx].values[$];
    check("dyn-inc-x", x, 3);
    check("dyn-inc-last", b1.values[1], 3);

    b1.values = {1, 2};
    assoc_boxes[1] = b1;
    x = ++assoc_boxes[idx].values[$];
    check("assoc-inc-x", x, 3);
    check("assoc-inc-last", b1.values[1], 3);

    // Empty queue: a last-element store or ++ must not grow the queue.
    qb = new;
    qb.values = {};
    qb.values[$] = 55;
    check("empty-store-size", qb.values.size(), 0);
    x = ++qb.values[$];
    check("empty-inc-size", qb.values.size(), 0);

    if (errors == 0)
      $display("PASSED");
  end
endmodule

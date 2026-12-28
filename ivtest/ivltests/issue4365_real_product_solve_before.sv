// IEEE 1800-2023 18.5.9, 18.4.1 and 18.6.3: a finite constant product inside
// range on a rand real is sampled in a nonfinal solve-before rank after the
// earlier-rank pins, marks the variable as sampled for the final pass, and
// rolls back on a conflicting inline bound.
class ordered_product;
  rand bit select_upper;
  rand bit selected;
  rand real a;

  constraint order_c {
    solve select_upper before a;
    solve a before selected;
  }

  constraint product_c { a * 2.0 inside {[2.0:4.0]}; }
  constraint pick_c {
    if (select_upper)
      a > 1.5;
    else
      a < 1.5;
  }
  constraint link_c { selected == select_upper; }
endclass

class empty_ordered_product;
  rand real a;
  rand bit tail;

  constraint order_c { solve a before tail; }
  constraint product_c {
    a > 0.0;
    a * 1.0e308 inside {[0.0:0.0]};
  }
endclass

module issue4365_real_product_solve_before;
  ordered_product item;
  empty_ordered_product empty_item;
  int upper_count;
  int lower_count;
  real previous_a;
  bit previous_select;
  bit previous_selected;

  initial begin
    item = new;
    item.srandom(32'd20261227);

    repeat (128) begin
      if (!item.randomize())
        $fatal(1, "ordered product randomization failed");
      if (item.select_upper)
        upper_count++;
      else
        lower_count++;
      if (!((item.a * 2.0 >= 2.0) && (item.a * 2.0 <= 4.0)))
        $fatal(1, "product out of range a=%0.16g", item.a);
      if (item.select_upper ? !(item.a > 1.5) : !(item.a < 1.5))
        $fatal(1, "wrong selected half upper=%0d a=%0.16g",
               item.select_upper, item.a);
      if (item.selected !== item.select_upper)
        $fatal(1, "selected=%0d upper=%0d", item.selected,
               item.select_upper);
    end

    if (upper_count == 0 || lower_count == 0)
      $fatal(1, "fixed seed did not exercise both branches upper=%0d lower=%0d",
             upper_count, lower_count);

    item.a = 1.25;
    item.select_upper = 1'b1;
    item.selected = 1'b0;
    previous_a = item.a;
    previous_select = item.select_upper;
    previous_selected = item.selected;
    if (item.randomize() with { a * 2.0 inside {[8.0:9.0]}; })
      $fatal(1, "conflicting inline product unexpectedly solved");
    if ($realtobits(item.a) !== $realtobits(previous_a)
        || item.select_upper !== previous_select
        || item.selected !== previous_selected)
      $fatal(1, "failed ordered product randomization changed state");

    empty_item = new;
    if (empty_item.randomize())
      $fatal(1, "empty ordered product unexpectedly solved");

    $display("PASS upper=%0d lower=%0d", upper_count, lower_count);
    $finish(0);
  end
endmodule

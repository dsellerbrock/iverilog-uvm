// IEEE 1800-2023 18.5.3, 18.5.9: exact real dist projections under clipping.
class real_dist_clipped_weight;
  rand real v;
  constraint c {
    v dist {[0.0:100.0] :/ 3, [200.0:300.0] :/ 1};
    v == 50.0 || (v >= 200.0 && v <= 300.0);
  }
endclass

class real_dist_excluded_item;
  rand real v;
  constraint c {
    v dist {42.0 := 5, [10.0:11.0] :/ 1};
    v != 42.0;
  }
endclass

class real_dist_discrete_points;
  rand real v;
  constraint c {
    v dist {[0.0:10.0] :/ 1};
    v inside {2.0, 5.0, 8.0};
  }
endclass

class real_dist_strict_hole;
  rand real v;
  constraint c {
    v dist {[0.0:10.0] :/ 1};
    v < 9.0;
    v != 5.0;
  }
endclass

class real_dist_empty_union;
  rand real v;
  constraint c {
    v dist {[0.0:1.0] :/ 1};
    v == 2.0;
  }
endclass

class real_dist_ordered_pair;
  rand real early, late;
  constraint c {
    solve early before late;
    early dist {[0.0:1.0] :/ 1, [10.0:11.0] :/ 1};
    late dist {3.0 := 1, 0.5 := 1, [6.0:7.0] :/ 1};
    (early < 5.0) -> (late == 3.0);
    (early >= 5.0) -> (late inside {0.5, [6.0:7.0]});
  }
endclass

module issue3973_real_dist_projection;
  real_dist_clipped_weight clipped;
  real_dist_excluded_item excluded;
  real_dist_discrete_points discrete;
  real_dist_strict_hole strict_hole;
  real_dist_empty_union empty_union;
  real_dist_ordered_pair ordered;

  int low_count = 0, high_count = 0, clip_bad = 0;
  int excluded_bad = 0;
  int point2 = 0, point5 = 0, point8 = 0, discrete_bad = 0;
  int below_hole = 0, above_hole = 0, strict_bad = 0;
  int early_low = 0, early_high = 0, late_force = 0;
  int late_point = 0, late_range = 0, ordered_bad = 0;

  initial begin
    clipped = new;
    clipped.srandom(39730);
    repeat (400) begin
      if (!clipped.randomize()) clip_bad++;
      else if (clipped.v == 50.0) low_count++;
      else if (clipped.v >= 200.0 && clipped.v <= 300.0) high_count++;
      else clip_bad++;
    end
    if (clip_bad != 0)
      $fatal(1, "clipping produced illegal values: %0d", clip_bad);
    if (low_count < 260 || low_count > 340
        || high_count < 60 || high_count > 140)
      $fatal(1, "clipped weights are not 3:1: %0d:%0d",
             low_count, high_count);

    excluded = new;
    excluded.srandom(39731);
    repeat (64) begin
      if (!excluded.randomize()) excluded_bad++;
      else if (!(excluded.v >= 10.0 && excluded.v <= 11.0)) excluded_bad++;
    end
    if (excluded_bad != 0)
      $fatal(1, "excluded item changed legal range values: %0d", excluded_bad);

    discrete = new;
    discrete.srandom(39732);
    repeat (240) begin
      if (!discrete.randomize()) discrete_bad++;
      else if (discrete.v == 2.0) point2++;
      else if (discrete.v == 5.0) point5++;
      else if (discrete.v == 8.0) point8++;
      else discrete_bad++;
    end
    if (discrete_bad != 0 || point2 < 50 || point5 < 50 || point8 < 50
        || point2 > 110 || point5 > 110 || point8 > 110)
      $fatal(1, "discrete surviving points are not uniform: %0d/%0d/%0d bad=%0d",
             point2, point5, point8, discrete_bad);

    strict_hole = new;
    strict_hole.srandom(39733);
    repeat (160) begin
      if (!strict_hole.randomize()) strict_bad++;
      else if (!(strict_hole.v >= 0.0 && strict_hole.v < 9.0)
               || strict_hole.v == 5.0) strict_bad++;
      else if (strict_hole.v < 5.0) below_hole++;
      else above_hole++;
    end
    if (strict_bad != 0 || below_hole < 30 || above_hole < 25)
      $fatal(1, "strict endpoint or hole failed: below=%0d above=%0d bad=%0d",
             below_hole, above_hole, strict_bad);

    empty_union = new;
    empty_union.v = 7.25;
    if (empty_union.randomize())
      $fatal(1, "infeasible real dist union unexpectedly randomized");
    if (empty_union.v != 7.25)
      $fatal(1, "infeasible real dist union changed the property");

    ordered = new;
    ordered.srandom(39734);
    repeat (240) begin
      if (!ordered.randomize()) ordered_bad++;
      else if (ordered.early >= 0.0 && ordered.early <= 1.0) begin
        early_low++;
        if (ordered.late == 3.0) late_force++;
        else ordered_bad++;
      end else if (ordered.early >= 10.0 && ordered.early <= 11.0) begin
        early_high++;
        if (ordered.late == 0.5) late_point++;
        else if (ordered.late >= 6.0 && ordered.late <= 7.0) late_range++;
        else ordered_bad++;
      end else begin
        ordered_bad++;
      end
    end
    if (ordered_bad != 0 || early_low < 90 || early_high < 90
        || late_force != early_low
        || late_point < 40 || late_range < 40)
      $fatal(1, "ordered two-real pattern failed: early=%0d/%0d late=%0d/%0d/%0d bad=%0d",
             early_low, early_high, late_force, late_point, late_range,
             ordered_bad);

    $display("PASSED");
  end
endmodule

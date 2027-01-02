// IEEE 1800-2017/2023 16.14.3, 16.14.8 and 20.11: a compound cover property
// reports one coverage success and one eligible Reactive action for each
// successful outer attempt, including a vacuous success.  $assertvacuousoff
// suppresses only the vacuous action, not coverage or VPI success counts.
module issue4063_cover_composite;
  bit clk = 0;
  bit dis = 1;
  integer act_nonvac = 0;
  integer act_vac = 0;
  integer act_false = 0;
  integer act_dis = 0;
  integer act_imp = 0;
  integer act_final_strong = 0;
  integer act_final_weak = 0;

  always #5 clk = ~clk;

  cp_nonvac: cover property (@(posedge clk)
      (1'b1 |-> 1'b1) iff (1'b1 |-> 1'b1))
    act_nonvac++;
  cp_vac: cover property (@(posedge clk)
      (1'b0 |-> 1'b0) iff (1'b0 |-> 1'b0))
    act_vac++;
  cp_false: cover property (@(posedge clk)
      (1'b1 |-> 1'b1) iff (1'b1 |-> 1'b0))
    act_false++;
  cp_dis: cover property (@(posedge clk) disable iff (dis)
      (1'b1 |-> 1'b1) iff (1'b1 |-> 1'b1))
    act_dis++;
  cp_imp: cover property (@(posedge clk)
      (1'b0 |-> 1'b0) implies (1'b1 |-> 1'b1))
    act_imp++;
  // The bare unfinished sequence is strong in cover context and fails at
  // finish, so !c false iff false is a nonvacuous success.  The explicitly
  // weak operand instead passes vacuously, so the iff result is false.
  cp_final_strong: cover property (@(posedge clk)
      (1'b1 ##1 1'b1) iff 1'b0)
    act_final_strong++;
  cp_final_weak: cover property (@(posedge clk)
      (weak(1'b1 ##1 1'b1) iff 1'b0))
    act_final_weak++;

  initial begin
    #6;          // after the first posedge at 5
    $assertvacuousoff;
    dis = 0;
    #14;         // after the second posedge at 15, before the third at 25
    $display("BEFORE_FINISH nonvac=%0d vac=%0d false=%0d dis=%0d imp=%0d final_strong=%0d final_weak=%0d",
             act_nonvac, act_vac, act_false, act_dis, act_imp,
             act_final_strong, act_final_weak);
    $finish;
  end

  final begin
    if (act_nonvac == 2 && act_vac == 1 && act_false == 0
        && act_dis == 1 && act_imp == 1 && act_final_strong == 1
        && act_final_weak == 0) begin
      $display("ACTIONS nonvac=%0d vac=%0d false=%0d dis=%0d imp=%0d final_strong=%0d final_weak=%0d",
               act_nonvac, act_vac, act_false, act_dis, act_imp,
               act_final_strong, act_final_weak);
      $display("PASSED");
    end
    else
      $display("FAILED nonvac=%0d vac=%0d false=%0d dis=%0d imp=%0d final_strong=%0d final_weak=%0d",
               act_nonvac, act_vac, act_false, act_dis, act_imp,
               act_final_strong, act_final_weak);
  end
endmodule

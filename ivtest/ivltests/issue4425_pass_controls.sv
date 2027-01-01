// IEEE 1800-2017/2023 39.5.2: the exact-statement action controls also apply
// to immediate assertions, immediate covers and deferred immediate assertions.
// Disabling the pass action suppresses a later success; enabling the
// nonvacuous action restores it, including for a #0 report already queued.
module issue4425_pass_controls;
  reg a = 0;
  int ia_off = 0, ia_on = 0;
  int ic_off = 0, ic_on = 0;
  initial begin
    #1;
    $ctl(12, 633);
    ia_off: assert (a == 0) ia_off = ia_off + 1; else $display("FAIL_IA_OFF");
    $ctl(15, 633);
    $ctl(15, 638);
    ia_on: assert (a == 0) ia_on = ia_on + 1; else $display("FAIL_IA_ON");
    $ctl(17, 633);
    da_off: assert #0 (a == 0) $display("DA_OFF_RAN"); else $display("FAIL_DA_OFF");
    $ctl(20, 633);
    $ctl(20, 638);
    da_on: assert #0 (a == 0) $display("DA_ON_RAN"); else $display("FAIL_DA_ON");
    $ctl(22, 633);
    da_q: assert #0 (a == 0) $display("DA_Q_RAN"); else $display("FAIL_DA_Q");
    $ctl(22, 638);
    $ctl(25, 633);
    ic_off: cover (a == 0) ic_off = ic_off + 1;
    $ctl(28, 633);
    $ctl(28, 638);
    ic_on: cover (a == 0) ic_on = ic_on + 1;
    #1;
    $display("COUNTS ia_off=%0d ia_on=%0d ic_off=%0d ic_on=%0d",
             ia_off, ia_on, ic_off, ic_on);
    if (ia_off == 0 && ia_on == 1 && ic_off == 0 && ic_on == 1)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule

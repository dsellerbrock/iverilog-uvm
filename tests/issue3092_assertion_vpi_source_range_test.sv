// IEEE 1800-2017 37.47 / 1800-2023 37.49 and 39.3.2.
`define COND x
`define L (x && (x || !x))
`define FULL_ASSERT macro_whole: assert property (@(posedge clk) x);

module range_child(input logic clk, x);
  child_check: assert property (@(posedge clk) x);
endmodule

`line 1 "issue3092_fixture.sv" 0
module top;
  logic clk=0,x=1;
  a: assert property (@(posedge clk) x);
  range_child left_child(clk, x), right_child(clk, x);

`line 50 "issue3092_mapped.sv" 0
  /* é */ utf8_before: assert property (@(posedge clk) x);
  utf8_action: assert property (@(posedge clk) x) $display("é");

  task pass_task; $display("task pass"); endtask
  task fail_task; $display("task fail"); endtask
  integer hits = 0;
  bit ranges_ok = 0;
  bit pulse, sample_value = 1;
  int assume_yes = 0, assume_no = 0, covered = 0, seq_covered = 0;
  int imm_yes = 0, imm_no = 0, imm_covered = 0, expect_yes = 0, expect_no = 0;
  initial begin
`line 100 "issue3092_actions.sv" 0
    imm_pass: assert (x) begin hits = hits + 1; end else begin hits = -100; end
    imm_fail: assert (!x) begin hits = -100; end else begin hits = hits + 1; end
    assert (x) hits = hits + 1; else hits = -100;
    assert (!x) hits = -100; else hits = hits + 1;
    def_pass: assert #0 (x) $display("deferred pass"); else $display("wrong");
    def_fail: assert #0 (!x) $display("wrong"); else $display("deferred fail");
    assert #0 (x) pass_task(); else fail_task();
    assert #0 (!x) pass_task(); else fail_task();
    final_tasks: assert final (x) pass_task(); else fail_task();
    multi: assert (
      x
    ) begin
      hits = hits + 1;
    end else begin
      hits = -100;
    end
    proc: assert property (@(posedge clk) x);
`line 200 "issue3092_fixture.sv" 0
    #8;
    $check_issue3092_ranges(ranges_ok);
    if (!ranges_ok)
      $display("FAIL issue3092 assertion VPI source ranges");
    else if (hits != 5)
      $display("FAIL immediate action arms %0d", hits);
    else if (assume_yes != 1 || assume_no != 1 || covered != 1 || seq_covered != 1 ||
             imm_yes != 1 || imm_no != 1 || imm_covered != 1 ||
             expect_yes != 1 || expect_no != 1)
      $display("FAIL assume, cover or expect action counts %0d/%0d %0d/%0d %0d/%0d/%0d %0d/%0d",
               assume_yes, assume_no, covered, seq_covered, imm_yes, imm_no,
               imm_covered, expect_yes, expect_no);
    else
      $display("PASS issue3092 assertion VPI source ranges");
    $finish(0);
  end

`line 300 "issue3092_macro.sv" 0
  macro_short: assert property (@(posedge clk) `COND);
  macro_long: assert property (@(posedge clk) `L);
  `FULL_ASSERT macro_tail: assert property (@(posedge clk) x);
  split_label:
    assert property (@(posedge clk) x);

`line 400 "issue3092_forms.sv" 0
  ca: assume property (@(posedge pulse) sample_value)
    assume_yes += sample_value ? 1 : -10; else assume_no += sample_value ? -10 : 1;
  cp: cover property (@(posedge pulse) sample_value) covered += sample_value ? 1 : -10;
  cs: cover sequence (@(posedge pulse) !sample_value) seq_covered += sample_value ? -10 : 1;
  initial begin
    ep: expect (@(posedge pulse) sample_value) expect_yes++; else expect_no -= 10;
    ef: expect (@(posedge pulse) sample_value) else expect_no++;
  end
  task yes_task; $display("observed yes"); endtask
  task no_task; $display("observed no"); endtask
  task final_hit; $display("final cover hit"); endtask
  initial begin
    $watch_issue3092_handles;
    repeat (2) begin
      ia: (* keep = 1 *) assume (sample_value) imm_yes++; else imm_no++;
      ic: cover (sample_value) imm_covered++;
      da: assume #0 (sample_value) yes_task(); else no_task();
      dc: cover final (sample_value) final_hit();
      #1 pulse = 1;
      #1 pulse = 0;
      sample_value = !sample_value;
    end
  end
  initial outer_label: if (x) assert (x);
endmodule

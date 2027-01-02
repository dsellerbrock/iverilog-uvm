`line 1 "issue3952_fsm_state.v" 0
`define FSM `SV_COV_FSM_STATE
`define MOD `SV_COV_MODULE
`define HIER `SV_COV_HIER
`define GET(scope, target) $coverage_get(`FSM, scope, target)
`define MAX(scope, target) $coverage_get_max(`FSM, scope, target)
`define CTRL(op, scope, target) $coverage_control(op, `FSM, scope, target)

module issue3952_enum_fsm;
  logic clk = 0;
  always #5 clk = ~clk;
  /* tool state_vector st enum st_e */
  enum logic [1:0] { S0, S1, S2, S3 } /* tool enum st_e */ st = S0;
  always @(posedge clk)
    case (st)
      S0: st <= S1;
      S1: st <= S2;
      S2: st <= S3;
      default: st <= S0;
    endcase
endmodule

module issue3952_sep_fsm #(
  parameter [1:0] /* tool enum E */ S0 = 0, S1 = 1, S2 = 2, S3 = 3
);
  // tool state_vector st
  logic [1:0] /* tool enum E */ st, next_state, unrelated;
endmodule

module issue3952_wide_fsm;
  typedef enum logic [63:0] {
    W0 = 64'h0000_0000_0000_0000,
    W1 = 64'h0000_0001_0000_0000,
    W2 = 64'h8000_0000_0000_0000,
    W3 = 64'hffff_ffff_ffff_ffff
  } wide_e;
  /* tool state_vector w enum wide_e */
  wide_e /* tool enum wide_e */ w = W0;
  task automatic set_w(input logic [63:0] v);
    w = wide_e'(v);
  endtask
endmodule

module issue3952_fsm_state;
  /* Marked root state keeps $root hierarchy coverage availability complete. */
  /* tool state_vector top_st enum top_e */
  enum logic [0:0] { T0, T1 } /* tool enum top_e */ top_st = T0;
  issue3952_enum_fsm dut_enum();
  issue3952_sep_fsm dut_sep();
  issue3952_wide_fsm dut_wide();

  task automatic check(input string what, input integer got, want);
    if (got !== want)
      $fatal(1, "%s got %0d, expected %0d", what, got, want);
  endtask

  initial begin
    check("enum initial hits", `GET(`MOD, dut_enum), 1);
    check("enum max", `MAX(`MOD, dut_enum), 4);
    #16;
    check("enum partial hits", `GET(`MOD, dut_enum), 3);
    check("enum partial max", `MAX(`MOD, dut_enum), 4);
    check("enum partial check", `CTRL(`SV_COV_CHECK, `MOD, dut_enum), `SV_COV_OK);
    #20;
    check("enum full hits", `GET(`MOD, dut_enum), 4);
    check("enum full max", `MAX(`MOD, dut_enum), 4);
    check("enum full check", `CTRL(`SV_COV_CHECK, `MOD, dut_enum), `SV_COV_OK);
    check("root available", `CTRL(`SV_COV_CHECK, `HIER, $root), `SV_COV_OK);

    dut_sep.st = 0;
    check("sep initial hits", `GET(`MOD, dut_sep), 1);
    check("sep max", `MAX(`MOD, dut_sep), 4);
    dut_sep.next_state = 1;
    dut_sep.unrelated = 2;
    dut_sep.next_state = 3;
    dut_sep.unrelated = 3;
    check("sep other declarators", `GET(`MOD, dut_sep), 1);
    check("sep other max", `MAX(`MOD, dut_sep), 4);
    dut_sep.st = 1;
    dut_sep.st = 2;
    dut_sep.st = 3;
    check("sep full hits", `GET(`MOD, dut_sep), 4);
    check("sep full check", `CTRL(`SV_COV_CHECK, `MOD, dut_sep), `SV_COV_OK);

    check("wide initial hits", `GET(`MOD, dut_wide), 1);
    check("wide max", `MAX(`MOD, dut_wide), 4);
    dut_wide.set_w(64'h1);
    dut_wide.set_w(64'h0000_0000_ffff_ffff);
    check("wide undeclared", `GET(`MOD, dut_wide), 1);
    dut_wide.set_w(64'h0000_0001_0000_0000);
    check("wide second", `GET(`MOD, dut_wide), 2);
    dut_wide.set_w(64'h8000_0000_0000_0000);
    check("wide third", `GET(`MOD, dut_wide), 3);
    dut_wide.set_w(64'hffff_ffff_ffff_ffff);
    check("wide fourth", `GET(`MOD, dut_wide), 4);
    check("wide full check", `CTRL(`SV_COV_CHECK, `MOD, dut_wide), `SV_COV_OK);

    $display("PASSED");
    $finish;
  end
endmodule

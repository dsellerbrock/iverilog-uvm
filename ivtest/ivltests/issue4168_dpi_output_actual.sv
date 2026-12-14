// Issue #4168: IEEE 1800-2017/2023 9.2.2.2.1 excludes from an always_comb
// implicit sensitivity every expression the block writes, through a called
// subroutine. A DPI import's output formal is written by the call and leaves
// no caller-side copy-out statement, so the actual must still count as
// written. A write to it from another process must not rerun the block.
module issue4168;
  import "DPI-C" context function int c_no_write(output logic [7:0] v);

  logic trigger;
  logic [7:0] data;
  int calls = 0;
  int ok = -1;
  int failed = 0;

  always_comb begin
    if (trigger) begin
      calls = calls + 1;
      ok = c_no_write(data);
    end
  end

  initial begin
    trigger = 0; data = 8'h5a; #1;
    trigger = 1; #1;
    if (calls != 1) begin
      $display("FAILED after-trigger calls=%0d", calls);
      failed = 1;
    end

    // The block writes data through the output actual, so this write by
    // another process must not be an input to its sensitivity set.
    data = 8'h6b; #1;
    if (calls != 1) begin
      $display("FAILED after-output calls=%0d", calls);
      failed = 1;
    end

    data = 8'h7c; #1;
    if (calls != 1) begin
      $display("FAILED after-second-output calls=%0d", calls);
      failed = 1;
    end

    // A real input still wakes the block.
    trigger = 0; #1;
    if (calls != 1) begin
      $display("FAILED after-clear calls=%0d", calls);
      failed = 1;
    end
    trigger = 1; #1;
    if (calls != 2) begin
      $display("FAILED after-retrigger calls=%0d", calls);
      failed = 1;
    end

    if (ok !== 0) begin
      $display("FAILED ok=%0d", ok);
      failed = 1;
    end
    if (!failed)
      $display("PASSED");
  end
endmodule

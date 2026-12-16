// IEEE 1800-2017 37.63 and 1800-2023 37.65: compound source event-control
// lowerings expose the original body through VPI, while a compound
// intra-assignment event control keeps a null body relation (issue #3887).
`timescale 1ns/1ns
module top;
  reg clk = 0;
  reg allow = 0;
  int c_iff = 0, c_seq = 0, intra = 0;

  always #2 clk = ~clk;

  sequence tick_seq;
    @(posedge clk) allow;
  endsequence

  task work_iff;
    @(posedge clk iff allow) begin
      c_iff = c_iff + 1;
      c_iff = c_iff + 2;
    end
  endtask

  task work_seq;
    @(tick_seq) begin
      c_seq = c_seq + 1;
      c_seq = c_seq + 2;
    end
  endtask

  task work_star;
    @* begin
      $fatal(1, "issue3887 star body must never execute");
      $fatal(1, "issue3887 star body must never execute");
    end
  endtask

  task work_intra;
    intra = @(posedge clk iff allow) 7;
  endtask

  initial begin
    work_star;
  end

  initial begin
    work_seq;
  end

  initial begin
    fork
      work_iff;
      work_intra;
      begin
        #3 allow = 1;        // t6 accepted edge
        #4 allow = 0;        // t10 rejected edge
        #4;
      end
    join

    if (c_iff != 3 || intra != 7)
      $fatal(1, "event-control runtime mismatch iff=%0d intra=%0d",
             c_iff, intra);

    $check_issue3887;
    $finish(0);
  end
endmodule

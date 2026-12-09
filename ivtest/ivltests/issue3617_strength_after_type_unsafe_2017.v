// Under -gcommercial-unsafe the historical post-type drive strength is
// kept, with a warning (issue #3617).
module test;
  logic d;
  wire logic (strong1, pull0) #5 legacy_q = d;
  assign d = 1;
  initial begin
    #5.5;
    if (legacy_q !== 1) begin
      $display("FAILED got=%b", legacy_q);
      $fatal(1);
    end
    $display("PASSED");
  end
endmodule

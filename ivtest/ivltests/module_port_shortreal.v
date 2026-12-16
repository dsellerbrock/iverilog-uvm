// Check that shortreal module ports are supported

module M (
  input shortreal in,
  output shortreal out
);

  assign out = in * 10.1;

endmodule

module test;

  shortreal r;

  M m (
    .in (1.23),
    .out (r)
  );

  initial begin
    #1
    // binary32(1.23 * 10.1) = 0x4146c49c = 12.423000335693359375
    if (r == 12.423000335693359375) begin
      $display("PASSED");
    end else begin
      $display("FAILED");
    end
  end

endmodule

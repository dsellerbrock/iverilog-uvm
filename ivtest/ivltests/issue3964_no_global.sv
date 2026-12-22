// IEEE 1800-2017/2023 14.14 and 16.9.4: a global-clock past call with an
// automatic current-value operand still requires an effective global clock.
module issue3964_no_global;
  function automatic logic current_arg(logic x);
    return $past_gclk(x);
  endfunction
  initial begin
    logic y;
    y = current_arg(1'b1);
    $display("ACCEPTED y=%b", y);
    $finish(0);
  end
endmodule

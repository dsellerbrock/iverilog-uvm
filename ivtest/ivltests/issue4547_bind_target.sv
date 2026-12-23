// IEEE 1800-2017/2023 23.11, 33.4.1.5: a bind target uses the configured
// library cell.
config cfg;
  design top;
  default liblist b work;
endconfig

module top;
  bus i();
  initial begin
    #1;
    $finish(0);
  end
endmodule

checker probe();
  initial $display("probe");
endchecker

bind bus probe p();

// IEEE 1800-2017/2023 6.12, 10.3, 10.8, 23.3.3.2:
// shortreal precision on structural continuous assignments and mixed-precision
// module ports.
module shortreal_port_probe(
    input shortreal s_in,
    output shortreal s_out,
    output real in_real
);
  assign s_out = s_in;
  assign in_real = s_in;
endmodule

module shortreal_out_probe(
    input shortreal s_in,
    output shortreal s_out
);
  assign s_out = s_in;
endmodule

module shortreal_structural_test;
  localparam real F_01 = 0.100000001490116119384765625;
  localparam real F_03 = 0.300000011920928955078125;
  localparam real BIG  = 9223373136366403584.0;

  real r, par, out_real, in_real, int_real;
  shortreal out_s, direct_out, s_var, s_ovf;
  int errors;

  shortreal_port_probe p(.s_in(r), .s_out(out_s), .in_real(in_real));
  shortreal_out_probe po(.s_in(r), .s_out(direct_out));
  shortreal_port_probe pi(.s_in(64'd9223372586610589697),
                          .s_out(), .in_real(int_real));

  assign par = r;
  assign out_real = out_s;
  assign s_var = r;
  assign s_ovf = 1e39;

  initial begin
    errors = 0;
    r = 0.1;
    #1;

    if (par != 0.1) begin
      $display("FAIL parallel real consumer = %h", $realtobits(par));
      errors++;
    end
    if (out_s != F_01 || out_real != F_01 || in_real != F_01 ||
        direct_out != F_01 || s_var != F_01) begin
      $display("FAIL t1 ports out_s=%h out_real=%h in_real=%h direct=%h var=%h",
               $realtobits(out_s), $realtobits(out_real),
               $realtobits(in_real), $realtobits(direct_out),
               $realtobits(s_var));
      errors++;
    end
    if (int_real != BIG) begin
      $display("FAIL integral shortreal input port = %f", int_real);
      errors++;
    end
    if ($realtobits(s_ovf) != 64'h7ff0000000000000) begin
      $display("FAIL continuous shortreal overflow = %h",
               $realtobits(s_ovf));
      errors++;
    end

    r = 0.3;
    #1;

    if (par != 0.3) begin
      $display("FAIL parallel real consumer change = %h", $realtobits(par));
      errors++;
    end
    if (out_s != F_03 || out_real != F_03 || in_real != F_03 ||
        direct_out != F_03 || s_var != F_03) begin
      $display("FAIL t2 ports out_s=%h out_real=%h in_real=%h direct=%h var=%h",
               $realtobits(out_s), $realtobits(out_real),
               $realtobits(in_real), $realtobits(direct_out),
               $realtobits(s_var));
      errors++;
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
    $finish;
  end
endmodule

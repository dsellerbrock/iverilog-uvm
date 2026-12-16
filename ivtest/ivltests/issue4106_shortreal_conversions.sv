// IEEE 1800-2017/2023 6.12, 6.20.2, 6.24.1, 10.8, 13.4:
// shortreal conversions through casts, typed parameters, function results,
// and continuous assignments.
module shortreal_param_holder #(
    parameter shortreal P = 0.1,
    parameter shortreal Q = 64'd9223372586610589697
) (
    output real p_out,
    output real q_out
);
  assign p_out = P;
  assign q_out = Q;
endmodule

module shortreal_conversions_test;
  localparam real PAYLOAD_F = 0.100000001490116119384765625;
  localparam real PAYLOAD_2 = 0.20000000298023223876953125;
  localparam real BIG = 9223373136366403584.0;
  localparam bit CONST_CMP_OK = (shortreal'(0.1) == PAYLOAD_F);
  localparam real CONST_CAST = shortreal'(0.1);

  real r;
  real out;
  longint unsigned u;
  wire real w_r;
  wire real w_u;
  real def_p, def_q, ovr_p, ovr_q;
  int errors;

  shortreal_param_holder def_inst(.p_out(def_p), .q_out(def_q));
  shortreal_param_holder #(.P(0.2), .Q(64'd9223372586610589697))
    ovr_inst(.p_out(ovr_p), .q_out(ovr_q));

  assign w_r = shortreal'(r);
  assign w_u = shortreal'(u);

  function automatic shortreal f_assign(input real x);
    f_assign = x;
  endfunction

  function automatic shortreal f_return(input real x);
    return x;
  endfunction

  initial begin
    errors = 0;
    r = 0.1;
    u = 64'd9223372586610589697;

    out = shortreal'(r);
    if (out != PAYLOAD_F) begin
      $display("FAIL runtime shortreal'(r) = %h", $realtobits(out));
      errors++;
    end

    out = shortreal'(u);
    if (out != BIG) begin
      $display("FAIL runtime shortreal'(u) = %f", out);
      errors++;
    end

    if (!CONST_CMP_OK) begin
      $display("FAIL constant comparison of shortreal cast");
      errors++;
    end
    if (CONST_CAST != PAYLOAD_F) begin
      $display("FAIL folded shortreal cast = %h", $realtobits(CONST_CAST));
      errors++;
    end
    if (shortreal'(64'd9223372586610589697) != BIG) begin
      $display("FAIL constant shortreal cast from 64-bit value");
      errors++;
    end

    out = f_assign(r);
    if (out != PAYLOAD_F) begin
      $display("FAIL shortreal function assignment result = %h",
               $realtobits(out));
      errors++;
    end
    out = f_return(r);
    if (out != PAYLOAD_F) begin
      $display("FAIL shortreal function return result = %h",
               $realtobits(out));
      errors++;
    end

    out = shortreal'(-64'sd16777217);
    if (out != -16777216.0) begin
      $display("FAIL signed shortreal conversion = %f", out);
      errors++;
    end
    out = shortreal'(8'b1000_0x1z);
    if (out != 130.0) begin
      $display("FAIL X/Z shortreal conversion = %f", out);
      errors++;
    end

    #1;
    if (def_p != PAYLOAD_F || def_q != BIG) begin
      $display("FAIL shortreal parameter defaults %h %f",
               $realtobits(def_p), def_q);
      errors++;
    end
    if (ovr_p != PAYLOAD_2 || ovr_q != BIG) begin
      $display("FAIL shortreal parameter overrides %h %f",
               $realtobits(ovr_p), ovr_q);
      errors++;
    end
    if (w_r != PAYLOAD_F) begin
      $display("FAIL continuous real cast = %h", $realtobits(w_r));
      errors++;
    end
    if (w_u != BIG) begin
      $display("FAIL continuous integral cast = %f", w_u);
      errors++;
    end

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
    $finish;
  end
endmodule

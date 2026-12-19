// Force RHS operations stay available through VPI operand traversal.
module top;
  logic [1:0] or_val;
  logic [3:0] nested_val;
  logic [1:0] four_state_val;
  logic [3:0] unary_val;
  logic [1:0] cond_val;
  logic [2:0] concat_val;
  bit ok = 1;

  initial begin
    $issue4298_setup;
    force or_val = 2'b01 | 2'b10;
    force nested_val = ~(4'b0101 & 4'b0011);
    force four_state_val = 2'b00 | 2'b1x;
    force unary_val = -4'd3;
    force cond_val = 1'b1 ? 2'b10 : 2'b0x;
    force concat_val = {2'b01, 1'bx};
    #1;
    if (!$issue4298_check) ok = 0;
    if (or_val !== 2'b11) begin
      $display("FAIL forced bit-or value: or_val=%b", or_val);
      ok = 0;
    end
    if (nested_val !== 4'b1110) begin
      $display("FAIL forced nested value: nested_val=%b", nested_val);
      ok = 0;
    end
    if (four_state_val !== 2'b1x) begin
      $display("FAIL forced four-state value: four_state_val=%b", four_state_val);
      ok = 0;
    end
    if (unary_val !== 4'b1101) begin
      $display("FAIL forced unary value: unary_val=%b", unary_val);
      ok = 0;
    end
    if (cond_val !== 2'b10) begin
      $display("FAIL forced conditional value: cond_val=%b", cond_val);
      ok = 0;
    end
    if (concat_val !== 3'b01x) begin
      $display("FAIL forced concatenation value: concat_val=%b", concat_val);
      ok = 0;
    end
    if (ok) $display("PASS issue4298 force RHS operations");
    else $display("FAIL issue4298 force RHS operations");
  end
endmodule

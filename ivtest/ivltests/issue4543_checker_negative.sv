// IEEE 1800-2017/2023 16.12.16, 16.12.18, 17.2, 17.3:
// reject temporal actuals on data formals, property-only case actuals on
// sequence formals, a property formal as an antecedent, and '$' read as data.
module issue4543_checker_negative;
  logic clk, a, b, q, sel;
  checker c_data(logic x);
  endchecker
  c_data u_seq(.x(@(posedge clk) a ##1 b));
  c_data u_prop(.x(@(posedge clk) a |-> b));
  checker c_seq(sequence s);
  endchecker
  c_seq u_case(.s(@(posedge clk) case (sel) default: a; endcase));
  checker c_prop(property p, logic wclk, logic wq);
    default clocking @(posedge wclk); endclocking
    assert property (p |-> wq);
  endchecker
  c_prop u_ante(.p(@(posedge clk) a ##1 b), .wclk(clk), .wq(q));
  checker c_untyped(max);
    logic x = max;
  endchecker
  c_untyped u_untyped(.max($));
  checker c_typed(int max);
    logic y = max;
  endchecker
  c_typed u_typed(.max($));
endmodule

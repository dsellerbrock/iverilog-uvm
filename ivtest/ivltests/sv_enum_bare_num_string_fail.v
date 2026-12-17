module test;
  typedef enum int { Red, Blue } color_t;
  color_t value;
  string label;
  initial begin
    label = {value.num, "_invalid"};
    $display("%s", label);
  end
endmodule

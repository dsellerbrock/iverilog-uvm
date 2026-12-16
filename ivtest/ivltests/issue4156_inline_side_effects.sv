class issue4156_inline_class;
  rand int value;
endclass

module issue4156_inline_side_effects;
  initial begin
    issue4156_inline_class item;
    int x;
    item = new;
    if (item.randomize() with { $signed(++value) > 0; }) $display("unexpected");
    if (std::randomize(x) with { $signed((x += 1)) > 0; }) $display("unexpected");
  end
endmodule

// IEEE 1800-2017/2023 39.3.2: deferred immediate assertion and cover handles
// report their source range while vpiLineNo keeps the keyword line.
module top;
  logic x = 1;

  initial begin
    begin : named_block
      observed_label: assert #0 (x)
        $display("observed pass %0d",
                 7);
      else
        $display("observed fail %0d", 8);
    end
    final_label: assert final (x)
      $display("final pass %0d", 9);
    else
      $display("final fail %0d", 10);
    cover_label: cover #0 (x)
      $display("cover pass %0d", 11);

    #1 $finish;
  end
endmodule

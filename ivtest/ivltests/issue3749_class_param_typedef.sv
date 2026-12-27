module top;
  class Alpha;
    int a;
  endclass

  class Beta;
    int b;
  endclass

  class Box #(parameter int W = 8, type T = bit);
    parameter int B = 3;
    localparam int X = W;
    typedef int word_t;
    typedef Box self_t;
    typedef Alpha alpha_t;
    typedef T scalar_t;
    T payload;
  endclass

  Box #(8, bit) b0;
  Box #(16, logic) b1;
  initial begin
    b0 = new;
    b1 = new;
    #1 $issue3749_check;
    $issue3749_result;
  end
endmodule

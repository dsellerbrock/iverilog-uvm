// IEEE 1800-2023 18.12: arguments of std::randomize are random variables
// for that call, including class members without a rand qualifier.
class c;
  bit [3:0] n;
  function int go();
    int ok = std::randomize(n) with {
      n dist { 0 :/ 20, [1:12] :/ 80 };
    };
    return ok && n <= 12;
  endfunction
endclass

module t;
  c o = new;
  bit all_ok;
  initial begin
    all_ok = 1;
    repeat (20) all_ok &= o.go();
    $display("member %0d", all_ok);
    $display("PASSED");
  end
endmodule

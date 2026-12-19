// IEEE 1800-2017/2023 37.17: a class variable has a vpiTypespec relation.
module top;
  class C;
    int x;
    function void f(); x = 1; endfunction
  endclass
  C obj;
  initial begin
    obj = new;
    obj.f();
  end
endmodule

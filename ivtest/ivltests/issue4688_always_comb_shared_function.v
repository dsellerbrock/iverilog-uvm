module t;
  logic a, b, c;
  function automatic void report(input int x); endfunction
  always_comb begin a = c; if (!c) report(1); end
  always_comb begin b = ~c; if (c) report(2); end
  initial #1 begin $display("ok"); $display("PASSED"); end
endmodule

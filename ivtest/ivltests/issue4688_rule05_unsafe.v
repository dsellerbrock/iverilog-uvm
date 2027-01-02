module t; function automatic int idx(string n); string s = n.getc(n.len - 1); return s.atoi(); endfunction
  initial $display("ok %0d", idx("reg7")); endmodule

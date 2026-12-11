module t;
  function automatic void head(int n);
    int iq[$];
    if (n > 0) begin
      iq.push_back(n);
      qi(n - 1, iq);
      $display("head(%0d): %p", n, iq);
    end
  endfunction
  function automatic void qi(int n, inout int bq[$]);
    head(n);
    bq.push_back(100 + n);
  endfunction
  function automatic void ihead(int n);
    int v;
    if (n > 0) begin
      v = n;
      ii(n - 1, v);
      $display("ihead(%0d): %0d", n, v);
    end
  endfunction
  function automatic void ii(int n, inout int b);
    ihead(n);
    b = b * 10 + n;
  endfunction
  initial begin
    head(2);
    ihead(2);
  end
endmodule

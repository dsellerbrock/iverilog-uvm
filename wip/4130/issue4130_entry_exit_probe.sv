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
    $display("qi(%0d) enter: %p", n, bq);
    head(n);
    $display("qi(%0d) after head: %p", n, bq);
    bq.push_back(100 + n);
    $display("qi(%0d) exit: %p", n, bq);
  endfunction
  initial head(2);
endmodule

module t;
  function automatic void f(int n);
    int q[$];
    q.push_back(n);
    if (n > 0) f(n - 1);
    $display("f(%0d): %p", n, q);
  endfunction
  initial f(2);
endmodule

module issue3696_regression;
  class box; logic [31:0] q[$]; endclass
  box a[$], b; int calls; logic [31:0] x;
  function automatic int ix(); calls++; return 0; endfunction
  initial begin
    b=new; b.q={10,20,30}; a={b};
    calls=0; x=a[ix()].q[$-1+0];
    if (x!==20 || calls!=1) $fatal(1,"plus x=%0d calls=%0d",x,calls);
    calls=0; x=a[ix()].q[$-($-1)];
    if (x!==20 || calls!=1) $fatal(1,"two x=%0d calls=%0d",x,calls);
    $display("PASS");
  end
endmodule
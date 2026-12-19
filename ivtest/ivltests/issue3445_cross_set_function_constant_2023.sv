module tb;
  int v;
  int w;

  covergroup cg;
    option.cross_retain_auto_bins = 0;
    cp: coverpoint v { bins big[] = {[0:99999]}; }
    cq: coverpoint w { bins zero = {0}; bins one = {1}; }
    x: cross cp, cq {
      function CrossQueueType pair();
        pair.push_back('{5, 0});
        pair.push_back('{7, 1});
      endfunction
      bins s = pair();
    }
  endgroup

  cg c = new;

  initial begin
    v = 5; w = 1; c.sample();
    if (c.x.get_coverage() != 0.0)
      $fatal(1, "unselected cross tuple coverage=%0f", c.x.get_coverage());
    v = 5; w = 0; c.sample();
    v = 7; w = 1; c.sample();
    if (c.x.get_coverage() != 100.0)
      $fatal(1, "constant cross set coverage=%0f", c.x.get_coverage());
    $display("PASSED");
    $finish(0);
  end
endmodule

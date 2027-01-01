module main;
  logic clk_a=0, clk_b=0, a=0, b=0;
  logic clk0=0, clk1=0, w=0, x=0, y=0, z=0;
  integer failures=0;
  integer pass_t=0, hits=0, hit_t=0;
  integer default_pass_t=0, default_hits=0, default_hit_t=0;
  integer wrap_hits=0;

  always #5 clk_a=~clk_a;
  always #7 clk_b=~clk_b;
  always #5 clk0=~clk0;
  always #7 clk1=~clk1;

  default clocking cb @(posedge clk_a); endclocking

  sequence pass_through(sequence q); q; endsequence
  sequence pass_default(sequence q = @(posedge clk_b) a ##1 b); q; endsequence
  sequence wrap(sequence q); w ##1 q; endsequence

  p_actual: assert property (pass_through(@(posedge clk_b) a ##1 b))
    begin
      if (pass_t == 0) pass_t = $time;
    end
    else failures++;
  c_actual: cover property (pass_through(@(posedge clk_b) a ##1 b))
    begin
      if (hit_t == 0) hit_t = $time;
      hits++;
    end

  p_default: assert property (pass_default())
    begin
      if (default_pass_t == 0) default_pass_t = $time;
    end
    else failures++;
  c_default: cover property (pass_default())
    begin
      if (default_hit_t == 0) default_hit_t = $time;
      default_hits++;
    end

  p_wrap: assert property (
        @(posedge clk0) wrap(x ##1 @(posedge clk1) y) |=> z)
        ;
      else failures++;
  c_wrap: cover property (
        @(posedge clk0) wrap(x ##1 @(posedge clk1) y) |=> z)
        wrap_hits++;

  initial begin
    a=1; b=1;
    #1 w=1;
    #6 begin w=0; x=1; end
    #10 begin x=0; y=1; end
    #7 begin y=0; z=1; end
    #2 z=0;
    #50;
    if (failures != 0 || pass_t != 21 || hit_t != 21 || hits == 0
        || default_pass_t != 21 || default_hit_t != 21 || default_hits == 0
        || wrap_hits != 1)
      $fatal(1, "FAILED -- failures=%0d pass_t=%0d hit_t=%0d hits=%0d default_pass_t=%0d default_hit_t=%0d default_hits=%0d wrap_hits=%0d",
             failures, pass_t, hit_t, hits, default_pass_t,
             default_hit_t, default_hits, wrap_hits);
    $display("PASSED");
    $finish(0);
  end
endmodule

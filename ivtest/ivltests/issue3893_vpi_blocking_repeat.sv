module top;
  bit clk, rhs, guard, q, timed_q, timed_done;
  logic signed [7:0] count_base;
  logic signed [5:0] count_words [4:3];
  localparam logic [7:0] count_param = 8'hfd;

  task automatic single;
    q =
      repeat (
        6'sd2)
      @(posedge clk) rhs;
  endtask

  task automatic cases;
    begin : controls
      q =
        repeat (5'd0)
        @(negedge clk) rhs;
      q =
        repeat (5'sd1)
        @(posedge clk iff guard) rhs;
      q =
        repeat (6'sb00xz00)
        @(posedge clk) rhs;
      q = repeat (count_base + 8'sd1) @(posedge clk) rhs;
      q = repeat (count_words[3]) @(posedge clk) rhs;
      q = repeat (16'($unsigned(count_base))) @(posedge clk) rhs;
      q = repeat ($signed(count_param)) @(posedge clk) rhs;
    end
  endtask

  task automatic ordinary;
    repeat (3) @(posedge clk) q = rhs;
  endtask

  initial begin
    count_base = 1;
    count_words[3] = 7;
    $issue3893_probe(2);
    fork
      begin
        rhs = 1;
        timed_q = repeat (count_base + 8'sd1) @(posedge clk) rhs;
        timed_done = 1;
      end
      begin
        #1;
        if (timed_q !== 0 || timed_done)
          $fatal(1, "blocking repeat assignment changed before an edge");
        count_base = 4;
        rhs = 0;
        $issue3893_probe(5);
        #1 clk = 1;
        #1;
        if (timed_q !== 0 || timed_done)
          $fatal(1, "blocking repeat assignment completed after one edge");
        clk = 0;
        #1 clk = 1;
        #1;
        if (timed_q !== 1 || !timed_done)
          $fatal(1, "blocking repeat assignment missed the captured RHS");
        $issue3893_finish;
      end
    join
  end
endmodule

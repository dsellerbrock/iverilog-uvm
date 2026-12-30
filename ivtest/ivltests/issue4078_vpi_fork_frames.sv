// IEEE 1800-2017/2023 9.3.2, 6.21 and 37.43-37.44: live VPI frames for
// source named and declaration-bearing fork scopes, with retained fork
// activations across all join forms and detached branches.
`timescale 1ns/1ns
module issue4078_vpi_fork_frames;

  task automatic host_join(input int id);
    begin : host_join_blk
      automatic int hostv = 100 + id;
      $vpi4078probe("host", id);
      fork : named_f
        automatic int fval = 500 + id + $vpi4078init("named_init", id);
        begin
          #1;
          $vpi4078probe("branch", id);
        end
        begin
          #2;
          $vpi4078probe("branch_local", id);
        end
      join
      $vpi4078probe("named_after", id);
      #1;
      $vpi4078probe("named_gone", id);
      $display("HOST_JOIN %0d %0d", id, hostv);
    end
  endtask

  task automatic host_any(input int id);
    begin : host_any_blk
      automatic int hostv = 200 + id;
      $vpi4078probe("host", id);
      fork : named_f
        automatic int fval = 500 + id + $vpi4078init("named_init", id);
        begin
          #1;
          $vpi4078probe("branch", id);
        end
        begin
          #5;
          $vpi4078probe("branch_local", id);
        end
      join_any
      $vpi4078probe("named_after", id);
      #10;
      $vpi4078probe("named_gone", id);
      $display("HOST_ANY %0d %0d", id, hostv);
    end
  endtask

  task automatic host_none(input int id);
    begin : host_none_blk
      automatic int hostv = 300 + id;
      $vpi4078probe("host", id);
      fork : named_f
        automatic int fval = 500 + id + $vpi4078init("named_init", id);
        begin
          #4;
          $vpi4078probe("branch_local", id);
        end
        begin
          #1;
          $vpi4078probe("branch", id);
        end
      join_none
      $vpi4078probe("named_after", id);
      #10;
      $vpi4078probe("named_gone", id);
      $display("HOST_NONE %0d %0d", id, hostv);
    end
  endtask

  task automatic host_unnamed;
    begin : host_unnamed_blk
      automatic int hostv = 40;
      $vpi4078probe("unnamed_host", 7);
      fork
        int uval = 700 + $vpi4078init("unnamed_init", 7);
        begin
          #2;
          $vpi4078probe("unnamed_branch", 7);
        end
      join
      $vpi4078probe("unnamed_after", 7);
      #1;
      $vpi4078probe("unnamed_gone", 7);
      $display("HOST_UNNAMED %0d", hostv);
    end
  endtask

  task automatic host_control;
    int cval;
    cval = 9;
    $vpi4078probe("control_before", 8);
    fork join_none
    $vpi4078probe("control_after", 8);
    $display("HOST_CONTROL %0d", cval);
  endtask

  task automatic overlap(input int id, input int wait_ns);
    $vpi4078probe("overlap_host", id);
    fork : overlap_f
      automatic int lval = 800 + id + $vpi4078init("overlap_init", id);
      begin
        #wait_ns;
        $vpi4078probe("overlap_branch", id);
      end
    join_none
    $vpi4078probe("overlap_restored", id);
  endtask

  initial begin : disable_host_blk
    automatic int dhost = 1;
    $vpi4078probe("disable_host", 20);
    fork : disable_f
      automatic int dval = 900 + $vpi4078init("disable_init", 20);
      begin
        #3;
        $vpi4078probe("disable_bad", 20);
      end
    join_none
    $vpi4078probe("disable_restored", 20);
    #2;
    disable fork;
    $vpi4078probe("disable_after", 20);
  end

  initial begin
    host_join(0);
    host_any(1);
    host_none(2);
    host_unnamed();
    host_control();
    overlap(10, 5);
    overlap(11, 10);
    #7;
    $vpi4078probe("overlap_mid", 10);
    #10;
    $vpi4078probe("overlap_gone", 10);
    $display("SV PASS");
    $vpi4078report;
    $finish;
  end
endmodule

// IEEE 1800-2017 37.41 and IEEE 1800-2023 37.43:
// vpi_iterate(vpiAutomatics, frame) exposes activation-bound automatic
// variables, events, event arrays and selected subelements.
`timescale 1ns/1ns
module issue4075_vpi_frame_automatics;
  task automatic recurse(input int depth);
    int local_value;
    int arr[2];
    event ev[2];
    event ev_single;
    static int explicit_static;
    begin : child_block
      int child_local;
      child_local = depth;
    end
    explicit_static = 55;
    local_value = depth == 0 ? 7 : 8;
    arr[0] = depth == 0 ? 10 : 20;
    $vpi4075probe("recurse", depth == 0 ? "0" : "1");
    if (depth == 0) begin
      recurse(1);
      $vpi4075probe("after_recurse", "0");
      $display("RECURSE %0d %0d", local_value, arr[0]);
    end
  endtask

  task automatic waiter(input int id);
    int local_value;
    int arr[2];
    event ev[2];
    event ev_single;
    static int explicit_static;
    begin : child_block2
      int child_local;
      child_local = id;
    end
    explicit_static = 66;
    local_value = 7 + id;
    arr[0] = 10 + id;
    $vpi4075probe("waiter_setup", id == 0 ? "0" : "1");
    @(ev[0]);
    $vpi4075probe("after_wait", id == 0 ? "0" : "1");
    $display("WOKE %0d %0t %0d %0d", id, $time, local_value, arr[0]);
  endtask

  initial begin
    recurse(0);
    $vpi4075probe("retired", "0");
    recurse(0);
    fork
      waiter(0);
      waiter(1);
    join_none
    #10;
    $vpi4075probe("trigger", "0");
    #10;
    $vpi4075probe("trigger", "1");
    #1;
    $display("SV PASS");
    $vpi4075report;
    $finish;
  end
endmodule

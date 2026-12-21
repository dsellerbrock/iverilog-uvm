module top;
  logic [7:0] bus;
  logic [5:2] nz;
  logic [2:7] asc;
  logic [3:0] mem [0:7];
  int idx;
  int result;
  int i;

  task automatic wait_varbit;
    wait (bus[idx]) result = 1;
  endtask

  task automatic wait_pos;
    wait (bus[idx +: 3]) result = 2;
  endtask

  task automatic wait_neg;
    wait (bus[idx -: 3]) result = 3;
  endtask

  task automatic wait_nzbit;
    wait (nz[idx]) result = 4;
  endtask

  task automatic wait_ascbit;
    wait (asc[idx]) result = 5;
  endtask

  task automatic wait_ascpos;
    wait (asc[idx +: 3]) result = 6;
  endtask

  task automatic wait_arrword;
    wait (mem[idx]) result = 7;
  endtask

  task automatic wait_cast;
    wait (int'(bus)) result = 8;
  endtask

  task automatic wait_cast_compound;
    wait (int'(bus) != 0) result = 9;
  endtask

  initial begin
    bus = 8'h00;
    nz = 4'h0;
    asc = 6'h00;
    idx = 3;
    result = 0;
    for (i = 0; i < 8; i = i + 1)
      mem[i] = 4'h0;

    $issue3859_check_before;

    bus = 8'hb6;
    nz = 4'h0;
    nz[4] = 1'b1;
    asc = 6'h00;
    asc[4] = 1'b1;
    asc[5] = 1'b1;
    mem[4] = 4'hb;
    idx = 4;
    $issue3859_check_after;

    bus = 8'hff;
    nz = 4'hf;
    asc = 6'h3f;
    mem[4] = 4'hf;
    idx = 9;
    $issue3859_check_oob;

    bus = 8'h00;
    nz = 4'h0;
    asc = 6'h00;
    idx = 1;
    result = 0;
    for (i = 0; i < 8; i = i + 1)
      mem[i] = 4'h0;

    fork
      wait_varbit();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(bus[idx]) released early");
    bus[1] = 1'b1;
    #1;
    if (result != 1) $fatal(1, "wait(bus[idx]) did not release");

    bus = 8'h00;
    idx = 3;
    result = 0;
    fork
      wait_pos();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(bus[idx +: 3]) released early");
    bus[3] = 1'b1;
    #1;
    if (result != 2) $fatal(1, "wait(bus[idx +: 3]) did not release");

    bus = 8'h00;
    idx = 3;
    result = 0;
    fork
      wait_neg();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(bus[idx -: 3]) released early");
    bus[2] = 1'b1;
    #1;
    if (result != 3) $fatal(1, "wait(bus[idx -: 3]) did not release");

    nz = 4'h0;
    idx = 4;
    result = 0;
    fork
      wait_nzbit();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(nz[idx]) released early");
    nz[4] = 1'b1;
    #1;
    if (result != 4) $fatal(1, "wait(nz[idx]) did not release");

    asc = 6'h00;
    idx = 4;
    result = 0;
    fork
      wait_ascbit();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(asc[idx]) released early");
    asc[4] = 1'b1;
    #1;
    if (result != 5) $fatal(1, "wait(asc[idx]) did not release");

    asc = 6'h00;
    idx = 4;
    result = 0;
    fork
      wait_ascpos();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(asc[idx +: 3]) released early");
    asc[5] = 1'b1;
    #1;
    if (result != 6) $fatal(1, "wait(asc[idx +: 3]) did not release");

    mem[4] = 4'h0;
    idx = 4;
    result = 0;
    fork
      wait_arrword();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(mem[idx]) released early");
    mem[4] = 4'h1;
    #1;
    if (result != 7) $fatal(1, "wait(mem[idx]) did not release");

    bus = 8'h00;
    result = 0;
    fork
      wait_cast();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(int'(bus)) released early");
    bus = 8'h80;
    #1;
    if (result != 8) $fatal(1, "wait(int'(bus)) did not release");

    bus = 8'h00;
    result = 0;
    fork
      wait_cast_compound();
    join_none
    #1;
    if (result != 0) $fatal(1, "wait(int'(bus) != 0) released early");
    bus = 8'h01;
    #1;
    if (result != 9) $fatal(1, "wait(int'(bus) != 0) did not release");

    $display("PASSED");
    $finish;
  end
endmodule

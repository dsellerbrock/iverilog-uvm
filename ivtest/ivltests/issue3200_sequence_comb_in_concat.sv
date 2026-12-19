// IEEE 1800-2017/2023 16.9.1 and 16.9: parenthesized sequence and/or/intersect
// combinations can be operands of cycle-delay concatenation.
module top;
  logic clk = 0;
  initial begin
    repeat (60) #5 clk = ~clk;
  end

  logic start, start2, a, b, c, d;
  int starts = 0, starts2 = 0;
  int pa = 0, fa = 0, po = 0, fo = 0, pi = 0, fi = 0;
  int px = 0, fx = 0, pd = 0, fd = 0;

  property p_and;
    start |-> (a ##1 (b and c)) ##1 d;
  endproperty
  property p_or;
    start |-> (a ##1 (b or c)) ##1 d;
  endproperty
  property p_int;
    start |-> (a ##1 (b intersect c)) ##1 d;
  endproperty
  property p_outer;
    start |-> ((a ##1 (b and c)) ##1 d);
  endproperty
  property p_d2;
    start2 |-> (a ##1 (b and c) ##2 d);
  endproperty

  a_and: assert property (@(posedge clk) p_and) pa++; else fa++;
  a_or: assert property (@(posedge clk) p_or) po++; else fo++;
  a_int: assert property (@(posedge clk) p_int) pi++; else fi++;
  a_outer: assert property (@(posedge clk) p_outer) px++; else fx++;
  a_d2: assert property (@(posedge clk) p_d2) pd++; else fd++;

  task drive(bit st, bit va, bit vb, bit vc, bit vd, bit st2);
    @(negedge clk);
    start = st;
    a = va;
    b = vb;
    c = vc;
    d = vd;
    start2 = st2;
    if (st) starts += 1;
    if (st2) starts2 += 1;
  endtask

  initial begin
    start = 0; start2 = 0; a = 0; b = 0; c = 0; d = 0;

    // A: b and c both true -> and/intersect/outer pass.
    drive(1, 1, 0, 0, 0, 0);
    drive(0, 0, 1, 1, 0, 0);
    drive(0, 0, 0, 0, 1, 0);
    drive(0, 0, 0, 0, 0, 0);
    // B: only b true -> or passes, and/intersect fail.
    drive(1, 1, 0, 0, 0, 0);
    drive(0, 0, 1, 0, 0, 0);
    drive(0, 0, 0, 0, 1, 0);
    drive(0, 0, 0, 0, 0, 0);
    // C: neither branch true -> all four fail.
    drive(1, 1, 0, 0, 0, 0);
    drive(0, 0, 0, 0, 0, 0);
    drive(0, 0, 0, 0, 1, 0);
    drive(0, 0, 0, 0, 0, 0);
    // D: a ##1 (b and c) ##2 d with d on the second delay tick -> pass.
    drive(0, 1, 0, 0, 0, 1);
    drive(0, 0, 1, 1, 0, 0);
    drive(0, 0, 0, 0, 0, 0);
    drive(0, 0, 0, 0, 1, 0);
    drive(0, 0, 0, 0, 0, 0);
    // E: d only one tick early -> fail.
    drive(0, 1, 0, 0, 0, 1);
    drive(0, 0, 1, 1, 0, 0);
    drive(0, 0, 0, 0, 1, 0);
    drive(0, 0, 0, 0, 0, 0);
    drive(0, 0, 0, 0, 0, 0);

    repeat (3) @(posedge clk);
    #1;
    if (starts == 3 && starts2 == 2
        && fa == 2 && fo == 1 && fi == 2 && fx == 2 && fd == 1
        && pa + fa == po + fo && po + fo == pi + fi
        && pi + fi == px + fx && px + fx == pd + fd
        && pa > fa && po > fo && pi > fi && px > fx && pd > fd)
      $display("PASS");
    else
      $display("FAIL starts=%0d/%0d fails=%0d/%0d/%0d/%0d/%0d passes=%0d/%0d/%0d/%0d/%0d",
               starts, starts2, fa, fo, fi, fx, fd, pa, po, pi, px, pd);
  end
endmodule

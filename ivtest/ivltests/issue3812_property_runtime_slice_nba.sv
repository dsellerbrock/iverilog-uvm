// IEEE 1800-2017/2023 7.4.6, 7.6, 10.4.2: nonblocking assignment to a
// runtime-indexed fixed unpacked-array property slice captures the receiver,
// selector, and RHS values in the active region and updates in the NBA region.
class holder_t;
  logic [5:0] a[5];
endclass

module issue3812_property_runtime_slice_nba;
  holder_t h, orig, other, target;
  holder_t holders[2];
  int i, calls, clk;
  logic [3:0] basex;

  function automatic int pick();
    calls++;
    return 1;
  endfunction

  function automatic int basef();
    calls++;
    return i;
  endfunction

  function automatic logic [5:0] side(input logic [5:0] v);
    calls++;
    return v;
  endfunction

  task show(input string tag, input holder_t x);
    $display("%s=%0d,%0d,%0d,%0d,%0d", tag,
      x.a[0], x.a[1], x.a[2], x.a[3], x.a[4]);
  endtask

  initial begin
    h = new;
    other = new;
    holders[0] = new;
    holders[1] = new;
    for (int k = 0; k < 5; k++) begin
      h.a[k] = k;
      other.a[k] = k + 10;
      holders[0].a[k] = k;
      holders[1].a[k] = k;
    end

    orig = h;
    i = 1;
    h.a[i+:2] <= '{6'd31, 6'd41};
    h = other;
    i = 4;
    show("CAPTURE_A", orig);
    #0;
    show("CAPTURE_I", orig);
    #1;
    show("CAPTURE_N", orig);
    show("CAPTURE_O", other);

    for (int k = 0; k < 5; k++) h.a[k] = k;
    i = 1;
    h.a[i+:2] <= '{6'd31, 6'd41};
    h.a[i+1+:2] <= '{6'd51, 6'd61};
    #1;
    show("OVERLAP", h);

    calls = 0;
    i = 1;
    target = holders[1];
    holders[pick()].a[basef()+:2] <= '{side(6'd21), side(6'd22)};
    holders[1] = other;
    i = 4;
    $display("NESTED_CALLS=%0d", calls);
    #1;
    show("NESTED_T", target);
    show("NESTED_H0", holders[0]);
    show("NESTED_H1", holders[1]);

    for (int k = 0; k < 5; k++) h.a[k] = k;
    calls = 0;
    i = 4;
    h.a[i+:2] <= '{side(6'd12), side(6'd13)};
    #1;
    show("PARTIAL", h);
    $display("PARTIAL_CALLS=%0d", calls);

    calls = 0;
    i = -1;
    h.a[i+:2] <= '{side(6'd14), side(6'd15)};
    #1;
    show("NEG", h);
    $display("NEG_CALLS=%0d", calls);

    for (int k = 0; k < 5; k++) h.a[k] = k;
    calls = 0;
    basex = 4'bx;
    h.a[basex+:2] <= '{side(6'd16), side(6'd17)};
    #1;
    show("XBASE", h);
    $display("XBASE_CALLS=%0d", calls);

    h.a[0:0] <= '{6'd7};
    #1;
    show("CONST", h);

    for (int k = 0; k < 5; k++) h.a[k] = k;
    i = 1;
    h.a[i+:2] <= #2 '{6'd31, 6'd41};
    #0;
    show("DELAY_A", h);
    #1;
    show("DELAY_T1", h);
    #1;
    show("DELAY_T2_A", h);
    #0;
    show("DELAY_T2_I", h);
    #1;
    show("DELAY_N", h);

    for (int k = 0; k < 5; k++) h.a[k] = k;
    clk = 0;
    i = 1;
    h.a[i+:2] <= @(posedge clk) '{6'd51, 6'd61};
    #0;
    show("EVENT_BEFORE", h);
    #1 clk = 1;
    #0;
    show("EVENT_I", h);
    #1;
    show("EVENT_N", h);

    $display("PASS");
  end
endmodule

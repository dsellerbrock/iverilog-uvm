// IEEE 1800-2023 10.4.2 and 4.9.4: each nonblocking assignment is its own
// update event. A 0->1->0 pulse on one bit of a packed vector must wake a
// process waiting on that bit's posedge, whether the writes select the bit or
// assign the whole vector.
module issue4418_nba_packed_select_edges;
  logic q = 0;
  logic [7:0] v = 0, u = 0;
  int nq, nv, nu, nv1, na;

  always @(posedge q) nq++;
  always @(posedge v[0]) nv++;
  always @(posedge u[0]) nu++;
  always @(posedge v[1]) nv1++;
  always @(v) na++;

  task check;
    input [255:0] label;
    input integer want;
    begin
      if (nq != want || nv != want || nu != want || na != want) begin
        $display("FAILED %0s: q=%0d v=%0d u=%0d all=%0d",
                 label, nq, nv, nu, na);
        $fatal(1);
      end
    end
  endtask

  initial begin
    #1;
    q <= 1; q <= 0;
    v[0] <= 1; v[0] <= 0;
    u <= 8'd1; u <= 8'd0;
    #1;
    check("first pulse", 1);

    q <= 1; q <= 0;
    v[0] <= 1; v[0] <= 0;
    u <= 8'd1; u <= 8'd0;
    #1;
    check("second pulse", 2);

    // A single NBA edge on another bit is still seen exactly once.
    v[1] <= 1;
    #1;
    if (nv1 != 1) begin
      $display("FAILED rising bit 1: %0d", nv1);
      $fatal(1);
    end
    v[1] <= 0;
    #1;
    if (nv1 != 1) begin
      $display("FAILED falling bit 1: %0d", nv1);
      $fatal(1);
    end

    // Whole-vector writes must also deliver a pulse on a bit select.
    u <= 8'd2; u <= 8'd0;
    #1;
    if (nu != 2) begin
      $display("FAILED whole-vector pulse on bit 1: %0d", nu);
      $fatal(1);
    end

    $display("PASSED");
  end
endmodule

// IEEE 1800-2017 37.63 and 1800-2023 37.65: standalone event controls expose
// their source body through VPI, while an intra-assignment event control does
// not (issue #3886).
`timescale 1ns/1ns
module top;
  reg clk = 0;
  event ev;
  event ev_arr[2];
  int idx = 1;
  int a = 0, b = 0, c = 0, d = 0, e = 0;
  int t_a = 0, t_b = 0, t_null = 0, t_done = 0, t_e = 0;

  task work;
    @(posedge clk) a = 1;
    t_a = $time;
    @(ev) begin
      b = 1;
      c = 2;
      t_b = $time;
    end
    @(posedge clk);
    t_null = $time;
    @(ev_arr[idx]) d = 3;
    t_done = $time;
  endtask

  task work_intra;
    b = 7;
    e = @(posedge clk) b;
    t_e = $time;
  endtask

  initial begin
    fork
      work;
      begin
        #1 clk = 1;
        #1 -> ev;
        #1 clk = 0;
        #1 clk = 1;
        #1 -> ev_arr[idx];
      end
    join
    if (t_a != 1 || t_b != 2 || t_null != 4 || t_done != 5
        || a != 1 || b != 1 || c != 2 || d != 3)
      $fatal(1, "event runtime mismatch a=%0d b=%0d c=%0d d=%0d times=%0d,%0d,%0d,%0d",
             a, b, c, d, t_a, t_b, t_null, t_done);

    fork
      work_intra;
      begin
        #1 b = 9;
        #1 clk = 0;
        #1 clk = 1;
      end
    join
    if (t_e != 8 || e != 7 || b != 9)
      $fatal(1, "intra-assignment event mismatch e=%0d b=%0d time=%0d",
             e, b, t_e);

    $check_issue3886;
    $finish(0);
  end
endmodule

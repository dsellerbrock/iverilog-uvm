// IEEE 1800-2017 37.66 and 1800-2023 37.68: standalone delay controls expose
// their source body, while an intra-assignment delay does not (issue #3885).
`timescale 1ns/1ns
module top;
  int a = 0, b = 0, c = 0, d = 0;
  int delay_var = 2;
  int t_a = 0, t_block = 0, t_empty = 0, t_done = 0;

  task work;
    #1 a = 1;
    t_a = $time;
    #(delay_var) begin
      b = 1;
      c = 2;
      t_block = $time;
    end
    #4;
    t_empty = $time;
  endtask

  task work_intra;
    b = 5;
    d = #6 b;
    t_done = $time;
  endtask

  initial begin
    work;
    if (t_a != 1 || t_block != 3 || t_empty != 7
        || a != 1 || b != 1 || c != 2)
      $fatal(1, "delay runtime mismatch a=%0d b=%0d c=%0d times=%0d,%0d,%0d",
             a, b, c, t_a, t_block, t_empty);

    b = 0;
    fork
      work_intra;
      begin
        #1 b = 9;
      end
    join
    if (t_done != 13 || d != 5 || b != 9)
      $fatal(1, "intra-assignment delay mismatch d=%0d b=%0d time=%0d",
             d, b, t_done);

    $check_issue3885;
    $finish(0);
  end
endmodule

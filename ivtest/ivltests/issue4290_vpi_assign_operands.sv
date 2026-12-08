// IEEE 1800 37.62 assignment LHS/RHS relations: the probe checks the
// persistent vpiLhs/vpiRhs handles of static and automatic assignments,
// their scopes, and that an automatic RHS read outside its live call
// reports unavailable instead of foreign storage.
module top;
  reg [7:0] static_a, static_b;
  reg [7:0] static_u, static_t;
  reg [7:0] init_v;

  task automatic probe(input [7:0] in, input c);
    reg [7:0] local_v;
    local_v = in;
    static_a = local_v + in;
    static_b <= in;
    init_v = 8'hC3;
    static_u = ~in;
    static_t = c ? in : 8'h00;
    $issue4290_read(in);
  endtask

  task drive(input [7:0] v);
    init_v = v;
    static_a = init_v;
    static_b <= init_v;
  endtask

  initial begin : init_blk
    drive(8'h5A);
    probe(8'h3C, 1'b1);
    #1;
    $issue4290_check(1);
    drive(8'h04);
    probe(8'h04, 1'b1);
    #1;
    $issue4290_check(2);
    $issue4290_finish;
  end
endmodule

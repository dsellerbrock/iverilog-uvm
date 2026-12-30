// IEEE 1800-2017/2023 37.23, 37.25: explicit unpacked struct member
// defaults are visible through vpiExpr in each elaborated specialization.
module spec #(parameter int W = 8, parameter logic [W-1:0] D = {W{1'b0}}) ();
  typedef struct {
    logic [W-1:0] val = D;
    logic [3:0] four = 4'b10xz;
    int arr[3] = '{11, 22, 33};
    int plain;
    real rv = 1.5;
    string msg = "seed";
  } rec_t;
  rec_t r;
endmodule

module issue4052_struct_member_default_vpi;
  spec #(.W(8), .D(8'hA5)) u8();
  spec #(.W(16), .D(16'hF00D)) u16();
  initial begin
    if (u8.r.val !== 8'hA5 || u16.r.val !== 16'hF00D ||
        u8.r.four !== 4'b10xz || u8.r.arr[1] != 22 ||
        u16.r.arr[2] != 33 || u8.r.msg != "seed") begin
      $display("FAIL default construction");
      $finish;
    end
    $probe4052;
    u8.r.val = '0;
    u8.r.four = 4'b0000;
    u8.r.arr[0] = 99;
    u8.r.plain = 7;
    u8.r.rv = 0.0;
    u8.r.msg = "changed";
    u16.r.val = '1;
    u16.r.four = 4'b1111;
    u16.r.arr[2] = 88;
    u16.r.plain = 8;
    u16.r.rv = 2.0;
    u16.r.msg = "other";
    $probe4052;
    $display("SV PASS");
    $finish;
  end
endmodule

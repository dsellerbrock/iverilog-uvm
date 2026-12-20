module empty;
endmodule

module top;
  reg [1:0] drive;
  wire [3:0] chain_a, chain_b, chain_c;
  wire [1:0] chain_rhs;
  alias chain_a[1:0] = chain_b[3:2] = chain_c[1:0] = chain_rhs;
  assign chain_rhs = drive;

  wire [2:5] ascending;
  wire [1:0] slice_rhs;
  alias ascending[3:4] = slice_rhs;
  assign slice_rhs = drive;

  wire [5:2] bank [2:3];
  wire [1:0] word_rhs;
  alias bank[2][4:3] = word_rhs;
  assign word_rhs = drive;

  wire [1:0][5:2] packed_bus;
  wire [1:0] packed_rhs, packed_down_rhs;
  alias packed_bus[1][3+:2] = packed_rhs;
  alias packed_bus[0][4-:2] = packed_down_rhs;
  assign packed_rhs = drive;
  assign packed_down_rhs = drive;

  wire [1:0][5:2] rows;
  wire [5:2] row_rhs; wire [1:0] row_slice_rhs;
  alias rows[0] = row_rhs;
  alias rows[1][4:3] = row_slice_rhs;
  assign row_rhs = {2'b01, drive};
  assign row_slice_rhs = drive;

  wire [3:0] onebit_net, idxbit_net;
  wire onebit_rhs;
  wire idxbit_rhs;
  alias onebit_net[2:2] = onebit_rhs;
  alias idxbit_net[1+:1] = idxbit_rhs;
  assign onebit_rhs = drive[0];
  assign idxbit_rhs = drive[1];

  wire [1:-1] bits;
  wire bit_rhs;
  alias bits[-1] = bit_rhs;
  assign bit_rhs = drive[0];

  wire [1:0] matrix [4:5][1:1], matrix_rhs [4:5][1:1];
  alias matrix[5] = matrix_rhs[5];
  assign matrix_rhs[5][1] = drive;

  wire cat_hi, cat_lo;
  wire [1:0] cat_rhs;
  alias {cat_hi, cat_lo} = cat_rhs;
  assign cat_rhs = drive;

  wire pat_hi, pat_lo;
  wire [1:0] pat_rhs;
  alias '{pat_hi, pat_lo} = pat_rhs;
  assign pat_rhs = drive;

  typedef struct packed { logic [1:0][5:2] f; logic g; } record_t;
  wire record_t record;
  wire [1:0] member_rhs;
  alias record.f[1][3:2] = member_rhs;
  assign member_rhs = drive;

  wire source_tran, through_tran;
  assign source_tran = drive[1];
  tran unit_switch(through_tran, source_tran);

  for (genvar i = 0; i < 2; i = i+1) begin : g
    wire [1:0] gx, gy;
    alias gx[0] = gy[1];
    assign gx[0] = drive[i];
  end

  empty no_alias();

  task check_connectivity;
    if ({chain_a[1:0], chain_b[3:2], chain_c[1:0]} !== {3{drive}} ||
        ascending[3:4] !== drive || bank[2][4:3] !== drive ||
        packed_bus[1][3+:2] !== drive || packed_bus[0][4-:2] !== drive ||
        rows[0] !== {2'b01, drive} || rows[1][4:3] !== drive ||
        onebit_net[2:2] !== drive[0] || idxbit_net[1+:1] !== drive[1] ||
        bits[-1] !== drive[0] || matrix[5][1] !== drive ||
        {cat_hi,cat_lo} !== drive || {pat_hi,pat_lo} !== drive ||
        record.f[1][3:2] !== drive || through_tran !== drive[1] ||
        {g[1].gy[1], g[0].gy[1]} !== drive)
      $fatal(1, "alias connectivity");
  endtask

  initial begin
    drive = 2'b10;
    #1;
    check_connectivity;
    $inspect_alias(1'b0);
    drive = 2'b01;
    #1;
    check_connectivity;
    $inspect_alias(1'b1);
  end
endmodule

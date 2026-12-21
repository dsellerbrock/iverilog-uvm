module top;
  reg [15:0] byte_drive;
  wire [15:0] byte_rhs;
  wire [15:0] word;
  alias {word[7:0], word[15:8]} = byte_rhs;
  assign byte_rhs = byte_drive;

  reg [3:0] nested_drive;
  wire [3:0] nested_rhs;
  wire n0, n1, n2, n3;
  alias {n0, {n1, n2}, n3} = nested_rhs;
  assign nested_rhs = nested_drive;

  reg [3:0] pattern_drive;
  wire [3:0] pattern_rhs;
  wire p0, p1, p2, p3;
  alias '{p0, p1, p2, p3} = pattern_rhs;
  assign pattern_rhs = pattern_drive;

  reg [1:0] chain_drive;
  wire [1:0] chain0, chain1;
  wire chain_hi, chain_lo;
  alias chain0 = chain1 = {chain_hi, chain_lo};
  assign chain0 = chain_drive;

  task check_connectivity;
    if (word !== {byte_drive[7:0], byte_drive[15:8]} ||
        byte_rhs !== byte_drive)
      $fatal(1, "byte-swap alias connectivity");
    if (n0 !== nested_drive[3] || n1 !== nested_drive[2] ||
        n2 !== nested_drive[1] || n3 !== nested_drive[0] ||
        {n0, n1, n2, n3} !== nested_drive ||
        nested_rhs !== nested_drive)
      $fatal(1, "nested concat alias connectivity");
    if (p0 !== pattern_drive[3] || p1 !== pattern_drive[2] ||
        p2 !== pattern_drive[1] || p3 !== pattern_drive[0] ||
        {p0, p1, p2, p3} !== pattern_drive ||
        pattern_rhs !== pattern_drive)
      $fatal(1, "pattern alias connectivity");
    if (chain0 !== chain_drive || chain1 !== chain_drive ||
        {chain_hi, chain_lo} !== chain_drive)
      $fatal(1, "composite RHS chain connectivity");
  endtask

  initial begin
    byte_drive = 16'hA1C3;
    nested_drive = 4'b1001;
    pattern_drive = 4'b0110;
    chain_drive = 2'b10;
    #1;
    check_connectivity;
    $inspect_alias(1'b0);
    byte_drive = 16'h5E0F;
    nested_drive = 4'b0110;
    pattern_drive = 4'b1001;
    chain_drive = 2'b01;
    #1;
    check_connectivity;
    $inspect_alias(1'b1);
  end
endmodule

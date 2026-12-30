// IEEE 1800-2017/2023 37.17, 37.23, 37.25 and 7.3.2: a packed tagged union
// variable exposes its declared union typespec, including tag storage,
// member payload bounds, nested tagged types and void alternatives.
module issue4053_packed_tagged_typespec;
  typedef union tagged packed {
    void none;
    bit [3:0] nibble;
    logic [7:0] value;
  } p_t;
  typedef union tagged packed {
    bit [11:0] wide;
    p_t nested;
  } outer_t;
  typedef union packed {
    bit [7:0] byte_val;
    logic [7:0] nib;
  } u_t;

  p_t p;
  outer_t outer;
  u_t u;

  initial begin
    if ($bits(p_t) != 10 || $bits(outer_t) != 13 || $bits(u_t) != 8)
      $fatal(1, "wrong tagged union widths");

    p = tagged nibble 4'h9;
    if (p.nibble !== 4'h9 || p[9:8] !== 2'd1)
      $fatal(1, "nibble member or tag wrong: %b", p);
    outer = tagged nested p;
    if (outer.nested !== p || outer[12] !== 1'b1)
      $fatal(1, "nested tagged member or tag wrong: %b", outer);

    u = 8'h5a;
    if (u.byte_val !== 8'h5a || u.nib !== 8'h5a)
      $fatal(1, "untagged packed union member view wrong: %b", u);

    $probe4053;
    p = tagged value 8'ha5;
    if (p.value !== 8'ha5 || p[9:8] !== 2'd2)
      $fatal(1, "value member or tag wrong: %b", p);
    $probe4053;
    p = tagged nibble 4'h6;
    if (p.nibble !== 4'h6 || p[9:8] !== 2'd1)
      $fatal(1, "nibble tag change wrong: %b", p);
    $probe4053;
    $display("SV PASS");
    $finish;
  end
endmodule

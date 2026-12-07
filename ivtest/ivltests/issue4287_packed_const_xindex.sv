// IEEE 1800-2017/2023 11.5.1: an index with x or z bits is invalid, and
// reading a 4-state type through an invalid index returns x for every bit
// of the selected element (0 for a 2-state type). For a leading index into
// a multi-dimensional packed array the selected element spans all the
// remaining packed dimensions, so the constant-folded result must carry
// that element width. It must also agree with the run-time index path.
module issue4287_packed_const_xindex;
  logic [1:0][7:0] pk = 16'ha55a;
  logic [3:0][3:0] p4 = 16'h1234;
  logic [1:0][1:0][7:0] a3 = 32'hdeadbeef;
  bit [1:0][7:0] b2 = 16'h1234;
  logic [7:0] v = 8'h5a;
  logic [7:0] q;
  logic i;
  integer errors = 0;

  task automatic expect1(input string label, input logic got, input logic exp);
    if (got !== exp) begin
      $display("FAIL %s: expected %b, got %b", label, exp, got);
      errors += 1;
    end
  endtask

  task automatic expect4(input string label, input logic [3:0] got,
                         input logic [3:0] exp);
    if (got !== exp) begin
      $display("FAIL %s: expected %b, got %b", label, exp, got);
      errors += 1;
    end
  endtask

  task automatic expect8(input string label, input logic [7:0] got,
                         input logic [7:0] exp);
    if (got !== exp) begin
      $display("FAIL %s: expected %b, got %b", label, exp, got);
      errors += 1;
    end
  endtask

  task automatic expect16(input string label, input logic [15:0] got,
                          input logic [15:0] exp);
    if (got !== exp) begin
      $display("FAIL %s: expected %b, got %b", label, exp, got);
      errors += 1;
    end
  endtask

  initial begin
    i = 1'bx;

    // A constant x/z index selects the whole 8-bit element.
    expect8("pk[1'bx]", pk[1'bx], 8'bx);
    expect8("pk[1'bz]", pk[1'bz], 8'bx);
    // The run-time index path already produced all x.
    expect8("pk[i]", pk[i], 8'bx);

    // Leading index of a 3-D array selects two packed dimensions (16 bits).
    expect16("a3[1'bx]", a3[1'bx], 16'bx);
    // A following index reduces the selection to one 8-bit element.
    expect8("a3[1][1'bx]", a3[1][1'bx], 8'bx);

    // 4-bit elements.
    expect4("p4[2'bx]", p4[2'bx], 4'bx);
    expect4("p4[{i,i}]", p4[{i,i}], 4'bx);

    // A select that leaves a single bit is still just 1'bx.
    expect1("v[1'bx]", v[1'bx], 1'bx);
    expect1("pk[0][1'bx]", pk[0][1'bx], 1'bx);

    // 11.5.1: a 2-state type returns zero through an invalid index.
    expect8("b2[1'bx]", b2[1'bx], 8'h00);

    // The all-x value flows through an assignment.
    q = pk[1'bx];
    expect8("assigned q", q, 8'bx);

    if (errors != 0)
      $fatal(1, "%0d checks failed", errors);
    $display("PASS constant x/z index selects all-x packed element");
  end
endmodule

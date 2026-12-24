// IEEE 1800-2017/2023 10.9 / 11.4.5: fixed unpacked arrays compare
// element-by-element, including typed assignment-pattern operands for ==,
// !=, === and !== in one and multiple dimensions.
module issue4554_typed_pattern_equality;
  typedef int arr_t[2];
  typedef int d3_t[2:0];
  typedef int d2_t[1:0];
  typedef int up3_t[0:2];
  typedef int row_t[2];
  typedef row_t mat_t[2];
  typedef logic [3:0] l4_t[2];

  arr_t A = arr_t'{1, 2};
  d3_t D = d3_t'{10, 20, 30};
  up3_t U = up3_t'{10, 20, 30};
  mat_t M = mat_t'{ '{1, 2}, '{3, 4} };
  l4_t LX = l4_t'{4'b10x1, 4'b0000};

  initial begin
    if (A != arr_t'{1, 2}) begin $display("FAIL arr eq"); $finish(1); end
    if (arr_t'{1, 2} != A) begin $display("FAIL arr lhs"); $finish(1); end
    if (A == arr_t'{2, 1}) begin $display("FAIL arr ne"); $finish(1); end
    if (!(A != arr_t'{2, 1})) begin $display("FAIL arr != "); $finish(1); end
    if (!(A === arr_t'{1, 2})) begin $display("FAIL arr ==="); $finish(1); end
    if (A !== arr_t'{1, 2}) begin $display("FAIL arr !==="); $finish(1); end

    if (D != d3_t'{10, 20, 30}) begin $display("FAIL desc eq"); $finish(1); end
    if (D == d3_t'{10, 20, 31}) begin $display("FAIL desc ne"); $finish(1); end
    if (D != up3_t'{10, 20, 30}) begin $display("FAIL mirror eq"); $finish(1); end
    if (D[1:0] != d2_t'{20, 30}) begin $display("FAIL slice eq"); $finish(1); end
    if (D[1:0] == d2_t'{30, 20}) begin $display("FAIL slice ne"); $finish(1); end

    if (M != mat_t'{ '{1, 2}, '{3, 4} }) begin $display("FAIL mat eq"); $finish(1); end
    if (M == mat_t'{ '{1, 2}, '{3, 5} }) begin $display("FAIL mat ne"); $finish(1); end
    if (M != mat_t'{ '{1, 2}, '{3, 4} }) begin $display("FAIL mat lhs"); $finish(1); end
    if (mat_t'{ '{1, 2}, '{3, 4} } != M) begin $display("FAIL mat lhs2"); $finish(1); end
    if (mat_t'{ '{1, 2}, '{3, 4} } == mat_t'{ '{1, 2}, '{3, 5} }) begin
      $display("FAIL mat pat ne"); $finish(1);
    end

    if (!(LX === l4_t'{4'b10x1, 4'b0000})) begin $display("FAIL x ==="); $finish(1); end
    if (!(LX !== l4_t'{4'b10x0, 4'b0000})) begin $display("FAIL x !=="); $finish(1); end

    $display("PASSED");
  end
endmodule

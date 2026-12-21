// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of a fixed-array class
// property whose leaf is an associative map keeps its declared value type
// for both the whole array and a single fixed-array slot.
typedef enum int {issue4546_A = 1, issue4546_B = 2} e4546_t;
typedef struct packed {logic [3:0] a, b;} ps4546_t;

class issue4546_holder;
  shortreal sr[2][int];
  e4546_t em[2][int];
  ps4546_t pm[2][int];
  logic lg[2][int];
  int unsigned um[2][int unsigned];
endclass

module issue4546_fixed_prop_leaf_format;
  task automatic check(input string got, input string want);
    if (got != want) begin
      $display("FAIL got=%s want=%s", got, want);
      $fatal(1, "issue4546 format mismatch");
    end
  endtask

  initial begin
    automatic issue4546_holder h = new;

    h.sr[1][-1] = 1.5;
    h.em[1][0] = issue4546_A;
    h.pm[1][0] = '{a:4'h3, b:4'h5};
    h.um[1][32'hffffffff] = 32'hffffffff;

    check($sformatf("%p", h.sr[0]), "'{default:0.0}");
    check($sformatf("%p", h.sr), "'{'{default:0.0}, '{-1:1.5}}");
    check($sformatf("%p", h.em[1]), "'{0:issue4546_A}");
    check($sformatf("%p", h.em), "'{'{default:0}, '{0:issue4546_A}}");
    check($sformatf("%p", h.em[0]), "'{default:0}");
    check($sformatf("%p", h.pm[1]), "'{0:'{a:3, b:5}}");
    check($sformatf("%p", h.pm),
          "'{'{default:'{a:4'bxxxx, b:4'bxxxx}}, '{0:'{a:3, b:5}}}");
    check($sformatf("%p", h.pm[0]),
          "'{default:'{a:4'bxxxx, b:4'bxxxx}}");
    check($sformatf("%p", h.lg), "'{'{default:'x}, '{default:'x}}");
    check($sformatf("%p", h.lg[0]), "'{default:'x}");
    check($sformatf("%p", h.um[1]), "'{4294967295:4294967295}");
    check($sformatf("%p", h.um),
          "'{'{default:'0}, '{4294967295:4294967295}}");
    $display("PASSED");
    $finish(0);
  end
endmodule

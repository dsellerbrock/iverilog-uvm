// IEEE 1800-2017 27.5: a hierarchical reference into a generate block is
// meaningful only when that block is instantiated.  A reference to a block
// whose if/case branch was not taken must be an elaboration error, not a
// compile-progress warning that lets the name silently read 0 (issue #4170).
module issue4170_if;
  parameter ENABLE = 0;
  if (ENABLE) begin : g
    logic sig;
  end
  initial if (g.sig) $display("unreachable");
endmodule

module issue4170_case;
  parameter ENABLE = 0;
  case (ENABLE)
    1: begin : g
      logic sig;
    end
    default: begin : d
      logic sig;
    end
  endcase
  initial case (g.sig)
    1'b0: $display("unreachable");
    default: $display("unreachable");
  endcase
endmodule

module issue4170_for_test;
  parameter ENABLE = 0;
  if (ENABLE) begin : g
    logic sig;
  end
  initial for (int i = 0; i < g.sig; i = i + 1) $display("unreachable");
endmodule

module issue4170_for_init;
  parameter ENABLE = 0;
  if (ENABLE) begin : g
    logic sig;
  end
  initial for (int i = g.sig; i < 1; i = i + 1) $display("unreachable");
endmodule

module issue4170_nested;
  parameter ENABLE = 0;
  if (ENABLE) begin : outer
    if (ENABLE) begin : inner
      logic sig;
    end
  end
  initial if (inner.sig) $display("unreachable");
endmodule

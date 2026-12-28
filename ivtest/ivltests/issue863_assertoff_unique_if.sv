module issue863_assertoff_unique_if;
  bit a = 0;
  initial begin
    $assertoff;
    unique if (a) $display("unreachable");
    unique case (2) 0: ; 1: ; endcase
    #1 $asserton;
    unique if (a) $display("unreachable");
    #1 $assertkill;
    unique case (2) 0: ; 1: ; endcase
    #1 $assertcontrol(4);
    unique if (a) $display("unreachable");
    unique case (2) 0: ; 1: ; endcase
    #1 $finish;
  end
endmodule

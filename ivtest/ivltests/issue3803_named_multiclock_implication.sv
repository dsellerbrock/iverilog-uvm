// Issue #3803 diagnosis (2026-12-09), not yet a fix:
// The builder for this declaration body is pform_sva_paren_conseq()
// (parse.y rule at line 10393), not pform_sva_tree_implication().
// The stored implication keeps unclocked single steps: clk=0,
// seqclk=0, mcpre=-1. Expanding both named multiclocked sequence
// references into cloned bodies and building a composite implication
// (sva_composite_impl_) moves past the "no clocking event" error but
// then stops at pform.cc:41999:
//   sorry: a nested property operator could not be expanded;
//   the assertion is dropped.
// because pform_make_composite_assertion_() refuses a composite while
// sva_sub_request_ is set. That guard is the next site to repair.
module m;
  bit clk1 = 0, clk2 = 0;
  bit a = 1, b = 1, c = 1;
  sequence s1;
    a ##1 b;
  endsequence
  sequence s2;
    c ##1 a;
  endsequence
  sequence mult_s;
    @(posedge clk1) a ##1 @(posedge clk2) s2;
  endsequence
  property mult_p;
    mult_s |=> mult_s;
  endproperty
  int passes = 0;
  assert property (mult_p) passes++;
  initial begin
    #1 clk1 = 1; #1 clk1 = 0;
    #1 clk2 = 1; #1 clk2 = 0;
    #1 clk1 = 1; #1 clk1 = 0;
    #2 $display("passes=%0d", passes); $finish;
  end
endmodule

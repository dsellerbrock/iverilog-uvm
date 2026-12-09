/* IEEE 1800-2017 10.9 Syntax 10-5 and Annex A.6.7.1: the inner brace of a
   replicated assignment pattern needs a member expression. */
module top;
  int q[$];
  initial q = '{2{}};   // rejected
endmodule

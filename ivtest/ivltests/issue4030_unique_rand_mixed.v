// ISSUE #4030: a rand queue or dynamic array beside another operand in a
// unique group needs its elements solved (IEEE 1800-2017 18.5.5 /
// 1800-2023 18.5.4). That is not implemented yet, so elaboration must say so
// rather than lower a group that silently ignores the container.
class mixed_rand_c;
  rand logic [3:0] a;
  rand logic [3:0] q[$];
  constraint u { unique {a, q}; }
endclass

module issue4030_unique_rand_mixed;
  mixed_rand_c c = new;
  initial $finish;
endmodule

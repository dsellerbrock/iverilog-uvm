// IEEE 1800-2017 18.4 excludes rand real. A real random property in a
// solve-before ordered class must be a compile-time error in the 2017 edition.
class rand_real_product_2017;
  rand real value;
  rand bit selected;
  constraint order_c { solve value before selected; }
endclass

module issue4365_real_product_solve_before;
  rand_real_product_2017 item;
  initial item = new;
endmodule

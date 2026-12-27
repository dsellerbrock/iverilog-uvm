// IEEE 1800-2017 18.4 excludes rand real. A real random property in a
// class must be a compile-time error in the 2017 edition.
class rand_real_2017;
  rand real value;
endclass

module issue4364_real_product_sampling;
  rand_real_2017 item;
  initial item = new;
endmodule

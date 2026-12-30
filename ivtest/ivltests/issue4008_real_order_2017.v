// IEEE 1800-2017 18.4 excludes rand real. A pair of rand real properties used
// by an order constraint must be a compile-time error in the 2017 edition.
class ordered_real_2017;
  rand real a, b;
  constraint c { a < b; a >= 1.0; a <= 2.0; b <= 3.0; }
endclass

module issue4008_real_order_2017;
  ordered_real_2017 item;
  initial item = new;
endmodule

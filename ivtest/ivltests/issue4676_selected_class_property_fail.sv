// IEEE 1800-2017/2023 10.6.1/10.6.2 prohibit bit/part selects of variables as
// procedural continuous assignment and force/release targets. Class-property
// l-values must report the same compile-time error as ordinary variables.
class C;
  bit [3:0] q;
  bit [7:0] packed_arr [2];
endclass

module issue4676_selected_class_property_fail;
  C c;
  bit [3:0] value = 4'h5;
  initial begin
    c = new;
    assign c.q[0] = 1'b1;                  // E1
    deassign c.q[1];                       // E2
    force c.q[3:2] = 2'b11;                // E3
    release c.q[1:0];                      // E4
    assign c.packed_arr[0][0] = 1'b1;       // E5
    force c.packed_arr[1][7:4] = 4'h0;      // E6
    value = 4'h5;
  end
endmodule

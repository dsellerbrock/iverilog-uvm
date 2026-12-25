// IEEE 1800-2017/2023 21.2.1.1: an unpacked array of byte is legal as an
// unformatted $display/$write argument and prints its byte string.
module issue4621_byte_array_display;
  byte ba[3];
  byte desc[2:1];

  initial begin
    ba[0] = "A";
    ba[1] = "B";
    ba[2] = "C";
    desc[2] = "X";
    desc[1] = "Y";
    $display(ba);
    $display("A=%s", ba);
    $write(ba, "|", desc, "\n");
    $display("%p", ba);
  end
endmodule

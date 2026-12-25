// IEEE 1800-2017/2023 21.2.1.1: a queue or dynamic array of byte is legal
// as an unformatted $display/$write argument and prints its byte string.
module issue4622_byte_container_display;
  byte q[$];
  byte da[];

  initial begin
    q.push_back("A");
    q.push_back("B");
    da = new[2];
    da[0] = "C";
    da[1] = "D";
    $display(q);
    $display("Q=%s", q);
    $write(q, "|", da, "\n");
    $display(da);
    $display("D=%s", da);
    $display("%p", q);
    $display("%p", da);
  end
endmodule

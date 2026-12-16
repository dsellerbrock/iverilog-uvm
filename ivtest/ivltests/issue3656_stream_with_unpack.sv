// IEEE 1800-2017/2023 11.4.14.4: an unpacking stream with a `with`
// range target trims the source to the actual target width before
// reversing the stream blocks.
module test;
  byte h, g, d[];
  int n;
  int errors = 0;

  initial begin
    {<<8{h, g}} = 32'h11223344;
    if (h !== 8'h22 || g !== 8'h11) errors++;

    d = new[1];
    {<<8{h, d with [0 +: 1]}} = 32'h11223344;
    if (h !== 8'h22 || d[0] !== 8'h11) errors++;

    d = new[2];
    {<<8{h, d with [0 +: 2]}} = 32'h11223344;
    if (h !== 8'h33 || d[0] !== 8'h22 || d[1] !== 8'h11) errors++;

    d = new[1];
    {<<{h, d with [0 +: 1]}} = 32'h11223344;
    if (h !== 8'h44 || d[0] !== 8'h88) errors++;

    n = 1;
    d = new[1];
    {<<8{h, d with [0 +: n]}} = 32'h11223344;
    if (h !== 8'h22 || d[0] !== 8'h11) errors++;

    n = 2;
    d = new[2];
    {<<8{h, d with [0 +: n]}} = 32'h11223344;
    if (h !== 8'h33 || d[0] !== 8'h22 || d[1] !== 8'h11) errors++;

    if (errors) $display("FAILED: %0d checks", errors);
    else $display("PASSED");
  end
endmodule

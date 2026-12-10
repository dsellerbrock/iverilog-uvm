/* IEEE 1800-2017/2023 21.7.2.3 and 37.16: a net keeps its declared
   built-in kind in VPI (vpiNetType) and in the VCD $var keyword. A
   standalone undriven supply0 is still a supply0, not a wire. A uwire
   is reported as wire. */
module top;
  supply0 s0; supply1 s1;
  tri t; tri0 t0; tri1 t1;
  wand wa; wor wo; triand ta; trior to;
  trireg tr;
  wire w; uwire uw;

  integer fd, ch, col, i;
  reg [8*200-1:0] line;

  initial begin
    $dumpfile("issue4392_net_kind.vcd");
    $dumpvars(0, top);
    #1;
    $dumpflush;
    fd = $fopen("issue4392_net_kind.vcd", "r");
    if (fd == 0) begin
      $display("FAILED: cannot reopen the VCD dump");
      $finish;
    end
    col = 0;
    line = 0;
    ch = 0;
    while (! $feof(fd)) begin
      ch = $fgetc(fd);
      if (ch == -1) disable read_loop;
      if (ch >= 32 && ch < 127) begin
        line[col*8 +: 8] = ch[7:0];
        col = col + 1;
      end else if (ch == 10) begin
        if (line[7:0] == "$" && line[15:8] == "v" &&
            line[23:16] == "a" && line[31:24] == "r" &&
            line[47:40] != "r" && line[47:40] != "i") begin
          for (i = 0; i < col; i = i + 1)
            $write("%c", line[i*8 +: 8]);
          $write("\n");
        end
        col = 0;
        line = 0;
      end
    end
    read_loop: $fclose(fd);
    $display("PASSED");
    $finish;
  end
endmodule

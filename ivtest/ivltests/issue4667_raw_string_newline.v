module issue4667_raw_string_newline;
  string s = "first
second";
  initial $display("%s", s);
endmodule

/*
 * IEEE 1800-2017/2023 21.2.1: only a string literal argument is a format
 * string. A string variable is an argument value, so $display(foo, bar)
 * prints foo verbatim. Use a literal format to format bar.
 */
module main;

   string foo;
   string bar;

   initial begin
      foo = "%0s";
      bar = "PASSED";

      $display("%0s", bar);
      $display(foo, bar);
      $finish;
   end
endmodule // main

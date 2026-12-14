// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of an associative
// array whose element is another associative array prints the nested
// pattern recursively. A named map of maps and a map element both render.
module issue4126_nested_assoc_p;
  int am[string][string];
  int am2[string][int];
  int mm[int][string];

  initial begin
    am = '{"a": '{"b": 1}};
    am2 = '{"k": '{5: 7}};
    mm = '{3: '{"z": 4}, -2: '{"y": 6}};
    $display("am=%p", am);
    $display("elem=%p", am["a"]);
    $display("v=%0d", am["a"]["b"]);
    $display("am2=%p", am2);
    $display("mm=%p", mm);
  end
endmodule

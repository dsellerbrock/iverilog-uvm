module value_sink(input logic x);
endmodule

checker value_checker(input logic x);
endchecker

module issue4049_checker_event_value_port_fail;
  logic a = 0, b = 0;
  value_sink sink(.x(a or b));
  value_checker chk(.x(a or b));
endmodule

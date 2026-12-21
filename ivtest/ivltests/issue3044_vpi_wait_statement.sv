module top;
  logic go;

  task automatic inspect_me;
    wait (go) $display("go");
    return;
  endtask

  initial begin
    $prop3044_check;
    #1;
    $finish;
  end
endmodule

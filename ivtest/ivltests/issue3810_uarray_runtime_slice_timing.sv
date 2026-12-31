module issue3810_uarray_runtime_slice_timing;
  int b [0:5];
  int s [0:1];
  logic go;
  integer i;
  integer delay_calls;
  integer repeat_calls;

  initial begin
    delay_calls = 0;
    repeat_calls = 0;
  end

  function automatic integer dly();
    delay_calls = delay_calls + 1;
    return 1;
  endfunction

  function automatic integer rpt();
    repeat_calls = repeat_calls + 1;
    return 2;
  endfunction

  initial begin
    // Blocking time delay: snapshot RHS at issue, resolve LHS at resume.
    b = '{0,0,0,0,0,0};
    i = 1;
    s = '{10,20};
    fork
      begin
        #1 i = 3;
        s = '{30,40};
      end
      begin
        b[i+:2] = #2 s;
        $display("BLOCK-DELAY t=%0t b=%p", $time, b);
      end
    join

    // Blocking event control: snapshot RHS at issue, resolve LHS at resume.
    b = '{0,0,0,0,0,0};
    i = 1;
    s = '{11,22};
    fork
      begin
        #1 i = 4;
        s = '{33,44};
        #1 go = 1;
        #1 go = 0;
      end
      begin
        b[i+:2] = @(go) s;
        $display("BLOCK-EVENT t=%0t b=%p", $time, b);
      end
    join

    // NBA delay: evaluate the delay expression once and capture target/RHS.
    b = '{0,0,0,0,0,0};
    i = 1;
    s = '{50,60};
    b[i+:2] <= #(dly()) s;
    i = 3;
    s = '{70,80};
    #1 $display("NBA-DELAY-BEFORE t=%0t b=%p calls=%0d",
                $time, b, delay_calls);
    #0 $display("NBA-DELAY-ZERO t=%0t b=%p calls=%0d",
                $time, b, delay_calls);
    #1 $display("NBA-DELAY-AFTER t=%0t b=%p calls=%0d",
                $time, b, delay_calls);

    // Two outstanding NBA event updates capture target and RHS at issue.
    b = '{0,0,0,0,0,0};
    i = 1;
    s = '{101,102};
    b[i+:2] <= @(go) s;
    i = 3;
    s = '{103,104};
    b[i+:2] <= @(go) s;
    i = 5;
    s = '{105,106};
    #1 go = 1;
    #0 $display("NBA-EVENT-ZERO t=%0t b=%p", $time, b);
    #1 $display("NBA-EVENT-AFTER t=%0t b=%p", $time, b);

    // Repeat event control: evaluate the repeat expression once.
    b = '{0,0,0,0,0,0};
    i = 1;
    s = '{201,202};
    b[i+:2] <= repeat(rpt()) @(go) s;
    i = 4;
    s = '{203,204};
    #1 go = 0;
    #0 $display("NBA-REPEAT-ZERO1 t=%0t b=%p calls=%0d",
                $time, b, repeat_calls);
    #1 $display("NBA-REPEAT-ONE t=%0t b=%p calls=%0d",
                $time, b, repeat_calls);
    go = 1;
    #0 $display("NBA-REPEAT-ZERO2 t=%0t b=%p calls=%0d",
                $time, b, repeat_calls);
    #1 $display("NBA-REPEAT-AFTER t=%0t b=%p calls=%0d",
                $time, b, repeat_calls);

    // Timed assignment pattern NBA: snapshot pattern and target at issue.
    b = '{0,0,0,0,0,0};
    i = 2;
    b[i+:2] <= #1 '{301,302};
    i = 4;
    #1 $display("NBA-PATTERN-BEFORE t=%0t b=%p", $time, b);
    #0 $display("NBA-PATTERN-ZERO t=%0t b=%p", $time, b);
    #1 $display("NBA-PATTERN-AFTER t=%0t b=%p", $time, b);

  end
endmodule

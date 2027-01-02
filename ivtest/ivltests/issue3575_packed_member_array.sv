// Issue #3575: packed struct/union members of unpacked array words are
// reachable with vpiMember and vpi_handle_by_name, and their values and
// writeback follow the containing array word.
module top;
  typedef struct packed { logic [1:0] a; bit b; } ps_t;
  typedef struct packed { ps_t in; logic [3:0] c; } nested_t;
  typedef union packed { logic [1:0] a; bit [1:0] b; } pu_t;

  ps_t pa [0:1];
  nested_t na [0:1];
  pu_t ua [0:1];

  initial begin
    pa[0].a = 2'b10;
    pa[0].b = 1'b1;
    pa[1].a = 2'b01;
    pa[1].b = 1'b0;
    na[0].in.a = 2'b10;
    na[0].in.b = 1'b1;
    na[0].c = 4'b1010;
    na[1].in.a = 2'b01;
    na[1].in.b = 1'b0;
    na[1].c = 4'b0101;
    ua[0] = 2'b10;
    ua[1] = 2'b01;
    #1;
    $probe3575;
    #1;
    if (pa[1].a !== 2'b11 || pa[1].b !== 1'b0 ||
        na[0].in.a !== 2'b10 || na[0].in.b !== 1'b0 ||
        na[0].c !== 4'b1010 || ua[0].a !== 2'b01 || ua[0].b !== 2'b01)
      $display("FAIL: writeback");
    else
      $display("SV PASS");
    $finish;
  end
endmodule

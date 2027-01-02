// Issue #4689: packed struct/union members of dynamic-array and queue words
// are reachable with vpiMember and vpi_handle_by_name, and their values and
// writeback follow the containing container word.
module top;
  typedef struct packed { logic [1:0] a; bit b; } ps_t;
  typedef struct packed { ps_t in; logic [3:0] c; } nested_t;
  typedef union packed { logic [1:0] a; bit [1:0] b; } pu_t;

  ps_t da[];
  nested_t dn[];
  pu_t du[];
  ps_t q[$];
  nested_t qn[$];
  pu_t qu[$];

  initial begin
    da = new[2];
    da[0] = '{a:2'b10, b:1'b1};
    da[1] = '{a:2'b01, b:1'b0};
    dn = new[1];
    dn[0] = '{in:'{a:2'b10, b:1'b1}, c:4'b1010};
    du = new[1];
    du[0] = 2'b10;
    q.push_back('{a:2'b10, b:1'b1});
    q.push_back('{a:2'b01, b:1'b0});
    qn.push_back('{in:'{a:2'b10, b:1'b1}, c:4'b1010});
    qu.push_back(2'b10);
    #1;
    $probe4689;
    #1;
    if (da[0].a !== 2'b11 || da[0].b !== 1'b1 || da[1].a !== 2'b01 ||
        q[0].a !== 2'b11 || q[0].b !== 1'b1 || q[1].a !== 2'b01 ||
        dn[0].in.a !== 2'b10 || dn[0].in.b !== 1'b0 || dn[0].c !== 4'b1010 ||
        du[0].a !== 2'b01 || qu[0].a !== 2'b01)
      $display("FAIL: writeback");
    else
      $display("SV PASS");
    $finish;
  end
endmodule

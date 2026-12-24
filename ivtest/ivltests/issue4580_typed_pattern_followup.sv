// IEEE 1800-2017/2023 10.9.1 / 11.4.5: fixed unpacked-array comparison with
// typed assignment patterns must cast each item to the element type, resolve
// parameterized pattern types per instance, recurse through default: and
// struct members, accept rows/members/array parameters, and compare strings.
module issue4580_param #(parameter int N = 2);
  typedef int a_t [N];
  a_t A = a_t'{default: 1};

  function automatic bit ok();
    return A == a_t'{default: 1};
  endfunction
endmodule

module issue4580_typed_pattern_followup;
  typedef byte b_t [2];
  typedef bit [7:0] u8_t [2];
  typedef logic signed [3:0] s4_t [2];
  typedef bit [2:0] u3_t [2];
  typedef int row_t [2];
  typedef row_t mat_t [2];
  typedef struct { int x; int y; } sx_t;
  typedef sx_t sa_t [2];
  typedef string str_t [2];
  typedef struct { int arr[2]; } box_t;
  class holder_t;
    row_t arr;
  endclass

  b_t B = '{-1, 0};
  u8_t U = '{8'hff, 0};
  s4_t S4 = '{4'sd5, -4'sd3};
  u3_t U3 = '{3'd5, 3'd2};
  mat_t M = '{'{5, 5}, '{5, 5}};
  sa_t ST = '{'{1, 2}, '{3, 4}};
  str_t STR = '{"hello", "world"};
  mat_t M2 = '{'{1, 2}, '{3, 4}};
  localparam row_t P = '{1, 2};
  box_t Box;
  holder_t Holder;
  int x = -1;
  bit [15:0] y = 16'h01ff;
  int v5 = 5;
  int vm3 = -3;
  int v13 = 13;
  int v2 = 2;

  issue4580_param #(2) u1();
  issue4580_param #(3) u2();

  task automatic check(input bit cond, input string name);
    if (!cond) begin
      $display("FAIL %s", name);
      $finish(1);
    end
  endtask

  initial begin
    Box.arr = '{1, 2};
    Holder = new;
    Holder.arr = '{7, 8};
    check(B == b_t'{x, 0}, "signed byte vars");
    check(B != b_t'{x, 1}, "signed byte ne");
    check(U == u8_t'{y, 0}, "unsigned byte wide var");
    check(S4 == s4_t'{v5, vm3}, "signed nibble vars");
    check(U3 == u3_t'{v13, v2}, "truncated unsigned vars");
    check(u1.ok(), "param instance 2");
    check(u2.ok(), "param instance 3");
    check(M == mat_t'{default: 5}, "nested default eq");
    check(!(M == mat_t'{default: 6}), "nested default ne");
    check(ST == sa_t'{'{1, 2}, '{3, 4}}, "struct array eq");
    check(ST != sa_t'{'{1, 2}, '{3, 5}}, "struct array ne");
    check(M2[0] == row_t'{1, 2}, "array row eq");
    check(!(M2[1] == row_t'{1, 2}), "array row ne");
    check(M2[1] == row_t'{3, 4}, "array row second");
    check(Box.arr == row_t'{1, 2}, "struct member array");
    check(Holder.arr == row_t'{7, 8}, "class member array eq");
    check(Holder.arr != row_t'{8, 7}, "class member array ne");
    check(P == row_t'{1, 2}, "parameter array eq");
    check(P != row_t'{2, 1}, "parameter array ne");
    check(STR == str_t'{"hello", "world"}, "string array eq");
    check(STR != str_t'{"hello", "xorld"}, "string array ne");
    check(!(STR == str_t'{"world", "hello"}), "string array order");
    $display("PASSED");
  end
endmodule

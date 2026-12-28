// IEEE 1800-2017/2023 4.9.2 and 10.6: an active procedural force observes
// class-property members, receiver rebinding, selectors, and isolation from
// the old receiver without reevaluating the RHS to arm its observer.
class issue3899_member_force_obj;
  logic [7:0] p;
endclass

module issue3899_proc_cont_rhs_member_force;
  issue3899_member_force_obj obj, other, old;
  logic [3:0] x, y, w;
  logic q;
  int c, calls, sel;

  function automatic int f(input int v);
    calls = calls + 1;
    return v + 1;
  endfunction

  initial begin
    obj = new;
    other = new;
    old = obj;
    obj.p = 8'h10;
    other.p = 8'h23;
    force {x, y} = obj.p;
    #1 $display("member init x=%0h y=%0h", x, y);

    obj.p = 8'h01;
    #1 $display("member write x=%0h y=%0h", x, y);

    obj = other;
    #1 $display("member rebind x=%0h y=%0h", x, y);

    other.p = 8'h45;
    #1 $display("member newwrite x=%0h y=%0h", x, y);

    old.p = 8'h67;
    #1 $display("member oldwrite x=%0h y=%0h", x, y);

    release {x, y};
    other.p = 8'h78;
    #1 $display("member released x=%0h y=%0h", x, y);

    sel = 4;
    force q = obj.p[sel];
    #1 $display("selector init q=%0b", q);

    sel = 7;
    #1 $display("selector sel q=%0b", q);

    other.p = 8'h80;
    #1 $display("selector write q=%0b", q);

    release q;
    sel = 4;
    other.p = 8'h00;
    #1 $display("selector released q=%0b", q);

    c = 2;
    other.p = 8'h10;
    #1;
    calls = 0;
    w = 0;
    force w = obj.p[3:0] + f(c);
    #1 $display("call init w=%0d calls=%0d", w, calls);

    other.p = 8'h21;
    #1 $display("call write w=%0d calls=%0d", w, calls);

    c = 4;
    #1 $display("call c w=%0d calls=%0d", w, calls);

    release w;
    other.p = 8'h12;
    #1 $display("call released w=%0d calls=%0d", w, calls);

    $display("PASSED");
  end
endmodule

/* Declared class methods and internal scopes (IEEE 1800-2017 37.29). */

class C;
  static function int sf(input int a);
    return a + 1;
  endfunction

  task t(input int a);
    int method_local;
    method_local = a;
  endtask

  extern function void ext();

  function new();
  endfunction

  int prop = 3;

  function int get_prop();
    return prop;
  endfunction
endclass

function void C::ext();
endfunction

/* Only the generated constructor exists here: it must not be a method. */
class E;
  int prop = 5;
endclass

module top;
  C c;
  E e;

  initial begin
    c = new;
    e = new;
    c.t(1);
    c.ext();
    if (C::sf(2) !== 3) $display("FAIL sf");
    if (c.get_prop() !== 3) $display("FAIL prop");
    $display("PASSED");
  end
endmodule

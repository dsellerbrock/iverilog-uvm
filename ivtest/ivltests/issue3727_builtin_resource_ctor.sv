// A class that extends the built-in semaphore or mailbox and declares no
// constructor still gets the implicit constructor that calls super.new()
// (IEEE 1800-2017/2023 8.7, 8.17), so its native resource exists.

class sem_plain extends semaphore;
endclass

class sem_ctor extends semaphore;
  function new(); super.new(); endfunction
endclass

class sem_deep extends sem_plain;
endclass

class box_plain extends mailbox #(int);
endclass

class box_ctor extends mailbox #(int);
  function new(); super.new(); endfunction
endclass

class box_deep extends box_plain;
endclass

module issue3727_builtin_resource_ctor;
  sem_plain sp;
  sem_ctor sc;
  sem_deep sd;
  box_plain bp;
  box_ctor bc;
  box_deep bd;
  int v;
  int got;

  initial begin
    sp = new;
    sc = new;
    sd = new;
    bp = new;
    bc = new;
    bd = new;

    sp.put(1);
    sc.put(1);
    sd.put(1);
    if (sp.try_get() != 1) $fatal(1, "semaphore with no constructor has no key");
    if (sc.try_get() != 1) $fatal(1, "semaphore with a constructor has no key");
    if (sd.try_get() != 1) $fatal(1, "deep semaphore subclass has no key");

    v = 7;
    bp.put(v);
    bc.put(v);
    bd.put(v);
    if (bp.num() != 1) $fatal(1, "mailbox with no constructor lost its message");
    if (bc.num() != 1) $fatal(1, "mailbox with a constructor lost its message");
    if (bd.num() != 1) $fatal(1, "deep mailbox subclass lost its message");

    got = 0;
    if (!bp.try_get(got) || got != 7) $fatal(1, "mailbox with no constructor returned a wrong message");
    if (!bd.try_get(got) || got != 7) $fatal(1, "deep mailbox subclass returned a wrong message");

    $display("PASS built-in resource constructors");
    $finish(0);
  end
endmodule

// NEG-DIAG: cannot be resolved as a class method
// IEEE 1800-2017/2023 19.3: a class-qualified block-event target must
// name a static method of a class that is in scope. A qualifier with no
// legal receiver (no such method) is rejected with a focused diagnostic
// instead of being silently ignored or crashing.
module covergroup_block_event_no_receiver;
  class C;
    static task ok();
    endtask

    // A qualified block event can only name a static method.
    function int nonstatic_m();
      nonstatic_m = 1;
    endfunction
  endclass

  covergroup cg_missing @@(end C::no_such_method);
    cp: coverpoint 1;
  endgroup

  covergroup cg_nonstatic @@(end C::nonstatic_m);
    cp: coverpoint 1;
  endgroup

  cg_missing cgm = new;
  cg_nonstatic cgn = new;

  initial begin
    $display("SHOULD-NOT-COMPILE");
    $finish;
  end
endmodule

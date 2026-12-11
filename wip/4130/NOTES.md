# #4130 parked: queue inout formal of a re-entered automatic function

Status: BLOCKED. No source change was made; the batch branch is untouched.

## Reproduced on the batch head (ebd42a1a3)

    iverilog -g2017 -s t -o t.vvp issue4130_repro.sv && vvp -n t.vvp
    head(1): '{1, 100}
    head(2): '{1, 101}     <- expected '{2, 101}
    ihead(1): 10
    ihead(2): 21

Same output with -g2023.

## Narrowed facts

- A queue or dynamic-array LOCAL of a recursive automatic function is per
  activation: `issue4130_local_queue_control.sv` prints f(0)='{0}, f(1)='{1},
  f(2)='{2}. So the automatic context allocation itself is sound.
- The failure is specific to a container formal. The outer `qi(1, iq)`
  activation's `bq` reads as `{1}` after the inner `qi(0, iq)` returns, i.e.
  the inner copy-in replaced the value the outer activation reads.
- Emitted VVP for the call site (TD_t.head):

      %alloc S_<qi>
      %load/vec4  <n>     ; %store/vec4  qi.n
      %ix/load 4, 0, 0
      %load/obj   head.iq
      %store/qobj/v qi.bq, 4, 32     ; copy-in
      %callf/void TD_t.qi, S_<qi>
      %ix/load 4, 0, 0
      %load/obj  qi.bq
      %store/qobj/v head.iq, 4, 32   ; copy-out
      %free S_<qi>

  The `%store/qobj` runtime helper (`store_qobj` in vvp/vthread.cc) resolves
  the destination with `get_queue_object<QTYPE>(thr, cp->net)` directly from
  the code's net. Unlike `%store/vec4`, that path does not visibly select the
  activation context, so the copy-in for the inner call lands in the queue
  object that the outer activation also sees.

## Why it is not fixed here

The next step is to make the queue/darray formal port functor resolve its
storage through the thread's automatic context (the way
`vvp_fun_fixed_darray_aa::write_instance_()` already does with
`vthread_get_wt_context_item_scoped`), and to check the copy-in/copy-out
ordering against `%alloc`/`%free`. That touches the shared queue store path
used by every container assignment, so it needs a wider regression pass than
this cycle allows. I did not weaken or skip any test, and I did not ship a
partial change.

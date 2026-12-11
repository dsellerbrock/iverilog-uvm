# #4130 parked: queue inout formal of a re-entered automatic function

Status: BLOCKED. A retry changed the symptom but not to a correct result, so
the source change was reverted. The batch branch carries no change for this
issue.

## Reproducer on the clean batch head (ebd42a1a3)

    iverilog -g2017 -s t -o t.vvp issue4130_repro.sv && vvp -n t.vvp
    head(1): '{1, 100}
    head(2): '{1, 101}     <- expected '{2, 101}
    ihead(1): 10
    ihead(2): 21

Same output with -g2023.

## Instrumented trace of the failure (clean build)

Added temporary prints in the generator (no, in vvp): `store_qobj`, the queue
store helpers, and `vvp_fun_signal_object_aa::get_object()`. All were removed
again.

    qi(1) enter: '{2}
    qi(0) enter: '{1}
    qi(0) after head: '{1}
    qi(0) exit: '{1, 100}
    head(1): '{1, 100}
    qi(1) after head: '{1}      <- the OUTER formal lost its '{2}
    qi(1) exit: '{1, 101}
    head(2): '{1, 101}

`qi(1)` reads the right value at entry and the right value after its own
push, but the nested `head(1) -> qi(0)` call replaces the outer activation's
`bq` with the inner copy-in value `{1}`.

The queue-object addresses show that the outer and inner activations mutate
one and the same `vvp_queue` instance: the inner copy-in mutates the object
in place, so the outer activation sees it too. The formal's per-frame
context slot holds the same object handle in both frames; the copy-in never
installs an independent object for the new frame.

## Retry that was tried and reverted

Added `vvp_fun_signal_object::get_object_for_write()` (a write-side twin of
`get_object()`; `_aa` resolves it through
`vthread_get_wt_context_item_scoped`), made `vvp_ref_signal_aa` forward it,
and used it in the queue mutation helper and the two `%delete` queue paths.

Result with that build:

    head(1): '{2, 100}   <- now wrong (was '{1, 100})
    head(2): '{2, 101}   <- now right

The two activations simply swapped which copy-in/copy-out pair wins, so the
change moved the aliasing, it did not remove it. It was reverted and the
tree was rebuilt clean.

## What the next attempt needs

The copy-in path for a container formal mutates the formal's queue object in
place (`queue->copy_elems(...)` in `store_qobj`) instead of installing an
independent value for the new frame. The next step is to make the automatic
container formal get a fresh, frame-owned object per activation (a real
copy-in store through the activation context, like the scalar
`%store/vec4`/`recv_vec4` path), or to give the copy-in/copy-out the same
explicit `%copyout/enter` / `%copyout/context` intervals that the
function-result path already uses (see `draw_copy_out_context()` in
`tgt-vvp/draw_ufunc.c`); the statement-call path in this reproducer emits
neither interval. That touches the shared container store path and needs the
full container-assignment regression pass.

## Controls that pass

- Queue and dynamic-array locals of a recursive automatic function are per
  activation (`issue4130_local_queue_control.sv`).
- A nested call of a *different* automatic function with an `inout` queue
  formal is correct.
- Sequential `inout` queue calls with different actuals are correct.

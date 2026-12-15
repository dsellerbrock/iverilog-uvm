# #3622: NBA with intra-assignment event control inside an automatic task never updates its target

Reproduced on current head. v=0,0 w=51 s=0 (expected v=41,42 s=61).

Root cause: in an automatic task, `v[k] <= @(posedge clk) val;` schedules an evctl_array on a task-scoped posedge-clk event object (E_ inside the autotask scope). The caller frees the task frame right after `%join` returns, because EVCTLI/EVCTLC do not suspend the thread. Once the frame is freed, the task-scoped event object no longer fires, so the evctl_array's run_run() is never called and the assignment is lost. Static task works because its frame persists.

Fix requires either (a) keeping the automatic task frame alive until pending evctl on its events have fired, or (b) routing the event control through a persistent (module-level) posedge-clk event object instead of a task-scoped one. Both touch task frame lifetime / event scoping in vthread.cc and elaboration.

Blocker: architectural change to automatic task frame lifetime and event scoping; not attempted beyond reproduction and debugging.

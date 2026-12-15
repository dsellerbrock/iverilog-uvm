# #3733: @(posedge vif.clk) keeps waiting on old interface instance

Reproduced on current head (10/50). Both s1 and s2 wake at t=10000 instead of 5000.

Root cause: in vvp/vthread.cc, event expressions reading through a vif record the resolved net source from the *current* interface instance (event_expr_vif_property_read_ -> event_expr_record_net_source_). The observer only tracks these resolved net sources, so when the vif handle is reassigned, the observer is not notified and keeps waiting on the old instance's clock net.

Fix requires tracking the vif handle itself as an event source so reassignment triggers re-evaluation of the event expression and re-resolution of the member net. This touches the vif-handle event source tracking and observer re-evaluation machinery; not attempted in this cycle.

Blocker: architectural change to vif handle event-source tracking; needs design beyond a local patch.

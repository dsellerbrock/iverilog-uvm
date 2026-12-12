# wip/4319 — two-state interface-input first time-zero delivery

Issue: #4319 (part 3/3 of #3502). Prerequisite #4317 is merged on
batch/freebuff-fixes-1.

## Reproducer (fails on batch head 87f785a5b)

```systemverilog
interface bus_if;
  bit rst;          // two-state member, default 0
endinterface
module dev(bus_if bus);
  tri rst;
  assign rst = bus.rst;
  int negs = 0;
  always @(negedge rst) negs++;
endmodule
```

At t=1 `rst` reads 0 but `negs` is 0: the z->0 first delivery produces no
negedge. Expected exactly one time-zero negedge (4.9.1, 9.4.2).

## What was tried

- `make_vif_member_continuous_proxy_` now takes an `active_preload` flag, and
  the interface-member read path set it for an undelayed net destination. The
  generated vvp gains `BUFZT0` for the proxy carrier, but the edge is still
  lost: the synthesized time-zero initial runs before `always @(negedge rst)`
  arms, and the staged Active delivery is queued during the startup window
  rather than after it.
- That change is reverted; it did not fix the behavior.

## Open question

The issue asks for a "startup driver mode" that holds the proxy preload and
queues the first evaluated result to normal Active after already queued
startup threads arm. Find how `active_preload` deliveries from the design-load
init list are held past thread startup; the synthesized initial is a thread
start, not an init-list value, so it needs the same deferral. Compare the
plain `assign t2s = b2s;` shape of row 24 (issue4317), which does produce the
t0 negedge, with the vif proxy shape.

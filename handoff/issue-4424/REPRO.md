# Issue #4424 reproduction (blocked: feature-scale, not a bounded fix)

Base: origin/main e7f0ba14b.

## Reducer

`probe.c` registers `$probe`, finds the first `vpiAssertion` handle and calls
`vpi_control(637, handle)` and `vpi_control(638, handle)`:

```c
#include <sv_vpi_user.h>
#include <vpi_user.h>
static PLI_INT32 probe(PLI_BYTE8 *u) {
  (void)u;
  vpiHandle it = vpi_iterate(vpiAssertion, NULL);
  vpiHandle a = it ? vpi_scan(it) : NULL;
  if (!a) { vpi_printf("no assertion handle\n"); return 0; }
  vpi_printf("type=%d name=%s\n", vpi_get(vpiType, a), vpi_get_str(vpiName, a));
  PLI_INT32 r1 = vpi_control(637, a);
  PLI_INT32 r2 = vpi_control(638, a);
  vpi_printf("637=%d 638=%d\n", (int)r1, (int)r2);
  return 0;
}
static void setup(void) { s_vpi_systf_data tf = {0}; tf.type=vpiSysTask; tf.tfname="$probe";
  tf.calltf=probe; vpi_register_systf(&tf); }
void (*vlog_startup_routines[])(void) = {setup, 0};
```

`t.sv`:

```verilog
module top;
  reg clk = 0, a = 0, b = 0;
  always #1 clk = ~clk;
  property p; @(posedge clk) a |-> b; endproperty
  ap: assert property (p);
  initial begin
    #2 $probe;
    #6 $finish;
  end
endmodule
```

## Observed on origin/main e7f0ba14b

```
type=686 name=ap
637=0 638=0
Unsupported VPI control operation 637.
Unsupported VPI control operation 638.
```

## Why this was not completed in this cycle

The issue is not a bounded one-function fix. It requires a new compiler-emitted
capability bit, a new lowering for top-level single-tick linear implications
that captures pass bits and HDL write revisions before `cbAssertionStart`
reentrancy, new exact-statement VPI routing with class/kind validation, and a
four-verdict callback/action test matrix in both editions. A partial patch would
change an error into an unverified no-op, which the repository rules forbid.

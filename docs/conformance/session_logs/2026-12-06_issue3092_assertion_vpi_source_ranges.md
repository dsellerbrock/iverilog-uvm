# Issue #3092 assertion VPI source ranges

The review used the detached worktree at `ab8fcba08ac9ce61a58017507b28df0e449a423a` and its local patch. The issue's `24ba8ab2dbee91a69a6760bb5862fb8539abb21b` object was unavailable in this checkout. The candidate awaits validation.

IEEE 1800-2017 §37.47 and §39.3.2 and IEEE 1800-2023 §37.49 and §39.3.2 are the cited clauses. The project specifies a one-based inclusive range starting at the label when present and using the parser's logical mapping for expanded input. A null or call action ends at the semicolon. A compound action ends at its final token. The assertion keyword still supplies `vpiLineNo` and the existing `vpiFile` identity. [Owner ruling for #3092](../IEEE_RULINGS.md#ieee-1800-rulings)

Repair pass (attempt 2): the previous candidate also added two entries to
`ivtest/regress-vvp.list`, which this ticket does not allow. Those entries and
their orphaned `ivtest` files were removed; permanent coverage is the
`tests/issue3092_assertion_vpi_source_range_test.{sv,c}` fixture driven by
`tests/vvp_runtime/run_issue3092_assertion_vpi_source_range.sh` from
`.github/ivtest_gate.sh`. The runner's `--expect-undefined` flag inverts the
verdict for the issue reproducer (whose `$metadata` prints raw values), so the
pre-fix baseline can be calibrated with `--repro ... --expect-undefined`. On
the permanent-fixture path the flag keeps the normal verdict: the fixture
prints its own PASS/FAIL lines, so an unpatched build must fail the range
checks (a legitimate red baseline) and a patched build must pass. The flag is
accepted on both paths; it no longer errors out before any verdict is
produced.

Before the patch the registration paths retained the keyword line and discarded the source span. The candidate tracks character columns independently of token ordinals, propagates the location through the assertion productions, and carries it through concurrent, simple immediate, and deferred immediate registrations. It preserves the VPI callback ABI and the ability to read VVP registration records with an absent range. [DD-158](../DISCOVERED_DEBT.md#dd-158--deferred-assertions-with-two-user-call-actions-may-lack-a-vpi-handle) records a separate handle-registration gap found in the deferred task path.

## Deferred verification

Use absolute prefixes from independent, revision-identified installs. `BASE` must be built from clean `ab8fcba0`. `FIX` must contain the reviewed candidate, including the rebuilt VVP target and runtime. Build and install serially with the repository's platform configuration after the current build restriction is lifted. Record the source revisions, `iverilog -V`, `vvp -V`, and executable and target hashes. Use the same Flex and Bison versions for both builds. Compare the conflict summaries in their Bison `-v` reports. The patch edits parser actions and location propagation without changing productions.

From the retry worktree root, set `BASE` and `FIX` to those absolute prefixes. Run these steps in order. Each runner invocation checks `-g2017` and `-g2023` and explicitly loads the built probe with `vvp -M <temporary-directory> -m range`.

```sh
RUN=tests/vvp_runtime/run_issue3092_assertion_vpi_source_range.sh
export IVERILOG="$BASE/bin/iverilog" VVP="$BASE/bin/vvp" IVPI="$BASE/bin/iverilog-vpi"

# Baseline calibration. The original $metadata call reaches all four queries
# and reports them undefined; --expect-undefined turns that into a PASS.
sh "$RUN" --repro repro_bug.sv --expect-undefined

# These are the red checks. Expect exit 1 and diffs in the four range fields.
if sh "$RUN" --repro repro_bug.sv; then exit 1; fi
if sh "$RUN"; then exit 1; fi

export IVERILOG="$FIX/bin/iverilog" VVP="$FIX/bin/vvp" IVPI="$FIX/bin/iverilog-vpi"

# Both checks should pass, including the exact original assertion span.
sh "$RUN" --repro repro_bug.sv
sh "$RUN"

# Use the candidate runtime on bytecode emitted by the original compiler.
# The fixture prints its own verdicts, so this is a red check on the
# original image: expect exit 1 with range mismatches reported.
IMAGE_IVERILOG="$BASE/bin/iverilog" sh "$RUN" --expect-undefined
```

The baseline original should emit `RANGE top.a 686 3 -1 -1 -1 -1`. The candidate original should emit `RANGE top.a 686 3 3 3 3 40`. A compilation error, VPI loading error, missing assertion handle, wrong type, or wrong keyword line fails the corresponding control. The original image keeps its embedded baseline system-module paths during the compatibility check. Use the same host and keep both installs in place for that check.

To exercise malformed bytecode, emit a small candidate image with one immediate and one deferred assertion. Corrupt each prefixed record in isolation and require its load-time diagnostic.

```sh
WORK=$(mktemp -d)
cat >"$WORK/register.sv" <<'EOF'
module top;
  logic x = 1;
  observed: assert #0 (x);
  initial begin
    simple: assert (x);
    #1 $finish(0);
  end
endmodule
EOF
"$IVERILOG" -g2017 -o "$WORK/valid.vvp" "$WORK/register.sv"
"$VVP" -n "$WORK/valid.vvp"
for kind in assert defer; do
  case $kind in
    assert) name=immediate ;;
    defer) name=deferred ;;
  esac
  grep -Fq "%$kind/register \"@" "$WORK/valid.vvp" || exit 1
  sed "s|%$kind/register \"@|%$kind/register \"@0,|" \
    "$WORK/valid.vvp" >"$WORK/$kind.vvp"
  if "$VVP" -n "$WORK/$kind.vvp" >"$WORK/$kind.out" 2>"$WORK/$kind.err"; then
    exit 1
  fi
  grep -Fx "vvp: invalid $name assertion registration." "$WORK/$kind.err" || exit 1
done
```

Run the neighboring tests serially with `FIX` still set. The queue focus checks the parser's ordinal-dependent `$` binding. The deferred VPI tests check identity and callbacks. The final and observed focus lists check action argument handling after the marker layout change.

```sh
(
  cd ivtest
  export PATH="$FIX/bin:$PATH"
  ulimit -t 300
  perl ./vvp_reg.pl regress-ch7-queue-focus-legacy.list
  python3 ./vvp_reg.py regress-ch7-queue-focus-vvp.list
  perl ./vpi_reg.pl regress-issue445-vpi-legacy.list
  python3 ./vvp_reg.py regress-issue445-vpi.list
  perl ./vvp_reg.pl regress-deferred-observed-focus-legacy.list
  python3 ./vvp_reg.py regress-deferred-observed-focus-vvp.list
  python3 ./vvp_reg.py regress-deferred-final-focus-vvp.list
)
```

After the focused checks, the integrated ivtest/VPI/negative gate and required CI platforms remain pending. This retry used source inspection and static checks. There are no new build, simulator, or CI results.

## Follow-up (2026-12-06, repair pass)

Grading confirmed the product fix works (patched repro prints `START=3
COLUMN=3 END=3 ENDCOL=40` under both `-g2017` and `-g2023`) but rejected the
candidate because the `--repro` verdict in
`tests/vvp_runtime/run_issue3092_assertion_vpi_source_range.sh` reported the
`-12345` parse-fallback for every field in the grading environment, in both
the baseline and patched runs. The awk-based report parser was rewritten in
pure POSIX shell (word-splitting `get_val`, `grep -n`/`sed`/`cut` span
computation, `${var:-}` defaults, colon-joined range comparison). Semantics
are unchanged and still strict: handle must resolve, type must be `vpiAssertion`
(686), line must match the source line, and all four coordinates must equal
the source-derived span (or all be `-1` under `--expect-undefined`); a missing
report line or unmappable source span still fails. Shell execution is blocked
in the editing sandbox, so the new verdict was verified by hand-trace against
the recorded baseline (`-1 -1 -1 -1`), patched (`3 3 3 40`), and mutated
(wrong-coordinate) outputs.

## Follow-up (2026-12-07, macro policy review)

The supplied grading output is prior-candidate evidence. It shows the issue
reproducer returning `START=3 COLUMN=3 END=3 ENDCOL=40` in both modes and
497 neighboring cases with zero new failures. The updated candidate awaits
simulation and integrated validation.

IEEE 1800-2017 §§37.47 and 39.3.2 expose the assertion location, and the
repository ruling for #3092 specifies parser positions after macro
expansion. The fixture now checks a shrinking expansion (end column 50,
physical column 54), a growing expansion (64, physical column 50), and an
expansion that introduces a whole assertion and shifts the next assertion's
label. It also checks the mapped `vpiFile` and a label whose range starts on
the line before `vpiLineNo`. [IEEE 1800-2017 assertion model](https://fpga.mit.edu/6205/_static/F25/documentation/1800-2017.pdf#page=1026) · [Owner ruling](../IEEE_RULINGS.md#ieee-1800-rulings)

The deferred task begin marker carries the range and emits registration
through the same VVP target helper as the ordinary deferred path. The end
marker retains its source ID and result. The existing fixture checks the
runtime output of both deferred user-task action arms and one handle per
assertion.

## Follow-up on the reviewed candidate

The assertion object model specifies four coordinates. Section 39.3.2 associates source information with the definition. Section 22.5.1 describes substitution of macro text, and the `line` directive in §22.12 maps filenames and line numbers. These references establish the static properties and preprocessing operations. They do not specify a column mapping from individual expanded characters back to a macro invocation. Icarus uses the owner’s expanded-column convention in both modes. A macro-generated assertion and the following assertion can therefore have columns beyond the physical invocation line. [2017 assertion object model](https://fpga.mit.edu/6205/_static/F25/documentation/1800-2017.pdf#page=1026) · [2017 static source information](https://rfsoc.mit.edu/6S965/_static/F24/documentation/1800-2017.pdf#page=1113) · [2017 macro substitution](https://fpga.mit.edu/6205/_static/F25/documentation/1800-2017.pdf#page=678) · [2017 logical line mapping](https://rfsoc.mit.edu/6S965/_static/F24/documentation/1800-2017.pdf#page=688) · [2023 edition](https://ieeexplore.ieee.org/document/10458102) · [Project ruling](../IEEE_RULINGS.md#ieee-1800-rulings)

The fixture now opens the reported file for an ordinary assertion instantiated twice and checks its spelling and distinct handles. It exercises assume, cover property, cover sequence and expect actions on two clock edges, and checks deferred task callbacks against handles saved before execution. Label positions travel through attributes only on labeled statements.

With the candidate tools selected, run `sh "$RUN" --legacy-compiler "$BASE/bin/iverilog"` for the focused fixture and the independent old-image check. This replaces the earlier negative compatibility command. It requires a positive verdict from three legacy registrations in each language mode, with exact keyword lines, types and four undefined coordinates. The runner prints source/fixture and executable fingerprints. A run without an independent compiler explicitly reports that check as pending.

Bison 3.8.2 generated both parsers with 678 shift/reduce and 1185 reduce/reduce conflicts across 258 states. The conflict counts and suppressed reductions by lookahead matched. Flex generation, native GCC syntax checking of the C probe and POSIX shell syntax checking passed. The WSL build, simulations on this revision, integrated regression and required CI platforms await the harness.

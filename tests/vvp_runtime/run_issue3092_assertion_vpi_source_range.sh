#!/bin/sh
set -eu

script_dir=$(CDPATH= cd "$(dirname "$0")" && pwd)
repo_dir=$(CDPATH= cd "$script_dir/../.." && pwd)
iverilog=${IVERILOG:-$repo_dir/local-install/bin/iverilog}
vvp=${VVP:-$(dirname "$iverilog")/vvp}
ivpi=${IVPI:-$(dirname "$iverilog")/iverilog-vpi}
image_iverilog=${IMAGE_IVERILOG:-$iverilog}
source=$repo_dir/tests/issue3092_assertion_vpi_source_range_test.sv
expect_undefined=no
repro=no
legacy_compiler=${LEGACY_IVERILOG:-}
while [ "$#" -gt 0 ]; do
  case $1 in
    --expect-undefined) expect_undefined=yes ;;
    --legacy-compiler)
      shift
      legacy_compiler=${1:?expected a pre-range compiler path}
      ;;
    --repro)
      shift
      source=${1:?expected the path to the issue reproducer}
      repro=yes
      ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
  shift
done

# --expect-undefined calibrates only the original $metadata reproducer.
# The permanent fixture always requires real ranges.
work_dir=$(mktemp -d "${TMPDIR:-/tmp}/vpi-assertion-range.XXXXXX")
trap 'rm -rf "$work_dir"' EXIT HUP INT TERM

# Identify the tested inputs even when the harness builds a dirty worktree.
python3 - "$repo_dir" "$image_iverilog" "$vvp" "$legacy_compiler" <<'PY'
import hashlib
from pathlib import Path
from shutil import which
import sys

root = Path(sys.argv[1])
inputs = [
    "lexor.lex", "parse.y", "parse_misc.h", "pform.cc", "pform.h",
    "sv_vpi_user.h", "tgt-vvp/vvp_process.c", "vvp/compile.cc",
    "vvp/vpi_priv.h", "vvp/vpi_scope.cc",
    "tests/issue3092_assertion_vpi_source_range_test.c",
    "tests/issue3092_assertion_vpi_source_range_test.sv",
    "tests/vvp_runtime/run_issue3092_assertion_vpi_source_range.sh",
]
digest = hashlib.sha256()
for name in inputs:
    digest.update(name.encode() + b"\0" + hashlib.sha256((root / name).read_bytes()).digest())
print("issue3092 source and fixture sha256", digest.hexdigest())
for program in filter(None, sys.argv[2:]):
    path = Path(which(program) or program).resolve()
    print("issue3092 executable sha256", hashlib.sha256(path.read_bytes()).hexdigest(), path)
PY

cc_bin=${CC:-$(command -v cc)}
cflags=$("$ivpi" --cflags)
ldflags=$("$ivpi" --ldflags)
ldlibs=$("$ivpi" --ldlibs)
# shellcheck disable=SC2086
$cc_bin -std=c11 -Wall -Wextra -Werror $cflags -c \
  "$repo_dir/tests/issue3092_assertion_vpi_source_range_test.c" -o "$work_dir/range.o"
# shellcheck disable=SC2086
$cc_bin $ldflags -o "$work_dir/range.vpi" "$work_dir/range.o" $ldlibs

failed=0
for standard in 2017 2023; do
  image=$work_dir/range-$standard.vvp
  if ! "$image_iverilog" -g"$standard" -s top -o "$image" "$source"; then
    echo "FAIL compiling issue #3092 (-g$standard, $image_iverilog)" >&2
    failed=1
    continue
  fi
  if ! "$vvp" -n -M "$work_dir" -m range "$image" \
      >"$work_dir/stdout" 2>"$work_dir/stderr"; then
    cat "$work_dir/stdout" "$work_dir/stderr" >&2
    echo "FAIL running issue #3092 (-g$standard, $vvp)" >&2
    failed=1
    continue
  fi
  cat "$work_dir/stdout"
  if [ -s "$work_dir/stderr" ]; then
    cat "$work_dir/stderr" >&2
    echo "FAIL issue #3092 (-g$standard): diagnostics on stderr" >&2
    failed=1
    continue
  fi
  if [ "$repro" = yes ]; then
    if ! python3 - "$source" "$work_dir/stdout" "$expect_undefined" <<'PY'
from pathlib import Path
import re
import sys

# The supplied reducer has one labeled assertion with a null action.
lines = Path(sys.argv[1]).read_text(encoding="utf-8").splitlines()
output = Path(sys.argv[2]).read_text(encoding="utf-8").splitlines()
start = next((i for i, line in enumerate(lines) if re.search(r"\bassert\s+(?:final\s+)?property\b", line)), None)
if start is None:
    sys.exit("FAIL issue #3092: assertion missing from reducer")
end = next((i for i in range(start, len(lines)) if ";" in lines[i]), None)
if end is None:
    sys.exit("FAIL issue #3092: assertion terminator missing from reducer")

sl = start + 1
sc = len(lines[start]) - len(lines[start].lstrip()) + 1
el = end + 1
ec = lines[end].index(";") + 1
if sys.argv[3] == "yes":
    sl = sc = el = ec = -1
expected = [f"ASSERT=1 LINE={start + 1} TYPE=686", f"START={sl} COLUMN={sc} END={el} ENDCOL={ec}"]
reports = [line for line in output if line.startswith(("ASSERT=", "START="))]
if reports != expected:
    sys.exit(f"FAIL issue #3092: expected {expected}, got {reports}")
PY
    then
      failed=1
      continue
    fi
    if [ "$expect_undefined" = yes ]; then
      echo "PASS issue #3092 repro baseline (-g$standard, ranges undefined)"
    else
      echo "PASS issue #3092 repro (-g$standard)"
    fi
  else
    if grep -Fxq 'PASS issue3092 assertion VPI source ranges' "$work_dir/stdout" &&
        ! grep -q '^FAIL' "$work_dir/stdout" &&
        [ "$(grep -c '^task pass$' "$work_dir/stdout")" -eq 2 ] &&
        [ "$(grep -c '^task fail$' "$work_dir/stdout")" -eq 1 ] &&
        [ "$(grep -c '^deferred pass$' "$work_dir/stdout")" -eq 1 ] &&
        [ "$(grep -c '^deferred fail$' "$work_dir/stdout")" -eq 1 ] &&
        [ "$(grep -c '^observed yes$' "$work_dir/stdout")" -eq 1 ] &&
        [ "$(grep -c '^observed no$' "$work_dir/stdout")" -eq 1 ] &&
        [ "$(grep -c '^final cover hit$' "$work_dir/stdout")" -eq 1 ] &&
        ! grep -q '^wrong$' "$work_dir/stdout"; then
      echo "PASS issue #3092 (-g$standard)"
      continue
    fi
    echo "FAIL assertion source ranges (-g$standard)" >&2
    failed=1
  fi
done

# New runtime must still load legacy registrations, and reject damaged range
# prefixes at image load time. The source exercises both registration opcodes.
if [ "$repro" = no ]; then
  cat >"$work_dir/image.sv" <<'EOF'
module top;
  initial begin
    assert (1) ;
    assert #0 (1) ;
    #1 $finish;
  end
endmodule
EOF
  if "$iverilog" -g2017 -s top -o "$work_dir/image.vvp" "$work_dir/image.sv"; then
    if grep -q '%assert/register "@' "$work_dir/image.vvp" &&
       grep -q '%defer/register "@' "$work_dir/image.vvp"; then
      sed 's/\(%\(assert\|defer\)\/register "\)@[0-9][0-9]*,[0-9][0-9]*,[0-9][0-9]*,[0-9][0-9]*;/\1/g' \
        "$work_dir/image.vvp" >"$work_dir/legacy.vvp"
      if ! "$vvp" -n "$work_dir/legacy.vvp" >"$work_dir/legacy.out" 2>"$work_dir/legacy.err"; then
        cat "$work_dir/legacy.err" >&2
        echo 'FAIL legacy registration image' >&2
        failed=1
      fi
      for kind in assert defer; do
        case $kind in assert) name=immediate ;; defer) name=deferred ;; esac
        sed "s/%$kind\/register \"@/%$kind\/register \"@0,/" \
          "$work_dir/image.vvp" >"$work_dir/bad.vvp"
        if "$vvp" -n "$work_dir/bad.vvp" >"$work_dir/bad.out" 2>"$work_dir/bad.err" ||
           ! grep -Fq "vvp: invalid $name assertion registration." "$work_dir/bad.err"; then
          echo "FAIL malformed $name registration" >&2
          failed=1
        fi
      done
    else
      echo 'FAIL missing assertion registration records' >&2
      failed=1
    fi
  else
    echo 'FAIL compiling registration image' >&2
    failed=1
  fi
fi

if [ -n "$legacy_compiler" ]; then
  cat >"$work_dir/old-source.sv" <<'EOF'
module top;
  bit clk, x = 1;
`line 20 "issue3092_legacy.sv" 0
  a: assert property (@(posedge clk) x);
  initial begin
    assert (x);
    assert #0 (x);
    #1 $check_issue3092_old_image;
    $finish;
  end
endmodule
EOF
  for standard in 2017 2023; do
    image=$work_dir/from-old-$standard.vvp
    if ! "$legacy_compiler" -g"$standard" -s top -o "$image" "$work_dir/old-source.sv" ||
       ! "$vvp" -n -M "$work_dir" -m range "$image" >"$work_dir/old.out" 2>"$work_dir/old.err" ||
       [ -s "$work_dir/old.err" ] || ! grep -Fxq 'PASS legacy assertion image' "$work_dir/old.out" ||
       grep -q '^FAIL' "$work_dir/old.out"; then
      cat "$work_dir"/old.out "$work_dir"/old.err >&2 || :
      echo "FAIL independent legacy image (-g$standard, $legacy_compiler -> $vvp)" >&2
      failed=1
    else
      echo "PASS independent legacy image (-g$standard, $legacy_compiler -> $vvp)"
    fi
  done
elif [ "$repro" = no ]; then
  echo 'Independent old-image check pending (set LEGACY_IVERILOG or pass --legacy-compiler).'
fi
[ "$failed" -eq 0 ]

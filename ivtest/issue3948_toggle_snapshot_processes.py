"""Exercise toggle coverage snapshots across independent compiler and VVP processes."""

import os
from pathlib import Path
import subprocess
import tempfile


def check_edition(edition, bindir, hdl, work):
    source = work / "design.sv"
    copy_dir = work / "independent"
    copy_dir.mkdir()
    source_copy = copy_dir / source.name
    snapshot = work / "toggles.db"
    top = "issue3948_toggle_snapshot"

    def compile_design(output, *args, root=top, input_file=source):
        subprocess.run(
            [str(bindir / "iverilog"), f"-g{edition}", "-s", root,
             "-o", str(work / output), *args, input_file.name],
            cwd=input_file.parent, check=True, timeout=30,
        )

    def simulate(image, mode=None, path=None, **kwargs):
        target = path if path is not None else snapshot
        args = [str(bindir / "vvp"), image, f"+snapshot={target}"]
        if mode:
            args.append(f"+{mode}")
        result = subprocess.run(
            args, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, timeout=30, **kwargs,
        )
        print(f"{edition} {image} {mode or ''}\n{result.stdout}", end="")
        result.check_returncode()
        if not result.stdout.endswith("PASSED\n"):
            raise RuntimeError("simulation did not reach PASSED")

    source.write_text(hdl, encoding="ascii")
    source_copy.write_text(hdl, encoding="ascii")
    compile_design("save.vvp")
    compile_design("same.vvp", input_file=source_copy)
    compile_design("parameter.vvp", f"-P{top}.CFG=2")
    source.write_text(hdl.replace("#1;", "#2;"), encoding="ascii")
    compile_design("changed.vvp")
    source.unlink()
    source_copy.unlink()

    simulate("save.vvp", "save_only")
    if not snapshot.exists():
        raise RuntimeError("successful save did not create a snapshot")
    original = snapshot.read_bytes()
    corrupt = work / "corrupt.db"
    corrupt.write_bytes(original + b"trailing data")
    simulate("same.vvp", "reject_only", path=corrupt)
    if snapshot.read_bytes() != original:
        raise RuntimeError("rejected corrupt snapshot changed the saved data")
    simulate("same.vvp", "merge_only")
    simulate("parameter.vvp", "reject_only")
    simulate("changed.vvp", "reject_only")

    if os.name == "posix":
        import resource
        import signal

        def fail_snapshot_write():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (1, 1))

        snapshot.write_text("stale snapshot entry", encoding="ascii")
        simulate("save.vvp", "save_error", preexec_fn=fail_snapshot_write)
        if list(work.glob("toggles.db*")):
            raise RuntimeError("failed save left a database entry or temporary file")


if __name__ == "__main__":
    ivtest = Path(__file__).resolve().parent
    bindir = ivtest.parent / "local-install" / "bin"
    hdl = (ivtest / "ivltests" / "issue3948_toggle_snapshot.sv").read_text()
    for edition in (2017, 2023):
        with tempfile.TemporaryDirectory(prefix=f"ivl3948-{edition}-") as directory:
            check_edition(edition, bindir, hdl, Path(directory))

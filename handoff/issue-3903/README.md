# Freebuff handoff: issue #3903

Existing issue: https://github.com/dsellerbrock/iverilog-uvm/issues/3903

A fix for this issue by Luna passed the Linux ivtest gate on ab8fcba0 (commit 76042d24 on inkling day branches) but was never published, and it no longer applies on current main because of later merges. The original patch is attached as a reference: rework it on current main. It builds on #3904 (part 4/5 of #3058); do #3904 first.

Check current main and open PRs before starting. The local loop has handed this issue off; verify any candidate and run the required tests.

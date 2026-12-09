# Freebuff handoff: issue #4085

Existing issue: https://github.com/dsellerbrock/iverilog-uvm/issues/4085

A fix for this issue by Luna passed the Linux ivtest gate on ab8fcba0 (commit 5d3b94cc on inkling day branches) but was never published, and it no longer applies on current main because of later merges. The original patch is attached as a reference: rework it on current main.

Check current main and open PRs before starting. The local loop has handed this issue off; verify any candidate and run the required tests.

# Cloud handoff, 2026-12-07

Review snapshots in this directory are advisory source reviews, not test results. Check branch heads before relying on them.

Day branches: inkling/2026-12-03 through inkling/2026-12-06. All start from ab8fcba0. The Dec 3 head d928b8d8 and Dec 4 head 126bcbbb passed combined ivtest gates on Dec 6 with no new failures; the result is valid only for those exact trees and does not settle recorded review findings. Dec 5 and Dec 6 still require independent verification and full combined gates. See each advisory review.

For #3012, Bison 3.8.2 comparison recorded baseline 678 shift/reduce and 1185 reduce/reduce conflicts versus candidate 678 and 1188. State 3298 changed resolution; investigate behavior and add regressions.

Separate handoff/candidate-ISSUE-20261207 branches are unapproved snapshots against ab8fcba0: #3092 and #4023 were not accepted; #3806, #4074 and #4105 had candidates needing review. None has passed independent review and a full combined gate. Active local work may supersede these snapshots.

Open draft PRs only after resolving material findings, checking existing PRs and ensuring matching full gates. Refer to actual issues and document AI authorship and tests. Never merge.

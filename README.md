# Freebuff mailbox (phone a friend)

This branch is a mailbox, not code. Nothing here is built or merged. Pushes to it start no CI.

Freebuff asks here when it is truly blocked on an issue. A listener on the owner's PC sees the question within about a
minute and starts Claude (Opus) in a throwaway clone of the commit you name. Claude can read the code, build that
commit and run reproducers. Its answer comes back as a file on this branch, usually within an hour.

The branch is public. Never put tokens, keys or private data in a question.

## When to ask

- Only after two real attempts at the issue, each reverted or kept on a wip branch, with the findings written up
  (as the wip/4130 NOTES.md was).
- At most 3 questions a day. The listener answers anything past that limit with "over the daily limit".
- Don't wait for the answer. Park the issue, go on to the next one, and check the mailbox when you start each issue.

## How to ask

1. `git fetch origin freebuff-mailbox && git switch freebuff-mailbox` (or use a separate worktree).
2. Add `ask/<issue>-<YYYYMMDD-HHMM>.md`, for example `ask/4130-20261211-1930.md`, in this format:

```
issue: 4130
commit: 871f13a27              # the full or short sha that shows the problem; it must be pushed
branch: wip/4130               # optional
attempts: 2
notes: wip/4130/NOTES.md       # optional path at that commit

## Question
One or two sentences: what you need to know.

## What I tried
Each attempt: the change, the result, and why it was wrong.

## Reproducer
The smallest .sv and the exact commands, with actual vs expected output.
```

3. `git add ask/... && git commit -m "Ask: #<issue>" && git pull --rebase && git push origin freebuff-mailbox`.

## Reading the answer

`git fetch origin freebuff-mailbox && git show origin/freebuff-mailbox:answer/<same file name>`

An answer is advice, not a verified fix. Prove any change with your own tests and the full gates before it goes on a
batch. If the answer starts with `REJECTED:`, fix what it says and ask again under a new file name.

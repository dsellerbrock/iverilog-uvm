# #4511 parked: the reported run-time x index is not a defect

## Claimed defect

`logic [7:0] v = 8'h34; int j = 1'bx; v[j]` reads 0, and
`logic [1:0][7:0] pk = 16'h1234; int i = 1'bx; pk[i][7:4]` reads 0011.

## Finding on batch head `0b604277e`

`int` is a 2-state type. Assigning `1'bx` to it converts x to 0
(IEEE 1800-2017 6.11.2 / 1800-2023 6.11.2: unknown bits become zeros).
The index is 0, so bit 0 of `v` and element 0 of `pk` are correct.

With a 4-state index the reads are already correct:

    integer j;
    v = 8'h34; pk = 16'h1234; j = 1'bx;
    v[j]        -> x
    pk[j]       -> xxxxxxxx
    pk[j][7:4]  -> xxxx
    pk[j][2]    -> x (one bit, zero-extended in the target)
    bit [1:0][7:0] bk; bk[j][7:4] -> 0000 (2-state conversion)
    j = 0 -> element 0 values; j = 1 -> element 1 values; j = 3 -> xoo
    pk[j][7:4] = 4'hf while j is x leaves pk unchanged

Covered by `-g2012` probes under /tmp during cycle 41 and by the DD-160
entry in docs/conformance/DISCOVERED_DEBT.md.

## Outcome

No source change. #4511 stays open as an invalid report for this
campaign. The next real unledgered defect is DD-161
(`sv_joint_concat_dist_owned_class` fails its joint dist sampling in
both editions).

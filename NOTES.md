# Parked: #3200 sequence and/or/intersect inside concatenation

Blocked: parser represents `and`/`or`/`intersect` as property-level combinators (`sva_seq_comb`, `sva_prop`), while `##` concatenation (`sva_seq_comb_concat`) requires a sequence vector (`sva_seq`) on its RHS. Allowing a parenthesized comb as a concat operand requires either converting a property comb into a sequence vector or a new property-level concat form; both touch the SVA property/sequence core and are beyond a one-cycle fix. Repro: `a ##1 (b and c)` and `(a ##1 (b and c)) ##1 d` fail with syntax error. Constant case? n/a.

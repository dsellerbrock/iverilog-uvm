# #3656: stream unpack with a `with` target re-orders the whole source

Reproduced on current head (output: with h=44 d=33, expected h=22 d=11).

Root cause: in tgt-vvp, the dynamic unpack path with a `with` range consumes/re-orders the entire source before dealing, instead of consuming the needed leading bits first (11.4.14.3). The fixed-target path in elab_expr.cc and tgt-vvp handles leading-bit consumption via `w > total` select; the `with`-range path (ivl_stream$unpack$... with carrier) does not apply the same leading-total selection before flattening. The runtime stream unpack function and tgt-vvp eval_object.c with-carrier handling are deep; not fixed this cycle.

Blocker: requires changes to tgt-vvp stream unpack with-range handling and possibly the runtime flatten. Not attempted beyond reproduction.

// Issue #4638: unformatted unpacked struct/union arguments are a compile-time
// error even when the call cannot execute.
module issue4638_unpacked_display_error;
  typedef struct { int a; } us_t;
  typedef union { int a; } uu_t;
  us_t us;
  uu_t uu;

  initial begin
    if ($time > 1000) $display(us);
    if ($time > 1000) $display(uu);
  end
endmodule

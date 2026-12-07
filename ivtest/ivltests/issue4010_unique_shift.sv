// Issue #4010: unique() and unique_index() with a with-clause key that
// uses a shift must not bound the internal result/key queues by the shift
// amount. Before the fix, %store/qb read the shift count (scratch word 5)
// as the queue maximum size, so only the first key/index survived and vvp
// warned "skipped for already full bounded queue".
//
// The keys are -1, -1, 0, 3 for `item >>> 1' over (-1, -1, 1, 6), so the
// unique indices are 0, 2, 3 in every receiver form.
module issue4010_unique_shift;

  logic signed [3:0] sg[4];
  int da[];
  int q[$];
  int errors = 0;

  task chk_idx(input string what, input int got[$], input int want[$]);
    if (got.size() != want.size()) begin
      $display("FAIL: %s size %0d want %0d (%p)", what,
               got.size(), want.size(), got);
      errors++;
    end else begin
      for (int i = 0; i < want.size(); i++) begin
        if (got[i] !== want[i]) begin
          $display("FAIL: %s [%0d]=%0d want %0d (%p)", what, i,
                   got[i], want[i], got);
          errors++;
          break;
        end
      end
    end
  endtask

  initial begin
    int ix[$];
    logic signed [3:0] uv[$];
    int sh;

    sg[0] = -1; sg[1] = -1; sg[2] = 1; sg[3] = 4'sd6;
    da = new[4];
    da[0] = -1; da[1] = -1; da[2] = 1; da[3] = 6;
    q = '{ -1, -1, 1, 6 };

    // Arithmetic right shift, fixed array, dynamic array and queue.
    ix = sg.unique_index with (item >>> 1);
    chk_idx("fixed >>>", ix, '{0, 2, 3});
    ix = da.unique_index with (item >>> 1);
    chk_idx("darray >>>", ix, '{0, 2, 3});
    ix = q.unique_index with (item >>> 1);
    chk_idx("queue >>>", ix, '{0, 2, 3});

    // Logical right shift of a signed element gives the same keys here.
    ix = sg.unique_index with (item >> 1);
    chk_idx("fixed >>", ix, '{0, 2, 3});
    ix = da.unique_index with (item >> 1);
    chk_idx("darray >>", ix, '{0, 2, 3});

    // Left shift: keys -2, -2, 2, 12.
    ix = sg.unique_index with (item << 1);
    chk_idx("fixed <<", ix, '{0, 2, 3});

    // A non-constant shift count also uses a scratch word for the amount.
    sh = 1;
    ix = sg.unique_index with (item >>> sh);
    chk_idx("fixed >>> sh", ix, '{0, 2, 3});
    ix = da.unique_index with (item >>> sh);
    chk_idx("darray >>> sh", ix, '{0, 2, 3});

    // unique() returns the first element of each key group.
    uv = sg.unique with (item >>> 1);
    if (uv.size() != 3 || $signed(uv[0]) !== -1
        || $signed(uv[1]) !== 1 || $signed(uv[2]) !== 6) begin
      $display("FAIL: unique >>> = %p", uv);
      errors++;
    end

    if (errors == 0)
      $display("PASS");
    else
      $display("FAILED: %0d errors", errors);
  end

endmodule

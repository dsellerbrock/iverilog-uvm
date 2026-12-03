// Regression test for issue #4010: unique_index with a shift in its
// with clause returned one index (spurious bounded-queue warnings).
// The key expression's shift allocated a word that clobbered the
// max-size operand word used by %store/qb/*, so push_back was skipped
// after the first element.
//
// IEEE 1800-2023 7.12.1: unique_index returns the index of the first
// element of each distinct key. Keys for sg = [-1, -1, 1, 6]:
//   item >>> 1  -> 7, 7, 0, 3   -> indices 0, 2, 3
//   item >> 1   -> -1, -1, 0, 3 -> indices 0, 2, 3
//   item + 1    -> 0, 0, 2, 7   -> indices 0, 2, 3
`timescale 1ns/1ps

module top;
  logic signed [3:0] sg[4];
  int ix[$];

  task check_ix(string name, int idx_arr[$]);
    if (idx_arr.size() !== 3)
      $fatal(1, "FAIL: %s: size=%0d expected 3", name, idx_arr.size());
    if (idx_arr[0] !== 0 || idx_arr[1] !== 2 || idx_arr[2] !== 3)
      $fatal(1, "FAIL: %s: got [%0d,%0d,%0d] expected [0,2,3]", name,
             idx_arr[0], idx_arr[1], idx_arr[2]);
  endtask

  initial begin
    sg[0] = -1; sg[1] = -1; sg[2] = 1; sg[3] = 4'sd6;

    ix = sg.unique_index with (item >>> 1);
    check_ix(">>>", ix);

    ix = sg.unique_index with (item >> 1);
    check_ix(">>", ix);

    ix = sg.unique_index with (item + 1);
    check_ix("+1", ix);

    $display("PASS: unique_index with shift in with clause");
    $finish;
  end
endmodule

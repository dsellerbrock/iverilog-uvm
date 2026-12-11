// A queue that is the value of an associative-array element must keep the
// declared signedness of its leaves in %p output (IEEE 1800-2017 21.2.1.7
// and 6.11.3; IEEE 1800-2023 21.2.1.6 and 6.11.3). The associative value
// path used to format object values with the default unsigned flag, so a
// negative int inside the queue printed as its unsigned bit pattern.
//
// The array index signedness is separate: a signed index sorts by its
// signed key, while an unsigned queue leaf with the same bit pattern still
// prints unsigned.

module t;

  typedef int intq_t[$];
  typedef int unsigned uintq_t[$];

  int q_errors = 0;

  task check(input string what, input string got, input string want);
    if (got != want) begin
      q_errors = q_errors + 1;
      $display("FAILED %s: got %s want %s", what, got, want);
    end
  endtask

  initial begin
    intq_t a[bit [31:0]];
    uintq_t s[int];

    // Unsigned index 4294967295, signed int queue value -6.
    a[32'hFFFFFFFF].push_back(-6);
    check("unsigned key, signed queue value",
          $sformatf("%p", a), "'{4294967295:'{-6}}");

    // Signed keys -1 and 3 print in signed order. The queue value is
    // unsigned, so the same bit pattern stays unsigned.
    s[-1].push_back(32'hFFFFFFFA);
    s[3].push_back(7);
    check("signed keys, unsigned queue value",
          $sformatf("%p", s), "'{-1:'{4294967290}, 3:'{7}}");

    if (q_errors != 0)
      $fatal(1, "FAILED: %0d mismatches", q_errors);
    $display("PASSED");
  end

endmodule

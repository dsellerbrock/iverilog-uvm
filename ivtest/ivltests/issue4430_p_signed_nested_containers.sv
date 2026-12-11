// Signed decimal leaves of object-backed queue and dynamic-array elements.
//
// A negative int/byte leaf inside a nested queue or dynamic array must print
// with its declared signedness in %p output (IEEE 1800-2017 21.2.1.7 and
// 6.11.3; IEEE 1800-2023 21.2.1.6 and 6.11.3). An unsigned element with the
// same bit pattern must stay unsigned.

module t;

  typedef int intq_t[$];
  typedef byte byteq_t[$];
  typedef int unsigned uintq_t[$];

  int errors = 0;

  task check(input string what, input string got, input string want);
    if (got != want) begin
      errors = errors + 1;
      $display("FAILED %s: got %s want %s", what, got, want);
    end
  endtask

  initial begin
    intq_t leaf;
    intq_t qq[$];
    int t3[$][$][$];
    int sd[$][];
    int d0[];
    byteq_t bq;
    byteq_t bqq[$];
    uintq_t uq;
    uintq_t uqq[$];

    leaf.push_back(-3);
    qq.push_back(leaf);
    check("queue of int queues", $sformatf("%p", qq), "'{'{-3}}");

    t3.push_back(leaf);
    t3.push_back(leaf);
    check("three-level signed queue", $sformatf("%p", t3),
          "'{'{-3}, '{-3}}");

    d0 = new[1];
    d0[0] = -3;
    sd = new[2];
    sd[0] = d0;
    check("darray of darrays", $sformatf("%p", sd), "'{'{-3}, '{}}");

    bq.push_back(-1);
    bqq.push_back(bq);
    check("queue of byte queues", $sformatf("%p", bqq), "'{'{-1}}");

    uq.push_back(32'hfffffffd);
    check("one-level unsigned leaf", $sformatf("%p", uq), "'{4294967293}");
    uqq.push_back(uq);
    check("nested unsigned leaf", $sformatf("%p", uqq), "'{'{4294967293}}");

    if (errors == 0)
      $display("PASSED");
    else
      $fatal(1, "FAILED with %0d error(s)", errors);
  end

endmodule

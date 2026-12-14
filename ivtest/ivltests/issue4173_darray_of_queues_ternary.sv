// Issue #4173: IEEE 1800-2017/2023 11.4.11 says that under an ambiguous
// condition the two operands are combined element by element, and a
// mismatching element takes the Table 7-1 default for its type. For a
// queue that default is the empty queue. A dynamic array of queues must
// take the same element-wise merge as a queue of queues, not return the
// left operand's unequal element.
//
// A dynamic array of dynamic arrays takes Table 7-1's empty-darray default
// for a mismatching row.

module tb;
  logic cx = 1'bx;
  logic c1 = 1'b1;
  logic c0 = 1'b0;

  int a[][$] = '{'{1}, '{2, 3}};
  int b[][$] = '{'{9}, '{2, 3}};
  int r[][$];

  int aq[$][$] = '{'{1}, '{2, 3}};
  int bq[$][$] = '{'{9}, '{2, 3}};
  int rq[$][$];

  int ad[][] = '{'{1}, '{2, 3}};
  int bd[][] = '{'{9}, '{2, 3}};
  int rd[][];

  int m[][$] = '{'{2, 3}, '{4, 5}};
  int n[][$] = '{'{2, 3}, '{4, 6}};
  int rm[][$];

  int errors = 0;

  function automatic bit queue_is(input int q[$], input int want[$]);
    if (q.size() != want.size())
      return 0;
    foreach (q[i])
      if (q[i] != want[i])
        return 0;
    return 1;
  endfunction

  initial begin
    r = cx ? a : b;
    if (r.size() != 2 || r[0].size() != 0 || !queue_is(r[1], '{2, 3})) begin
      errors += 1;
      $display("FAILED dynamic array of queues: %0d %p", r.size(), r);
    end

    rq = cx ? aq : bq;
    if (rq.size() != 2 || rq[0].size() != 0 || !queue_is(rq[1], '{2, 3})) begin
      errors += 1;
      $display("FAILED queue of queues: %0d %p", rq.size(), rq);
    end

    rd = cx ? ad : bd;
    if (rd.size() != 2 || rd[0].size() != 0
        || rd[1].size() != 2 || rd[1][0] != 2 || rd[1][1] != 3) begin
      errors += 1;
      $display("FAILED dynamic array of dynamic arrays: %0d %p", rd.size(), rd);
    end

    r = c1 ? a : b;
    if (r.size() != 2 || !queue_is(r[0], '{1}) || !queue_is(r[1], '{2, 3})) begin
      errors += 1;
      $display("FAILED true condition: %0d %p", r.size(), r);
    end

    r = c0 ? a : b;
    if (r.size() != 2 || !queue_is(r[0], '{9}) || !queue_is(r[1], '{2, 3})) begin
      errors += 1;
      $display("FAILED false condition: %0d %p", r.size(), r);
    end

    rm = cx ? m : n;
    if (rm.size() != 2 || !queue_is(rm[0], '{2, 3}) || rm[1].size() != 0) begin
      errors += 1;
      $display("FAILED mixed mismatch: %0d %p", rm.size(), rm);
    end

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule

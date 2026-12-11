// Whole-container copy-in of an automatic formal must install the value in
// the called activation's frame (IEEE 1800-2017 13.5.1, 7.10; 2023 13.5.1).
//
// A queue inout formal used to resolve its destination through the read
// path, which %alloc stages on the caller's activation while arguments are
// loaded. The copy-in then mutilated the caller's queue in place, and the
// mutation notify rebound the new frame to that same object, so sibling
// activations shared one queue.

module t;

  int errors = 0;

  function void check(input string what, input string got, input string want);
    if (got != want) begin
      errors = errors + 1;
      $display("FAILED %s: got %s want %s", what, got, want);
    end
  endfunction

  // Original report: inout queue formal of a re-entered automatic function.
  function automatic void head(int n);
    int iq[$];
    if (n > 0) begin
      iq.push_back(n);
      qi(n - 1, iq);
      case (n)
        1: check("head(1)", $sformatf("%p", iq), "'{1, 100}");
        2: check("head(2)", $sformatf("%p", iq), "'{2, 101}");
      endcase
    end
  endfunction

  function automatic void qi(int n, inout int bq[$]);
    head(n);
    bq.push_back(100 + n);
  endfunction

  // Direct recursion: queue formal checked against the int control below.
  function automatic void rq(int n, inout int q[$]);
    int t[$];
    t.push_back(10 * n);
    if (n > 0) rq(n - 1, t);
    case (n)
      0: check("rq(0)", $sformatf("%p|%p", q, t), "'{10}|'{0}");
      1: check("rq(1)", $sformatf("%p|%p", q, t), "'{20}|'{10}");
      2: check("rq(2)", $sformatf("%p|%p", q, t), "'{7}|'{20}");
    endcase
  endfunction

  function automatic void ri(int n, inout int q);
    int t;
    t = 10 * n;
    if (n > 0) ri(n - 1, t);
    case (n)
      0: check("ri(0)", $sformatf("%0d|%0d", q, t), "10|0");
      1: check("ri(1)", $sformatf("%0d|%0d", q, t), "20|10");
      2: check("ri(2)", $sformatf("%0d|%0d", q, t), "7|20");
    endcase
  endfunction

  // Automatic task with an inout queue formal.
  task automatic tq(int n, inout int q[$]);
    int t[$];
    t.push_back(10 * n);
    if (n > 0) tq(n - 1, t);
    case (n)
      0: check("tq(0)", $sformatf("%p|%p", q, t), "'{10}|'{0}");
      1: check("tq(1)", $sformatf("%p|%p", q, t), "'{20}|'{10}");
      2: check("tq(2)", $sformatf("%p|%p", q, t), "'{7}|'{20}");
    endcase
  endtask

  // A bounded queue formal keeps its declared bound across copy-in.
  function automatic void rb(int n, inout int q[$:3]);
    int t[$:3];
    t.push_back(10 * n);
    if (n > 0) rb(n - 1, t);
    case (n)
      0: check("rb(0)", $sformatf("%p|%p", q, t), "'{10}|'{0}");
      1: check("rb(1)", $sformatf("%p|%p", q, t), "'{20}|'{10}");
      2: check("rb(2)", $sformatf("%p|%p", q, t), "'{7}|'{20}");
    endcase
  endfunction

  // Output queue formal: the value reaches the caller only by copy-out.
  function automatic void oq(int n, output int q[$]);
    q = '{n, 100 + n};
    if (n > 0) oq(n - 1, q);
    q.push_back(n);
    case (n)
      0: check("oq(0)", $sformatf("%p", q), "'{0, 100, 0}");
      1: check("oq(1)", $sformatf("%p", q), "'{0, 100, 0, 1}");
      2: check("oq(2)", $sformatf("%p", q), "'{0, 100, 0, 1, 2}");
    endcase
  endfunction

  // Dynamic-array and associative-array formals of the same shape.
  function automatic void rd(int n, inout int q[]);
    int t[];
    t = new[1];
    t[0] = 10 * n;
    if (n > 0) rd(n - 1, t);
    case (n)
      0: check("rd(0)", $sformatf("%p|%p", q, t), "'{10}|'{0}");
      1: check("rd(1)", $sformatf("%p|%p", q, t), "'{20}|'{10}");
      2: check("rd(2)", $sformatf("%p|%p", q, t), "'{7}|'{20}");
    endcase
  endfunction

  function automatic void ra(int n, inout int q[int]);
    int t[int];
    t[0] = 10 * n;
    if (n > 0) ra(n - 1, t);
    case (n)
      0: check("ra(0)", $sformatf("%0d|%0d", q[0], t[0]), "10|0");
      1: check("ra(1)", $sformatf("%0d|%0d", q[0], t[0]), "20|10");
      2: check("ra(2)", $sformatf("%0d|%0d", q[0], t[0]), "7|20");
    endcase
  endfunction

  initial begin
    int q[$];
    int i;
    int d[];
    int a[int];
    int b[$:3];
    int bb[$:3];
    int oqtop[$];

    head(2);

    q = '{7};
    rq(2, q);
    i = 7;
    ri(2, i);

    q = '{7};
    tq(2, q);

    b = '{7};
    rb(2, b);
    // The declared bound must survive the copy-in and the copy-out; compare
    // against a sibling bounded queue that never passed through a formal.
    b = '{1, 2, 3, 4, 5};
    bb = '{1, 2, 3, 4, 5};
    check("bounded bound kept", $sformatf("%0d", b.size() == bb.size()), "1");

    oq(2, oqtop);
    check("oqtop", $sformatf("%p", oqtop), "'{0, 100, 0, 1, 2}");

    d = new[1];
    d[0] = 7;
    rd(2, d);
    a[0] = 7;
    ra(2, a);

    if (errors != 0)
      $fatal(1, "FAILED: %0d mismatches", errors);
    $display("PASSED");
  end

endmodule

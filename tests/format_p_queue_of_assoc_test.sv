// ISSUE #3730: %p of a queue (or dynamic array) whose element is an
// associative array printed 'null' for every element. The renderer reaches a
// container's element layout through the declared layout chain, and a nested
// associative layer carried no index/value metadata, so it could not tell that
// the element was a map and fell back to 'null' (or '<object>' for an indexed
// element). An associative layer nested in a queue/darray chain now records its
// own integral index width and value kind, so %p traverses it
// (IEEE 1800-2023 21.2.1.6).
module format_p_queue_of_assoc_test_top;
  typedef int aa_t[int];
  int qa[$][int];      // queue of int-keyed associative arrays
  aa_t da[];           // dynamic array of int-keyed associative arrays
  int plain[int];      // the associative element type by itself

  int errors = 0;
  task cks(string w, string g, string e);
    if (g != e) begin $display("FAIL: %s got='%s' exp='%s'", w, g, e); errors++; end
  endtask

  initial begin
    plain[1] = 10;
    plain[-2] = 20;

    // A plain associative array still prints as a map.
    cks("plain", $sformatf("%p", plain), "'{-2:20, 1:10}");

    qa.push_back(plain);
    qa.push_back('{3: 30});
    cks("queue", $sformatf("%p", qa), "'{'{-2:20, 1:10}, '{3:30}}");
    cks("queue[0]", $sformatf("%p", qa[0]), "'{-2:20, 1:10}");
    cks("queue[1]", $sformatf("%p", qa[1]), "'{3:30}");

    // A third element with different keys still traverses its own map.
    qa.push_back('{4: 40});
    cks("queue[2]", $sformatf("%p", qa[2]), "'{4:40}");

    da = new[1];
    da[0] = plain;
    cks("darray", $sformatf("%p", da), "'{'{-2:20, 1:10}}");

    if (errors == 0) $display("PASS: format_p queue of associative arrays");
    else $display("FAIL: format_p queue of associative arrays (%0d errors)", errors);
    $finish(0);
  end
endmodule

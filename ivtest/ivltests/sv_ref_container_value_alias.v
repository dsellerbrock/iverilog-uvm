module sv_ref_container_value_alias;
  typedef int Q[$];
  typedef int DA[];
  typedef int A[string];

  class H;
    Q q[$];
    Q p;
    DA d[$];
    DA prop_d;
    A a[$];
    A prop_a;
  endclass

  H h;
  int errors = 0;

  task automatic push_row(ref Q row);
    row.push_back(72);
    if (h.q[0].size() != 2 || h.q[0][1] != 72) begin
      $display("FAIL selected queue value not live inside task");
      errors++;
    end
  endtask

  task automatic both(ref Q row, ref int leaf);
    if (row.size() != 2 || leaf != 10) begin
      $display("FAIL initial row or leaf");
      errors++;
    end
    h.q.delete();
    row.push_front(7);
    if (row.size() != 3 || leaf != 10) begin
      $display("FAIL detached row or leaf after shift: row=%p leaf=%0d",
               row, leaf);
      errors++;
    end
    h.q.push_back('{55});
    row.push_front(6);
    if (row.size() != 4 || leaf != 10) begin
      $display("FAIL new outer affected old row or leaf: row=%p leaf=%0d",
               row, leaf);
      errors++;
    end
    if (h.q.size() != 1 || h.q[0].size() != 1 || h.q[0][0] != 55) begin
      $display("FAIL new outer element changed: %p", h.q);
      errors++;
    end
    leaf = 99;
    if (row[2] != 99 || h.q[0][0] != 55) begin
      $display("FAIL leaf write row=%p outer=%p", row, h.q);
      errors++;
    end
  endtask

  task automatic replace_row(ref Q row, ref int leaf);
    Q src;
    row = '{3, 4};
    if (row.size() != 2 || row[0] != 3 || row[1] != 4) begin
      $display("FAIL queue replacement local %p", row);
      errors++;
    end
    if (h.q[0].size() != 2 || h.q[0][0] != 3 || h.q[0][1] != 4) begin
      $display("FAIL queue replacement actual %p", h.q[0]);
      errors++;
    end
    src = '{5, 6};
    row = src;
    src.push_back(7);
    if (row.size() != 2 || row[0] != 5 || row[1] != 6) begin
      $display("FAIL queue whole store aliased its source %p", row);
      errors++;
    end
    if (h.q[0].size() != 2 || h.q[0][0] != 5 || h.q[0][1] != 6) begin
      $display("FAIL queue copied actual %p", h.q[0]);
      errors++;
    end
    if (leaf != 10) begin
      $display("FAIL old queue leaf not outdated: %0d", leaf);
      errors++;
    end
    leaf = 88;
    if (h.q[0][0] != 5) begin
      $display("FAIL outdated queue leaf wrote replacement %p", h.q[0]);
      errors++;
    end
  endtask

  task automatic new_row(ref DA row, ref int leaf);
    row = new[3];
    row[2] = 42;
    if (row.size() != 3 || row[2] != 42) begin
      $display("FAIL dynamic array new local size=%0d", row.size());
      errors++;
    end
    if (h.d[0].size() != 3 || h.d[0][2] != 42) begin
      $display("FAIL dynamic array new actual size=%0d", h.d[0].size());
      errors++;
    end
    if (leaf != 5) begin
      $display("FAIL dynamic array old leaf not outdated: %0d", leaf);
      errors++;
    end
    leaf = 77;
    if (h.d[0][0] != 0) begin
      $display("FAIL outdated dynamic array leaf wrote replacement");
      errors++;
    end
  endtask

  task automatic copy_da(ref DA row, input DA src);
    row = src;
    src[1] = 99;
    if (row.size() != 2 || row[0] != 1 || row[1] != 2) begin
      $display("FAIL dynamic array whole store aliased its source %p", row);
      errors++;
    end
    if (h.d[1].size() != 2 || h.d[1][1] != 2) begin
      $display("FAIL dynamic array copied actual");
      errors++;
    end
  endtask

  task automatic assoc_row(ref A row);
    if (!row.exists("k") || row["k"] != 8) begin
      $display("FAIL associative row initial %p", row);
      errors++;
    end
    row["n"] = 9;
    if (!h.a[0].exists("n") || h.a[0]["n"] != 9) begin
      $display("FAIL associative selected mutation actual %p", h.a[0]);
      errors++;
    end
    row.delete("k");
    if (h.a[0].exists("k") || h.a[0].num() != 1) begin
      $display("FAIL associative delete actual %p", h.a[0]);
      errors++;
    end
  endtask

  task automatic replace_a(ref A row, ref int leaf);
    row = '{"x": 12};
    if (row.num() != 1 || row["x"] != 12) begin
      $display("FAIL associative replacement local %p", row);
      errors++;
    end
    if (h.a[0].num() != 1 || h.a[0]["x"] != 12) begin
      $display("FAIL associative replacement actual %p", h.a[0]);
      errors++;
    end
    if (leaf != 8) begin
      $display("FAIL old associative leaf not outdated: %0d", leaf);
      errors++;
    end
    leaf = 77;
    if (h.a[0]["x"] != 12) begin
      $display("FAIL outdated associative leaf wrote replacement %p", h.a[0]);
      errors++;
    end
  endtask

  task automatic copy_a(ref A row, input A src);
    row = src;
    src["z"] = 4;
    if (row.num() != 1 || row["y"] != 3) begin
      $display("FAIL associative whole store aliased its source %p", row);
      errors++;
    end
    if (h.a[0].num() != 1 || h.a[0]["y"] != 3) begin
      $display("FAIL associative copied actual %p", h.a[0]);
      errors++;
    end
  endtask

  task automatic inner_q(ref Q row);
    row.push_back(8);
  endtask

  task automatic forward_q(ref Q row);
    inner_q(row);
    if (h.p.size() != 2 || h.p[1] != 8) begin
      $display("FAIL forwarded queue value %p", h.p);
      errors++;
    end
  endtask

  task automatic inner_da(ref DA row);
    row = new[2];
    row[1] = 9;
    if (row.size() != 2 || row[1] != 9) begin
      $display("FAIL forwarded dynamic array local");
      errors++;
    end
  endtask

  task automatic forward_da(ref DA row);
    inner_da(row);
    if (h.prop_d.size() != 2 || h.prop_d[1] != 9) begin
      $display("FAIL forwarded dynamic array actual size=%0d",
               h.prop_d.size());
      errors++;
    end
  endtask

  task automatic replace_prop_a(ref A row);
    row = '{"z": 6};
    if (h.prop_a.num() != 1 || h.prop_a["z"] != 6) begin
      $display("FAIL associative property replacement %p", h.prop_a);
      errors++;
    end
  endtask

  initial begin
    DA tmp_da;
    A tmp_a;

    h = new;
    h.q.push_back('{10});
    push_row(h.q[0]);
    h.q = '{'{10, 72}};
    both(h.q[0], h.q[0][0]);
    if (h.q.size() != 1 || h.q[0][0] != 55) begin
      $display("FAIL final detached queue %p", h.q);
      errors++;
    end

    h.q = '{'{10}};
    replace_row(h.q[0], h.q[0][0]);
    if (h.q[0][0] != 5 || h.q[0][1] != 6) begin
      $display("FAIL final queue replacement %p", h.q);
      errors++;
    end

    tmp_da = new[1];
    h.d.push_back(tmp_da);
    h.d[0][0] = 5;
    new_row(h.d[0], h.d[0][0]);
    if (h.d[0].size() != 3 || h.d[0][2] != 42) begin
      $display("FAIL final dynamic array replacement");
      errors++;
    end
    tmp_da = new[2];
    tmp_da[0] = 1;
    tmp_da[1] = 2;
    h.d.push_back(tmp_da);
    copy_da(h.d[1], tmp_da);
    if (tmp_da[1] != 2) begin
      $display("FAIL dynamic array input source modified");
      errors++;
    end

    h.a.push_back('{"k": 8});
    assoc_row(h.a[0]);
    h.a[0] = '{"k": 8};
    replace_a(h.a[0], h.a[0]["k"]);
    tmp_a = '{"y": 3};
    copy_a(h.a[0], tmp_a);
    if (tmp_a.num() != 1 || tmp_a["y"] != 3) begin
      $display("FAIL associative input source modified %p", tmp_a);
      errors++;
    end

    h.p = '{7};
    forward_q(h.p);
    h.prop_d = new[1];
    h.prop_d[0] = 5;
    forward_da(h.prop_d);
    h.prop_a["k"] = 1;
    replace_prop_a(h.prop_a);

    if (errors == 0)
      $display("PASS");
    else
      $fatal(1, "container value ref errors=%0d", errors);
  end
endmodule

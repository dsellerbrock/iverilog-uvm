// IEEE 1800-2017/2023 7.12.2: fixed-size real and string arrays support
// sort/rsort/reverse/shuffle for static and automatic storage.
module issue4598_fixed_array_real_string_order;
  real r[4];
  string s[3];

  task automatic do_local;
    real ar[4] = '{3.5, -1.0, 2.25, 0.0};
    string ss[3] = '{"pear", "apple", "fig"};
    ar.sort();
    foreach (ar[i]) $display("ar%0d=%0.2f", i, ar[i]);
    ar.rsort();
    foreach (ar[i]) $display("ad%0d=%0.2f", i, ar[i]);
    ar.reverse();
    foreach (ar[i]) $display("av%0d=%0.2f", i, ar[i]);
    ar.shuffle();
    ar.sort();
    foreach (ar[i]) $display("as%0d=%0.2f", i, ar[i]);
    ss.sort();
    foreach (ss[i]) $display("ss%0d=%s", i, ss[i]);
    ss.rsort();
    foreach (ss[i]) $display("sd%0d=%s", i, ss[i]);
    ss.reverse();
    foreach (ss[i]) $display("sv%0d=%s", i, ss[i]);
    ss.shuffle();
    ss.sort();
    foreach (ss[i]) $display("sa%0d=%s", i, ss[i]);
  endtask

  initial begin
    r = '{3.5, -1.0, 2.25, 0.0};
    r.sort();
    foreach (r[i]) $display("r%0d=%0.2f", i, r[i]);
    r.rsort();
    foreach (r[i]) $display("d%0d=%0.2f", i, r[i]);
    r.reverse();
    foreach (r[i]) $display("v%0d=%0.2f", i, r[i]);
    s = '{"pear", "apple", "fig"};
    s.sort();
    foreach (s[i]) $display("s%0d=%s", i, s[i]);
    s.rsort();
    foreach (s[i]) $display("t%0d=%s", i, s[i]);
    s.reverse();
    foreach (s[i]) $display("u%0d=%s", i, s[i]);
    do_local();
  end
endmodule

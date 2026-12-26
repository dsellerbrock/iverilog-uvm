// IEEE 1800-2017/2023 21.2.1.2: non-string formats are not defined for
// a string value. A string variable and a fixed string-array element
// must take the normal incompatible-value warning path for every format.
module issue4635_string_format_getters;
  string s = "abc";
  string sa[2] = '{"ab", "cd"};

  initial begin
    $display("vs=[%s]", s);
    $display("as=[%s]", sa[0]);
    $display("vp=[%p]", s);
    $display("ap=[%p]", sa[1]);
    $display("vh=[%h]", s);
    $display("ah=[%h]", sa[0]);
    $display("vd=[%d]", s);
    $display("ad=[%d]", sa[0]);
    $display("vb=[%b]", s);
    $display("ab=[%b]", sa[0]);
    $display("vo=[%o]", s);
    $display("ao=[%o]", sa[0]);
    $display("vc=[%c]", s);
    $display("ac=[%c]", sa[0]);
    $display("vt=[%t]", s);
    $display("at=[%t]", sa[0]);
    $display("ve=[%e]", s);
    $display("ae=[%e]", sa[0]);
    $display("vf=[%f]", s);
    $display("af=[%f]", sa[0]);
    $display("vg=[%g]", s);
    $display("ag=[%g]", sa[0]);
    $display("vv=[%v]", s);
    $display("av=[%v]", sa[0]);
    $display("vu=[%u]", s);
    $display("au=[%u]", sa[0]);
    $display("vz=[%z]", s);
    $display("az=[%z]", sa[0]);
    $write("[%h]", s);
    $display;
    $write("[%d]", sa[0]);
    $display;
  end
endmodule

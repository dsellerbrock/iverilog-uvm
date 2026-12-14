// IEEE 1800-2017 7.8.4 / 21.2.1.7 (2023 7.8.4 / 21.2.1.6): a signed
// integral associative-array key prints as a signed number in %p, also
// when the map is a struct member, the element of a fixed unpacked array,
// or the value of another associative array.
module issue4514_p_assoc_signed_keys_nested;
  int fa[2][int];
  struct { int im[int]; } st;
  int am[string][int];

  task automatic check(input string got, input string want);
    if (got != want)
      $fatal(1, "expected %s, got %s", want, got);
  endtask

  initial begin
    fa[0][-1] = 7;
    st.im[-1] = 11;
    am["k"][-1] = 9;

    check($sformatf("%p", fa[0]), "'{-1:7}");
    check($sformatf("%p", st), "'{im:'{-1:11}}");
    check($sformatf("%p", am), "'{k:'{-1:9}}");
    $display("PASSED");
  end
endmodule

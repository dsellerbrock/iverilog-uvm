// IEEE 1800-2017 21.2.1.7 / 1800-2023 21.2.1.6: %p of an unpacked struct
// prints each container member as its own assignment pattern instead of a
// placeholder. A map, an integral-keyed map signed key, a queue and a
// dynamic array member are covered, plus a member printed on its own.
module issue4513_struct_container_p;
  struct {
    int n;
    int m[string];
    int im[int];
    int q[$];
    int d[];
  } st;

  initial begin
    st.n = 9;
    st.m["z"] = 8;
    st.im[7] = 11;
    st.q.push_back(1);
    st.q.push_back(2);
    st.d = new[2];
    st.d[0] = 3;
    st.d[1] = 4;
    $display("st=%p", st);
    $display("m=%p", st.m);
    $display("q=%p", st.q);
  end
endmodule

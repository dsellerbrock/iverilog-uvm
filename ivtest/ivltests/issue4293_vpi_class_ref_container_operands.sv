// IEEE 1800-2017/2023 assignment operands through class/struct properties,
// ref formals and dynamic, queue and associative array elements.
class Inner;
  int v;
endclass

class Holder;
  Inner in;
  int f[4];
endclass

typedef struct { int y; } Pair;

module top;
  Holder o, o2;
  Pair pair, pair2;
  int darr[];
  int q[$];
  int aa[string];
  int idx;
  string key;
  int src;
  int a, b;

  task run;
    begin
      o.in.v = src;
      src = o.in.v;
      o.f[idx] = src;
      src = o.f[idx];
      darr[idx] = src;
      src = darr[idx];
      q[idx] = src;
      src = q[idx];
      aa[key] = src;
      src = aa[key];
      pair.y = src;
      src = pair.y;
    end
  endtask

  task automatic run_ref(ref int r, input int val, input int stage);
    r = val;
    src = r;
    $issue4293_check(stage);
  endtask

  initial begin
    o = new; o.in = new;
    o2 = new; o2.in = new;
    o.in.v = 8'h11;
    o2.in.v = 8'h22;
    o.f[0] = 8'h31; o.f[1] = 8'h32;
    o2.f[0] = 8'h41; o2.f[1] = 8'h42; o2.f[2] = 8'h43;
    darr = new[3];
    darr[0] = 8'h51; darr[1] = 8'h52; darr[2] = 8'h53;
    q.push_back(8'h61); q.push_back(8'h62); q.push_back(8'h63);
    aa["a"] = 8'h71; aa["b"] = 8'h72; aa["c"] = 8'h73;
    pair.y = 8'h81;
    pair2.y = 8'h82;
    idx = 1;
    key = "a";
    src = 8'h99;
    run;
    $issue4293_check(1);

    // Change the receiver, property index, container index, key and struct
    // value without running the assignments again. The source relations
    // must follow the new targets.
    o = o2;
    idx = 2;
    key = "b";
    pair = pair2;
    src = 8'hAA;
    $issue4293_check(2);

    a = 0;
    b = 0;
    src = 0;
    run_ref(a, 32'h1111, 3);
    run_ref(b, 32'h2222, 4);

    $issue4293_finish;
    $finish(0);
  end
endmodule

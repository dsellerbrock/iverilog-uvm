// IEEE 1800-2017/2023 7.5.1/7.8.7: a fixed unpacked array of queues or
// associative arrays starts with empty containers. The first element write
// must retain the lazily created container and its new entry.
class C;
  int fa[2][string];
  int fm[2][int];
  int fq[2][$];
endclass

module issue4616_fixed_container_lazy_init;
  int fa[2][string];
  int fm[2][int];
  int fq[2][$];
  C c;

  initial begin
    fa[0]["a"] = 1;
    fm[0][7] = 3;
    fq[0].push_back(4);
    c = new;
    c.fa[0]["b"] = 5;
    c.fm[0][8] = 6;
    c.fq[0].push_back(7);
    $display("FA=%p FM=%p FQ=%p", fa, fm, fq);
    $display("CA=%p CF=%p CQ=%p", c.fa, c.fm, c.fq);
    $display("N=%0d %0d %0d %0d %0d %0d",
             fa[0].num(), fm[0].num(), fq[0].size(),
             c.fa[0].num(), c.fm[0].num(), c.fq[0].size());
    $display("DONE");
  end
endmodule

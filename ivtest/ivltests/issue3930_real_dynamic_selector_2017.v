class real_container_2017;
  real ra[];
  real q[$];
endclass

module test;
  real_container_2017 a;
  initial begin
    a = new;
    if (!a.randomize(ra)) $fatal(1, "failed");
    if (!a.randomize(q) with { 1; }) $fatal(1, "failed");
  end
endmodule

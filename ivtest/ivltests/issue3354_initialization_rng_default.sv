// IEEE 1800-2017/2023 18.14.1: each module instance has an initialization
// RNG seeded with the default seed. Corresponding static processes in two
// instances of the same module must draw the same values, while successive
// static processes in one instance draw successive values from its RNG.
class issue3354_item;
  rand bit [31:0] value;
endclass

module issue3354_leaf;
  int unsigned init_value = $urandom;
  issue3354_item obj = new;
  int unsigned first, second, obj_value;
  int unsigned gen_value[0:1];

  initial begin
    first = $urandom;
    if (!obj.randomize())
      $fatal(1, "randomize failed");
    obj_value = obj.value;
  end

  initial second = $urandom;

  genvar g;
  generate
    for (g = 0; g < 2; g = g + 1) begin : G
      initial gen_value[g] = $urandom;
    end
  endgenerate
endmodule

module issue3354_initialization_rng_default;
  issue3354_leaf i1();
  issue3354_leaf i2();

  initial begin
    #1;
    if (i1.init_value !== i2.init_value
        || i1.first !== i2.first
        || i1.second !== i2.second
        || i1.obj_value !== i2.obj_value
        || i1.gen_value[0] !== i2.gen_value[0]
        || i1.gen_value[1] !== i2.gen_value[1])
      $fatal(1, "instance initialization RNG differs i1=(%0d,%0d,%0d,%08x,%0d,%0d) i2=(%0d,%0d,%0d,%08x,%0d,%0d)",
             i1.init_value, i1.first, i1.second, i1.obj_value,
             i1.gen_value[0], i1.gen_value[1],
             i2.init_value, i2.first, i2.second, i2.obj_value,
             i2.gen_value[0], i2.gen_value[1]);
    if (i1.first == i1.second || i1.gen_value[0] == i1.gen_value[1])
      $fatal(1, "initialization RNG did not advance within an instance");
    $display("PASSED");
    $finish;
  end
endmodule

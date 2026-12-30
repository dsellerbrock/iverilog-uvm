class real_queue_unique_2017;
  rand real q[$];
  constraint distinct { unique {q}; }
endclass

module issue4034_active_real_unique_2017;
  real_queue_unique_2017 c;
  initial begin
    c = new;
    if (c.randomize())
      $fatal(1, "IEEE 1800-2017 accepted real active uniqueness");
  end
endmodule

class real_state_unique_2017_fail;
  real q[$];
  real d[];
  real s;
  constraint u { unique {q, d, s}; }
endclass
module issue4033_unique_real_state_2017_fail;
  real_state_unique_2017_fail c;
endmodule

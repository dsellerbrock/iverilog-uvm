// Issue #3573: typedef names and aliases on variable typespecs, including
// typedefs of dynamic arrays, queues, and associative arrays.
module issue3573_typedef_typespec;
  time t2; int i2; real r2;
  typedef int myint; typedef myint myint2;
  myint a; myint2 b;
  typedef time my_time; my_time t;
  typedef logic [7:0] byte_t; byte_t bt;

  typedef struct packed { logic [7:0] a; bit b; } ps_t;
  typedef int int_da_t[];
  typedef int_da_t int_da2_t;
  typedef int int_q_t[$];
  typedef int_q_t int_q2_t;
  typedef int int_aa_t[string];
  typedef int_aa_t int_aa2_t;
  typedef ps_t ps_da_t[];
  int_da_t tda;
  int_da2_t tda2;
  int_q_t tq;
  int_q2_t tq2;
  int_aa_t taa;
  int_aa2_t taa2;
  ps_da_t tpsda;

  initial begin
    t2=0; i2=0; r2=0; a=0; b=0; t=0; bt=0;
    tda = new[1]; tda[0] = 1;
    tda2 = new[1]; tda2[0] = 2;
    tq.push_back(3); tq2.push_back(4);
    taa["k"] = 5; taa2["k"] = 6;
    tpsda = new[1]; tpsda[0] = '0;
    #1 $probe3573;
    #1;
    $display("SV PASS");
    $finish(0);
  end
endmodule

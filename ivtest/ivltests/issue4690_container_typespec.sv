// Issue #4690: dynamic-array, queue, and associative-array variables expose
// their declared array typespec through vpiTypespec (IEEE 1800-2017/2023
// 37.25).
module issue4690_container_typespec;
  typedef struct packed { logic [7:0] a; bit b; } ps_t;
  typedef enum logic [1:0] { E0, E1, E2, E3 } e_t;

  int da[];
  int q[$];
  int aa[string];
  int aaw[*];
  int aai[int];
  ps_t pda[];
  ps_t pqa[$];
  ps_t paa[string];
  e_t eda[];
  e_t eq[$];
  string sda[];
  string sq[$];
  real rda[];
  real rq[$];
  int qq[$][$];

  initial begin
    da = new[1];
    da[0] = 1;
    q.push_back(2);
    aa["k"] = 3;
    aaw["w"] = 4;
    aai[2] = 5;
    pda = new[1];
    pda[0] = '0;
    pqa.push_back('0);
    paa["k"] = '0;
    eda = new[1];
    eda[0] = E1;
    eq.push_back(E2);
    sda = new[1];
    sda[0] = "x";
    sq.push_back("y");
    rda = new[1];
    rda[0] = 1.5;
    rq.push_back(2.5);
    qq.push_back(q);
    #1 $probe4690;
    #1;
    $display("SV PASS");
    $finish(0);
  end
endmodule

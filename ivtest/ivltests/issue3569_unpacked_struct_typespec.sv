// Issue #3569: unpacked struct and tagged-union variables expose non-null
// aggregate typespecs with vpiTypespecMember children (IEEE 1800-2023 37.25).
module issue3569_unpacked_struct_typespec;
  typedef struct packed { logic [1:0] a; bit b; } ps_t;
  typedef struct { ps_t in; logic [3:0] c; } unest_t;
  typedef union tagged { int i; bit [3:0] j; } tu_t;
  ps_t p;
  unest_t un;
  tu_t tu;
  initial begin
    p = '0;
    un.in = 3'b101;
    un.c = 4'h9;
    tu = tagged i 1;
    $probe3569;
    $finish;
  end
endmodule

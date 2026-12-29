// IEEE 1800-2017/2023 37.17, 37.23, 37.25: object-backed unpacked struct
// and tagged-union variables expose complete declared typespecs, including
// nested packed structs, integer atoms versus same-width vectors, void union
// alternatives, typedef aliases, and member random qualifiers.
module issue4035_object_struct_typespec;
  typedef struct packed {
    logic [31:0] l;
    int i;
    logic [1:0] a;
    bit b;
  } ps_t;
  typedef ps_t ps_alias_t;
  typedef struct {
    ps_alias_t in;
    logic [3:0] c;
    logic [31:0] plain;
    rand int ri;
    randc bit [3:0] rci;
  } un_t;
  typedef union tagged {
    void none;
    int i;
    bit [3:0] j;
    logic [31:0] l;
  } tu_t;

  ps_t pk;
  ps_alias_t pa;
  un_t un;
  tu_t tu;

  initial begin
    pk = '0;
    pa = '0;
    un.in = '0;
    un.c = 4'h9;
    un.plain = 32'd5;
    un.ri = 7;
    un.rci = 4'h3;
    tu = tagged i 5;
    $probe4035;
    tu = tagged j 4'ha;
    $probe4035;
    $display("SV PASS");
    $finish;
  end
endmodule

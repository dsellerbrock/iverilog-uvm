// IEEE 1800-2017/2023 37.23, 37.25: array-valued members of an
// object-backed unpacked struct expose their own declared array typespecs.
module issue4051_array_member_typespec;
  typedef struct packed { logic [1:0] a; bit b; } leaf_t;
  typedef leaf_t leaf_arr_t [1:0][3:2];
  typedef leaf_arr_t leaf_arr_alias_t;
  typedef leaf_t [1:0] leaf_parr_t;
  typedef leaf_parr_t leaf_parr_alias_t;
  typedef struct {
    leaf_arr_alias_t fm;
    leaf_parr_alias_t pm;
    int da[];
    bit [3:0] q[$];
    int aw[*];
    string sk[int];
  } agg_t;

  agg_t s;

  initial begin
    s.fm[1][3] = 3'b101;
    s.pm[1] = 3'b010;
    s.da = new[2];
    s.da[0] = 11;
    s.da[1] = 22;
    s.q = {4'h1, 4'h2, 4'h3};
    s.aw[7] = 9;
    s.sk[5] = "hello";
    $probe4051;
    s.da = new[4];
    s.da[3] = 44;
    s.q.push_back(4'h4);
    s.aw[8] = 10;
    s.sk.delete();
    s.sk[6] = "world";
    $probe4051;
    $display("SV PASS");
    $finish;
  end
endmodule

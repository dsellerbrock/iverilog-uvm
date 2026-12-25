// Issue #4640: %p of wide values must not overflow a fixed-size buffer, and
// associative-array defaults must keep sign, enum names and declaration
// metadata while runtime fixed-array fallbacks are not printed as defaults.
typedef enum {A, B} e_t;
typedef struct packed { logic [3:0] hi; logic [1:0] lo; } ps_t;

class issue4640_holder;
  int aneg[int];
  int anegs[string];
  e_t ae[int];
  e_t aes[string];
  ps_t ap[int];
  ps_t aps[string];
  real ar[int];
  real ars[string];
  logic [1023:0] aw[int];
  logic [1023:0] aws[string];
  int aq[int][$];
  int aqs[string][$];
  int afs[string][2];
  int afi[int][2];
  logic [1023:0] cq[$];
  logic [1023:0] cd[];
  logic [1023:0] ca[int];
endclass

module issue4640_assoc_default_wide_p;
  int aneg[int];
  int anegs[string];
  e_t ae[int];
  e_t aes[string];
  ps_t ap[int];
  ps_t aps[string];
  real ar[int];
  real ars[string];
  logic [1023:0] aw[int];
  logic [1023:0] aws[string];
  int aq[int][$];
  int aqs[string][$];
  int afs[string][2];
  int afi[int][2];
  int afd[int][2];
  logic [1023:0] q[$];
  logic [1023:0] d[];
  logic [1023:0] aa[int];
  int no_def[int];
  int no_def_s[string];
  int one_def[int];
  int one_def_s[string];

  initial begin
    automatic issue4640_holder h = new;

    aneg = '{default:-7};
    anegs = '{default:-7};
    ae = '{1:B, default:B};
    aes = '{"k":B, default:B};
    ap = '{default:'{hi:4'hA, lo:2'b01}};
    aps = '{default:'{hi:4'hA, lo:2'b01}};
    ar = '{default:1.5};
    ars = '{default:1.5};
    aw = '{default:{1024{1'b1}}};
    aws = '{default:{1024{1'b1}}};
    aq = '{default:'{1, 2, 3}};
    aqs = '{default:'{1, 2, 3}};
    afd = '{default:'{3, 4}};
    $display("M_NEG_INT %p", aneg);
    $display("M_NEG_STR %p", anegs);
    $display("M_ENUM_INT %p", ae);
    $display("M_ENUM_STR %p", aes);
    $display("M_PACK_INT %p", ap);
    $display("M_PACK_STR %p", aps);
    $display("M_REAL_INT %p", ar);
    $display("M_REAL_STR %p", ars);
    $display("M_WIDE_INT %p", aw);
    $display("M_WIDE_STR %p", aws);
    $display("M_NEST_INT %p", aq);
    $display("M_NEST_STR %p", aqs);
    $display("M_FIXDEF %p", afd);
    $display("M_FIX_EMPTY_STR %p", afs);
    $display("M_FIX_EMPTY_INT %p", afi);
    afs["k"] = '{7, 8};
    afi[3] = '{5, 6};
    $display("M_FIX_ONE_STR %p", afs);
    $display("M_FIX_ONE_INT %p", afi);
    $display("M_EMPTY %p %p", no_def, no_def_s);
    one_def[2] = 5;
    one_def_s["k"] = 6;
    $display("M_ONE %p %p", one_def, one_def_s);

    q.push_back({1024{1'b1}});
    q.push_back(1024'd1);
    d = new[2];
    d[0] = {1024{1'b1}};
    d[1] = 1024'd2;
    aa[3] = {1024{1'b1}};
    $display("M_WQ %p", q);
    $display("M_WD %p", d);
    $display("M_WA %p", aa);

    h.aneg = '{default:-7};
    h.anegs = '{default:-7};
    h.ae = '{1:B, default:B};
    h.aes = '{"k":B, default:B};
    h.ap = '{default:'{hi:4'hA, lo:2'b01}};
    h.aps = '{default:'{hi:4'hA, lo:2'b01}};
    h.ar = '{default:1.5};
    h.ars = '{default:1.5};
    h.aw = '{default:{1024{1'b1}}};
    h.aws = '{default:{1024{1'b1}}};
    h.aq = '{default:'{1, 2, 3}};
    h.aqs = '{default:'{1, 2, 3}};
    $display("C_NEG_INT %p", h.aneg);
    $display("C_NEG_STR %p", h.anegs);
    $display("C_ENUM_INT %p", h.ae);
    $display("C_ENUM_STR %p", h.aes);
    $display("C_PACK_INT %p", h.ap);
    $display("C_PACK_STR %p", h.aps);
    $display("C_REAL_INT %p", h.ar);
    $display("C_REAL_STR %p", h.ars);
    $display("C_WIDE_INT %p", h.aw);
    $display("C_WIDE_STR %p", h.aws);
    $display("C_NEST_INT %p", h.aq);
    $display("C_NEST_STR %p", h.aqs);
    $display("C_FIX_EMPTY_STR %p", h.afs);
    $display("C_FIX_EMPTY_INT %p", h.afi);
    h.afs["k"] = '{7, 8};
    h.afi[3] = '{5, 6};
    $display("C_FIX_ONE_STR %p", h.afs);
    $display("C_FIX_ONE_INT %p", h.afi);

    h.cq.push_back({1024{1'b1}});
    h.cq.push_back(1024'd1);
    h.cd = new[2];
    h.cd[0] = {1024{1'b1}};
    h.cd[1] = 1024'd2;
    h.ca[3] = {1024{1'b1}};
    $display("C_WQ %p", h.cq);
    $display("C_WD %p", h.cd);
    $display("C_WA %p", h.ca);
    $display("DONE");
  end
endmodule

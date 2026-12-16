// IEEE 1800-2017/2023 6.22.2, 7.6, 7.9.11, 10.9.1: transactional
// replacement of associative maps whose values are one-dimensional fixed
// rows of real and string, from dynamic-array sources of the same scalar.
typedef real rrow_t[2:1];
typedef string srow_t[2:1];
typedef real rsrc_t[];
typedef string ssrc_t[];

class holder4372;
  rrow_t rm[int];
  srow_t sm[int];
endclass

module issue4372_fixed_row;
  rrow_t rm[int];
  srow_t sm[int];
  holder4372 c, d;
  rrow_t rf;
  srow_t sf;
  rsrc_t rgood, rbad, rlong;
  ssrc_t sgood, sbad, slong;
  int rcalls, scalls, fails;

  function automatic rsrc_t get_rgood(); rcalls++; return rgood; endfunction
  function automatic rsrc_t get_rbad(); rcalls++; return rbad; endfunction
  function automatic ssrc_t get_sgood(); scalls++; return sgood; endfunction
  function automatic ssrc_t get_sbad(); scalls++; return sbad; endfunction

  task automatic check(input string what, input int ok);
    if (!ok) begin
      fails++;
      $display("FAIL: %s", what);
    end
  endtask

  initial begin
    c = new; d = new;
    rgood = new[2]; rgood[0]=1.5; rgood[1]=2.5;
    rbad = new[1]; rbad[0]=9.0;
    rlong = new[3]; rlong[0]=1.1; rlong[1]=2.2; rlong[2]=3.3;
    sgood = new[2]; sgood[0]="ab"; sgood[1]="cd";
    sbad = new[1]; sbad[0]="zz";
    slong = new[3]; slong[0]="u"; slong[1]="v"; slong[2]="w";
    rf[2]=3.5; rf[1]=4.5;
    sf[2]="ef"; sf[1]="gh";

    // Direct destination (module signal), keyed item + default item.
    rm = '{7:get_rgood(), default:rgood};
    sm = '{7:get_sgood(), default:sgood};
    check("real keyed store", rcalls==1 && rm.num()==1 && rm.exists(7)
          && rm[7][2]==1.5 && rm[7][1]==2.5);
    check("real default value", rm[5][2]==1.5 && rm[5][1]==2.5);
    check("string keyed store", scalls==1 && sm.num()==1 && sm.exists(7)
          && sm[7][2]=="ab" && sm[7][1]=="cd");
    check("string default value", sm[5][2]=="ab" && sm[5][1]=="cd");

    // Isolation: mutating the source must not change stored rows.
    rgood[0]=77.0; sgood[0]="ZZ";
    check("real source isolation", rm[7][2]==1.5 && rm[5][2]==1.5);
    check("string source isolation", sm[7][2]=="ab" && sm[5][2]=="ab");
    rgood[0]=1.5; sgood[0]="ab";

    // Fixed-row keyed item into a selected class destination.
    c.rm = '{9:rf, default:rgood};
    c.sm = '{9:sf, default:sgood};
    check("class real keyed", c.rm[9][2]==3.5 && c.rm[9][1]==4.5
          && c.rm[8][2]==1.5 && c.rm[8][1]==2.5);
    check("class string keyed", c.sm[9][2]=="ef" && c.sm[9][1]=="gh"
          && c.sm[8][2]=="ab" && c.sm[8][1]=="cd");
    // Untouched class instance keeps its empty map.
    check("class isolation", d.rm.num()==0 && d.sm.num()==0);

    // Default-only pattern into a direct class destination.
    d.rm = '{default:rgood};
    d.sm = '{default:sgood};
    check("class default real", d.rm.num()==0 && d.rm[3][2]==1.5
          && d.rm[3][1]==2.5);
    check("class default string", d.sm.num()==0 && d.sm[3][2]=="ab"
          && d.sm[3][1]=="cd");

    // Mismatching keyed item: transaction discards the whole replacement;
    // the runtime error is pinned by the test gold.
    rcalls=0; scalls=0;
    rm = '{8:rgood, 4:get_rbad()};
    check("real short mismatch keeps old keys", rcalls==1
          && rm.num()==1 && rm.exists(7) && !rm.exists(4) && !rm.exists(8)
          && rm[7][2]==1.5 && rm[5][2]==1.5);
    scalls=0;
    sm = '{8:sgood, 4:get_sbad()};
    check("string short mismatch keeps old keys", scalls==1
          && sm.num()==1 && sm.exists(7) && !sm.exists(4) && !sm.exists(8)
          && sm[7][2]=="ab" && sm[5][2]=="ab");

    // Mismatching default (over-long source): same transactional outcome.
    rcalls=0;
    rm = '{9:rf, default:rlong};
    check("real long default mismatch", rcalls==0
          && rm.exists(7) && !rm.exists(9)
          && rm[7][2]==1.5 && rm[7][1]==2.5
          && rm[5][2]==1.5 && rm[5][1]==2.5);
    scalls=0;
    sm = '{9:sf, default:slong};
    check("string long default mismatch", scalls==0
          && sm.exists(7) && !sm.exists(9)
          && sm[7][2]=="ab" && sm[7][1]=="cd"
          && sm[5][2]=="ab" && sm[5][1]=="cd");

    // Mismatching keyed item into a selected class destination: the whole
    // replacement is transactional, so old keys, values and default stay.
    rcalls=0; scalls=0;
    c.rm = '{8:rgood, 4:get_rbad()};
    check("class real short mismatch", rcalls==1
          && c.rm.num()==1 && c.rm.exists(9) && !c.rm.exists(8)
          && !c.rm.exists(4)
          && c.rm[9][2]==3.5 && c.rm[9][1]==4.5
          && c.rm[8][2]==1.5 && c.rm[8][1]==2.5);
    scalls=0;
    c.sm = '{8:sgood, 4:get_sbad()};
    check("class string short mismatch", scalls==1
          && c.sm.num()==1 && c.sm.exists(9) && !c.sm.exists(8)
          && !c.sm.exists(4)
          && c.sm[9][2]=="ef" && c.sm[9][1]=="gh"
          && c.sm[8][2]=="ab" && c.sm[8][1]=="cd");

    // Over-long default into a direct class destination: likewise intact.
    rcalls=0;
    d.rm = '{default:rlong};
    check("class real long mismatch", rcalls==0
          && d.rm.num()==0
          && d.rm[3][2]==1.5 && d.rm[3][1]==2.5);
    scalls=0;
    d.sm = '{default:slong};
    check("class string long mismatch", scalls==0
          && d.sm.num()==0
          && d.sm[3][2]=="ab" && d.sm[3][1]=="cd");

    if (fails) begin
      $display("FAIL: %0d checks failed", fails);
      $fatal(1, "checks failed");
    end else
      $display("PASS");
  end
endmodule

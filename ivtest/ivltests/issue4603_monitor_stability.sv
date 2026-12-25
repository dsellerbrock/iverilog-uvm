// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its argument list only
// when an argument changes value. Queues, dynamic arrays, class handles and
// fixed arrays of real, string and class type must compare old and new values.
module issue4603_monitor_stability;
  class C;
    int x;
    function new(int v); x = v; endfunction
  endclass
  C c = null;
  C c1 = new(1);
  C c2 = new(2);
  int q[$] = '{1};
  int d[] = '{1, 2};
  real ra[2] = '{1.0, 0.0};
  string sa[2] = '{"a", ""};
  C ca[2] = '{c1, null};

  initial begin
    $monitor("m q=%p d=%p c=%p ra=%p sa=%p ca=%p", q, d, c, ra, sa, ca);
    #1 q[0] = 1;      // same value, quiet
    #1 q[0] = 5;      // queue element change
    #1 d[0] = 1;      // same value, quiet
    #1 d[0] = 4;      // dynamic-array element change
    #1 c = null;      // same null handle, quiet
    #1 c = c1;        // handle change
    #1 c.x = 7;       // same handle: printed contents change, no reprint
    #1 c = c1;        // same handle, quiet
    #1 c = c2;        // handle change
    #1 c = null;      // handle change
    #1 ra[0] = 1.0;   // same value, quiet
    #1 ra[0] = 2.5;   // real element change
    #1 sa[0] = "a";   // same value, quiet
    #1 sa[0] = "b";   // string element change
    #1 ca[0] = c1;    // same handle, quiet
    #1 ca[0] = c2;    // class array element change
    #1 ca[1] = null;  // same null handle, quiet
    #1 ca[1] = c1;    // class array element change
    #1;
  end
endmodule

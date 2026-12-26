// IEEE 1800-2017/2023 21.2.3 and 21.3.1: only one $monitor is active, and
// closing an $fmonitor file cancels its callbacks, including callbacks on
// members reached through a virtual interface.
interface issue4600_iface;
  int a;
  real r;
  string s;
  int arr[2];
endinterface

module issue4600_virtual_interface_monitor_cancel;
  virtual issue4600_iface v;
  issue4600_iface u();
  int x = 0;
  int fd;
  string line;
  int n;

  initial begin
    u.a = 1; u.r = 1.5; u.s = "aa"; u.arr[0] = 4; u.arr[1] = 5;
    v = u;
    $monitor("m a=%0d r=%g s=%s arr=%0d", v.a, v.r, v.s, v.arr[0]);
    #1 $monitor("m x=%0d", x);
    #1 begin u.a = 2; u.r = 2.5; u.s = "bb"; u.arr[0] = 6; end
    #1 $monitoroff;
    fd = $fopen("issue4600_fmonitor.txt", "w");
    $fmonitor(fd, "f a=%0d r=%g s=%s arr=%0d", v.a, v.r, v.s, v.arr[0]);
    #1 $fclose(fd);
    #1 begin u.a = 3; u.r = 3.5; u.s = "cc"; u.arr[0] = 7; end
    #1 fd = $fopen("issue4600_fmonitor.txt", "r");
    n = $fgets(line, fd);
    $display("line=<%0s> n=%0d", line, n);
    n = $fgets(line, fd);
    $display("extra=%0d", n);
    $fclose(fd);
  end
endmodule

// IEEE 1800-2017/2023 21.2.3 and 21.3.1: only one $monitor is active, and
// closing an $fmonitor file cancels its callbacks, including callbacks on
// members reached through a virtual interface.
interface issue4600_iface;
  int a;
endinterface

module issue4600_virtual_interface_monitor_cancel;
  virtual issue4600_iface v;
  issue4600_iface u();
  int x = 0;
  int fd;
  string line;
  int n;

  initial begin
    u.a = 1;
    v = u;
    $monitor("m a=%0d", v.a);
    #1 $monitor("m x=%0d", x);
    #1 u.a = 2;
    #1 $monitoroff;
    fd = $fopen("issue4600_fmonitor.txt", "w");
    $fmonitor(fd, "f a=%0d", v.a);
    #1 $fclose(fd);
    #1 u.a = 3;
    #1 fd = $fopen("issue4600_fmonitor.txt", "r");
    n = $fgets(line, fd);
    $display("line=<%0s> n=%0d", line, n);
    n = $fgets(line, fd);
    $display("extra=%0d", n);
    $fclose(fd);
  end
endmodule

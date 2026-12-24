// IEEE 1800-2017/2023 21.2.3: constant elements of local dynamic arrays and
// queues are valid $monitor arguments and re-display only when a monitored
// element changes.
module issue4596_local_container_element_monitor;
  initial begin
    int da[];
    int q[$];
    string sd[];
    da = new[2];
    sd = new[2];
    da[0] = 1;
    da[1] = 2;
    q = {10, 20};
    sd[0] = "aa";
    sd[1] = "bb";
    $monitor("da=%0d q=%0d sd=%s", da[0], q[0], sd[0]);
    #1 da[1] = 3;   // unmonitored element, no change
    #1 da[0] = 4;
    #1 da[0] = 4;   // same value, no change
    #1 q[0] = 30;
    #1 sd[0] = "cc";
    #1 sd[1] = "dd"; // unmonitored element, no change
  end
endmodule

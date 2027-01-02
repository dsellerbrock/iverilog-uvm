// IEEE 1800-2017/2023 7.12.2: keyed array ordering must preserve the
// integral with-expression width and signedness.
module issue4673_keyed_order_key_width;
  longint sa[4] = '{64'd5000000000, 64'd2, 64'd7000000000, 64'd3};
  longint neg[4] = '{-5, 3, -10, 7};
  logic [31:0] ua[4] = '{32'hffff_fffe, 32'd2, 32'h8000_0000, 32'd3};
  logic [127:0] wa[3] = '{128'h1_0000_0000_0000_0000_0001, 128'h2,
                          128'h1_0000_0000_0000_0000_0000};
  longint sq[$] = '{64'd5000000000, 64'd2, 64'd7000000000, 64'd3};
  longint sd[] = '{64'd5000000000, 64'd2, 64'd7000000000, 64'd3};
  logic [31:0] uq[$] = '{32'hffff_fffe, 32'd2, 32'h8000_0000, 32'd3};
  longint uniq_a[4] = '{64'h1_0000_0001, 64'h2_0000_0001,
                        64'h1_0000_0001, 64'h3};
  longint uniq_q[$] = '{64'h1_0000_0001, 64'h2_0000_0001,
                        64'h1_0000_0001, 64'h3};
  longint result[$];

  initial begin
    sa.sort with (item);
    $display("sa=%p", sa);
    sa.rsort with (item);
    $display("sa_r=%p", sa);
    neg.sort with (item);
    $display("neg=%p", neg);
    ua.sort with (item);
    $display("ua=%p", ua);
    wa.sort with (item);
    $display("wa=%p", wa);
    sq.sort with (item);
    $display("sq=%p", sq);
    sd.sort with (item);
    $display("sd=%p", sd);
    uq.rsort with (item);
    $display("uq_r=%p", uq);
    result = uniq_a.unique with (item);
    $display("uniq_a=%p", result);
    result = uniq_q.unique with (item);
    $display("uniq_q=%p", result);
  end
endmodule

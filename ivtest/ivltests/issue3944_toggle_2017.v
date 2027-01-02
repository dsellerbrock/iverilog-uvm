`line 1 "issue3944_toggle.sv" 0

module issue3944_toggle_array;
  logic [1:0] data [0:1];
endmodule

module issue3944_toggle_port(input wire [1:0] p [0:1]);
endmodule

module issue3944_toggle_net(input logic [1:0] drive);
  wire [1:0] word [0:1];
  issue3944_toggle_port u0(word);
  issue3944_toggle_port u1(word);
  assign word[0] = drive;
endmodule

`define CTL(op, scope, target) $coverage_control(op, `SV_COV_TOGGLE, scope, target)
`define MAX(scope, target) $coverage_get_max(`SV_COV_TOGGLE, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_TOGGLE, scope, target)
`define M `SV_COV_MODULE
`define H `SV_COV_HIER
`define EXPECT(expr, wanted, label) \
  if ((expr) !== (wanted)) $fatal(1, "%s: expected %0d", label, wanted);

module issue3944_toggle;
  logic [1:0] drive = 0;
  issue3944_toggle_array arr();
  issue3944_toggle_net net(drive);

  initial begin
    `EXPECT(`CTL(`SV_COV_CHECK, `M, arr), `SV_COV_OK, "array CHECK")
    `EXPECT(`MAX(`M, arr), 4, "array max")
    arr.data[0] = 2'b00;
    arr.data[0] = 2'b01;
    arr.data[1] = 2'b00;
    arr.data[1] = 2'b10;
    #1;
    `EXPECT(`HITS(`M, arr), 2, "one toggle in each word")

    `EXPECT(`CTL(`SV_COV_CHECK, `M, net), `SV_COV_OK, "net CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, net.u0), `SV_COV_OK, "port u0 CHECK")
    `EXPECT(`CTL(`SV_COV_CHECK, `M, net.u1), `SV_COV_OK, "port u1 CHECK")
    `EXPECT(`MAX(`M, net), 6, "net module max")
    `EXPECT(`MAX(`H, net), 14, "net hierarchy max")
    `EXPECT(`MAX(`M, net.u0), 4, "port u0 max")
    `EXPECT(`MAX(`M, net.u1), 4, "port u1 max")

    `EXPECT(`CTL(`SV_COV_RESET, `M, net), `SV_COV_OK, "reset net")
    `EXPECT(`CTL(`SV_COV_RESET, `M, net.u0), `SV_COV_OK, "reset u0")
    `EXPECT(`CTL(`SV_COV_RESET, `M, net.u1), `SV_COV_OK, "reset u1")
    drive = 2'b01;
    #1;
    `EXPECT(`HITS(`M, net), 0, "first write samples one value per bit")
    drive[1] = 1'b1;
    #1;
    `EXPECT(net.word[0], 2'b11, "partial word update reaches the net word")
    `EXPECT(`HITS(`M, net), 2, "net word and driver hit")
    `EXPECT(`HITS(`M, net.u0), 1, "port u0 sees the word update")
    `EXPECT(`HITS(`M, net.u1), 1, "port u1 sees the word update")

    `EXPECT(`CTL(`SV_COV_RESET, `M, net), `SV_COV_OK, "reset net for force")
    `EXPECT(`CTL(`SV_COV_RESET, `M, net.u0), `SV_COV_OK, "reset u0 for force")
    `EXPECT(`CTL(`SV_COV_RESET, `M, net.u1), `SV_COV_OK, "reset u1 for force")
    drive = 2'b00;
    #1;
    force net.word[0][0] = 1'b0;
    #1;
    drive = 2'b01;
    #1;
    `EXPECT(net.word[0], 2'b00, "forced lane hides the drive")
    `EXPECT(`HITS(`M, net), 1, "only the driver toggle is counted while hidden")
    `EXPECT(`HITS(`M, net.u0), 0, "port u0 hides the drive")
    `EXPECT(`HITS(`M, net.u1), 0, "port u1 hides the drive")
    release net.word[0][0];
    #1;
    `EXPECT(net.word[0], 2'b01, "partial release exposes the drive")
    `EXPECT(`HITS(`M, net), 2, "released net word toggle is counted")
    `EXPECT(`HITS(`M, net.u0), 1, "port u0 sees the released toggle")
    `EXPECT(`HITS(`M, net.u1), 1, "port u1 sees the released toggle")

    $display("PASSED");
  end
endmodule

`undef CTL
`undef MAX
`undef HITS
`undef M
`undef H
`undef EXPECT

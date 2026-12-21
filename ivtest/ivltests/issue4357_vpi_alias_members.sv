module top;
  reg [1:0] drive;
  reg [3:0] drive4;

  typedef struct packed { logic [1:0][5:2] f; logic g; } record_t;
  wire record_t record;
  wire [1:0] member_rhs;
  alias record.f[1][3:2] = member_rhs;
  assign member_rhs = drive;

  typedef struct packed { logic [1:0] \field. ; logic g; } odd_t;
  wire odd_t odd;
  wire [1:0] odd_rhs;
  alias odd.\field.  = odd_rhs;
  assign odd_rhs = drive;

  typedef union packed { logic [3:0] u; logic [1:0][1:0] n; } union_t;
  wire union_t uni;
  wire [3:0] union_rhs;
  alias uni.u = union_rhs;
  assign union_rhs = drive4;

  typedef struct { logic [1:0] f; logic g; } rec_t;
  wire rec_t rec;
  wire [1:0] unpacked_rhs;
  alias rec.f = unpacked_rhs;
  assign unpacked_rhs = drive;

  wire rec_t rec_sel;
  wire [1:0] unpacked_select_rhs;
  alias rec_sel.f[1:0] = unpacked_select_rhs;
  assign unpacked_select_rhs = drive;

  task check_connectivity;
    if (record.f[1][3:2] !== drive || odd.\field.  !== drive ||
        uni.u !== drive4 || rec.f !== drive || rec_sel.f !== drive)
      $fatal(1, "alias member connectivity");
  endtask

  initial begin
    drive = 2'b10;
    drive4 = 4'b1010;
    #1;
    check_connectivity;
    $inspect_alias(1'b0);
    drive = 2'b01;
    drive4 = 4'b0101;
    #1;
    check_connectivity;
    $inspect_alias(1'b1);
  end
endmodule

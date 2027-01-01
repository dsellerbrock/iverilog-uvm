// IEEE 1800-2017/2023 10.6.2: force/release of a fixed-array member element
// of an unpacked struct variable is a singular variable target.
typedef struct {
  logic [7:0] words [0:1];
  real scales [0:1];
} issue4679_struct_t;

module issue4679_unpacked_struct_array_force;
  issue4679_struct_t u;
  logic [7:0] source;
  real rsource;
  int index;

  initial begin
    u.words[0] = 8'h11;
    u.words[1] = 8'h22;
    source = 8'ha5;

    force u.words[0] = source;
    #1 if (u.words[0] !== 8'ha5 || u.words[1] !== 8'h22)
      $fatal(1, "initial force %h %h", u.words[0], u.words[1]);
    source = 8'h3c;
    #1 if (u.words[0] !== 8'h3c || u.words[1] !== 8'h22)
      $fatal(1, "live source %h %h", u.words[0], u.words[1]);

    u.words[0] = 8'h00;
    u.words[1] = 8'h77;
    #1 if (u.words[0] !== 8'h3c || u.words[1] !== 8'h77)
      $fatal(1, "isolated force %h %h", u.words[0], u.words[1]);

    release u.words[0];
    #1 if (u.words[0] !== 8'h3c)
      $fatal(1, "release value %h", u.words[0]);
    u.words[0] = 8'h55;
    #1 if (u.words[0] !== 8'h55)
      $fatal(1, "post release write %h", u.words[0]);
    source = 8'h99;
    #1 if (u.words[0] !== 8'h55)
      $fatal(1, "detached source %h", u.words[0]);

    force u.words[1] = 8'haa;
    #1 if (u.words[0] !== 8'h55 || u.words[1] !== 8'haa)
      $fatal(1, "constant force %h %h", u.words[0], u.words[1]);
    u.words[1] = 8'h44;
    #1 if (u.words[1] !== 8'haa)
      $fatal(1, "constant force write %h", u.words[1]);
    release u.words[1];
    u.words[1] = 8'h66;
    #1 if (u.words[1] !== 8'h66)
      $fatal(1, "constant release %h", u.words[1]);

    index = 0;
    u.scales[0] = 1.5;
    u.scales[1] = 2.5;
    rsource = 3.25;
    force u.scales[index] = rsource;
    #1 if (u.scales[0] != 3.25 || u.scales[1] != 2.5)
      $fatal(1, "real force %0.2f %0.2f", u.scales[0], u.scales[1]);
    rsource = 4.75;
    #1 if (u.scales[0] != 4.75 || u.scales[1] != 2.5)
      $fatal(1, "real source %0.2f %0.2f", u.scales[0], u.scales[1]);
    u.scales[1] = 5.5;
    #1 if (u.scales[1] != 5.5)
      $fatal(1, "real isolated write %0.2f", u.scales[1]);
    release u.scales[index];
    u.scales[0] = 6.25;
    #1 if (u.scales[0] != 6.25)
      $fatal(1, "real release %0.2f", u.scales[0]);

    $display("PASSED");
  end
endmodule

/* Dimensionless interconnect declarations expose the connected net typespec
   through their own VPI handle (IEEE 1800-2023 37.24 detail 1, 23.3.3.7.1;
   #4018, part 3 of #3566). */

typedef logic signed [6:3] signed_asc_t;

module concrete(output wire signed_asc_t signed_asc,
                output wire scalar_out,
                output wire real real_out);
  assign signed_asc = 4'b1010;
  assign scalar_out = 1'b1;
  assign real_out = 1.25;
endmodule

module generic(input interconnect p);
endmodule

module top;
  interconnect scalar_ic, vec_ic, real_ic;
  concrete src(.signed_asc(vec_ic), .scalar_out(scalar_ic),
               .real_out(real_ic));
  generic gs(.p(scalar_ic));
  generic gv(.p(vec_ic));
  generic gr(.p(real_ic));

  initial begin
    #1 $probe4018;
  end
endmodule

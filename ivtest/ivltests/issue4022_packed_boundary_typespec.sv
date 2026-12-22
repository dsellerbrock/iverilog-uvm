/* Packed-array and packed-struct typespec boundaries reached through a
   fixed unpacked-array typedef (IEEE 1800-2017 37.23; 1800-2023 37.25
   detail 8). */

module issue4022_packed_boundary_typespec;
  typedef struct packed { int i1; bit bvec; } [1:3] parrtype;
  typedef parrtype [2:1] parrtype2;
  typedef parrtype2 unparrtype [6:4];
  unparrtype arr [3:0];

  initial begin
    arr[2][5][2][1] = 33'h123456781;
    arr[0][6][1][3] = 33'h0abcdef01;
    #1 $probe4022;
    $display("%h %h", arr[2][5][2][1], arr[0][6][1][3]);
  end
endmodule

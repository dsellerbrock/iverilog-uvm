// Associative array methods on unpacked-struct elements.
typedef struct { int a; } s_t;

module sv_assoc_struct_elem;
  s_t arr[int];
  int hits[$];

  initial begin
    arr[1].a = 5;
    arr[2].a = 7;
    arr[3].a = 5;

    hits = arr.find_index with (item.a == 5);
    if (hits.size() != 2 || hits[0] != 1 || hits[1] != 3)
      $fatal(1, "find_index on struct elements");

    if (arr.find with (item.a == 7).size() != 1)
      $fatal(1, "find on struct elements");

    if (arr.unique with (item.a).size() != 2)
      $fatal(1, "unique on struct elements");

    if (arr.unique_index with (item.a).size() != 2)
      $fatal(1, "unique_index on struct elements");

    $display("ASSOC_STRUCT_ELEM_PASS");
  end
endmodule

module sv_ref_container_value_type_fail;
  class holder;
    int rows[$][$];
    int maps[string][$];
  endclass

  holder h;

  task automatic take_darray(ref int row[]);
  endtask

  task automatic take_int_key(ref int map[int]);
  endtask

  initial begin
    h = new;
    h.rows.push_back('{1});
    take_darray(h.rows[0]);
    take_int_key(h.maps["missing"]);
  end
endmodule

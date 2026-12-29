module sv_ref_container_value_key_fail;
  class holder;
    int maps[$][string];
  endclass

  holder h;

  task automatic take_int_key(ref int map[int]);
  endtask

  initial begin
    h = new;
    h.maps.push_back('{"r": 1});
    take_int_key(h.maps[0]);
  end
endmodule

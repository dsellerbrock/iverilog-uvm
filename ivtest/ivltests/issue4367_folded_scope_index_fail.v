// IEEE 1800-2017/2023 23.6: an instance-array select in a hierarchical
// name is a constant expression. A run-time variable is not constant even
// when the whole expression folds to a constant value.
interface folded_scope_index_if;
endinterface

module issue4367_folded_scope_index_fail;
  folded_scope_index_if buses[0:1]();
  virtual folded_scope_index_if selected;
  int index = 1;

  initial begin
    selected = buses[index * 0];
    selected = buses[0 ? index : 1];
  end
endmodule

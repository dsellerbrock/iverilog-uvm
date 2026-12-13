// IEEE 1800-2017/2023 23.6 and 25.9: an instance-array select in a
// hierarchical name must be a constant expression. A runtime-selected
// interface instance used as a virtual-interface value is the
// -gcommercial-unsafe extension, so strict modes must reject every form at
// its own index site. Each statement keeps one site so a rejection in one
// form cannot hide an accepted site in another.
interface runtime_index_if;
endinterface

module sv_vif_instance_runtime_index_bad;
  runtime_index_if buses[0:2]();
  virtual runtime_index_if selected;
  int index;

  task automatic take(virtual runtime_index_if v);
  endtask

  initial begin
    selected = buses[index];
    take(buses[index]);
    if (selected == buses[index]) $display("equal");
    if (buses[index] != selected) $display("differ");
  end
endmodule

// IEEE 1800-2017/2023 18.14.1: source static procedures draw from the
// initialization RNG of the instance that owns them. Generated helper
// processes in nested scopes must not advance that stream.
module issue3855_worker #(parameter int EXTRA = 0);
  int unsigned pair[0:1];
  int unsigned comb_value;
  if (EXTRA) begin : generated_helper
    int constant_only = 7;
  end
  initial begin
    pair[0] = $urandom;
    pair[1] = $urandom;
  end
  always_comb comb_value = $urandom;
endmodule

interface issue3855_ifc #(parameter int EXTRA = 0);
  int unsigned pair[0:1];
  if (EXTRA) begin : generated_helper
    int constant_only = 9;
  end
  initial begin
    pair[0] = $urandom;
    pair[1] = $urandom;
  end
endinterface

program issue3855_prog #(parameter int EXTRA = 0);
  int unsigned pair[0:1];
  if (EXTRA) begin : generated_helper
    int constant_only = 11;
  end
  initial begin
    #1;
    pair[0] = $urandom;
    pair[1] = $urandom;
    if (EXTRA == 0) begin
      issue3855_source_static_process_seed.prog_pair[0] = pair[0];
      issue3855_source_static_process_seed.prog_pair[1] = pair[1];
    end else begin
      issue3855_source_static_process_seed.prog_pair[2] = pair[0];
      issue3855_source_static_process_seed.prog_pair[3] = pair[1];
    end
    #100;
  end
endprogram

module issue3855_source_static_process_seed;
  int unsigned prog_pair[0:3];
  issue3855_worker #(.EXTRA(0)) worker_left();
  issue3855_worker #(.EXTRA(1)) worker_right();
  issue3855_ifc #(.EXTRA(0)) ifc_left();
  issue3855_ifc #(.EXTRA(1)) ifc_right();
  issue3855_prog #(.EXTRA(0)) prog_left();
  issue3855_prog #(.EXTRA(1)) prog_right();

  initial begin
    #5;
    if (worker_left.pair[0] !== worker_right.pair[0]
        || worker_left.pair[1] !== worker_right.pair[1])
      $fatal(1, "module source RNG differs: left=%08x,%08x right=%08x,%08x",
             worker_left.pair[0], worker_left.pair[1],
             worker_right.pair[0], worker_right.pair[1]);
    if (worker_left.comb_value !== worker_right.comb_value)
      $fatal(1, "always_comb source RNG differs: left=%08x right=%08x",
             worker_left.comb_value, worker_right.comb_value);
    if (ifc_left.pair[0] !== ifc_right.pair[0]
        || ifc_left.pair[1] !== ifc_right.pair[1])
      $fatal(1, "interface source RNG differs: left=%08x,%08x right=%08x,%08x",
             ifc_left.pair[0], ifc_left.pair[1],
             ifc_right.pair[0], ifc_right.pair[1]);
    if (prog_pair[0] !== prog_pair[2] || prog_pair[1] !== prog_pair[3])
      $fatal(1, "program source RNG differs: left=%08x,%08x right=%08x,%08x",
             prog_pair[0], prog_pair[1], prog_pair[2], prog_pair[3]);
    if (worker_left.pair[0] === worker_left.pair[1]
        || ifc_left.pair[0] === ifc_left.pair[1]
        || prog_pair[0] === prog_pair[1])
      $fatal(1, "source RNG did not advance within an instance");
    $display("PASSED");
    $finish(0);
  end
endmodule

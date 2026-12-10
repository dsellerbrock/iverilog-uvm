// Exercise the real UVM DPI provider without requiring the UVM package.
// Compile with -g2012 and load the matching uvm_dpi library with vvp -d.
module top;
  typedef logic [1023:0] hdl_t;
  import "DPI-C" context function int uvm_hdl_read(string path, output hdl_t value);
  import "DPI-C" context function int uvm_hdl_deposit(string path, hdl_t value);
  import "DPI-C" context function int uvm_hdl_check_path(string path);

  logic [7:0] one [-1:0];
  logic [7:0] two [2:5];
  logic [15:0] packed_value;
  hdl_t value;
  integer errors = 0;
  integer result;

  task automatic reject_index(input string path);
    hdl_t data;
    begin
      data = '0;
      if (uvm_hdl_check_path(path) != 0) begin
        $display("FAIL check_path accepted %s", path); errors = errors + 1;
      end
      if (uvm_hdl_read(path, data) != 0) begin
        $display("FAIL read accepted %s", path); errors = errors + 1;
        $fflush();
      end
      if (uvm_hdl_deposit(path, 1024'ha5) != 0) begin
        $display("FAIL deposit accepted %s", path); errors = errors + 1;
      end
    end
  endtask

  initial begin
    one[-1] = 8'h30; one[0] = 8'h31;
    two[2] = 8'h42; two[3] = 8'h43; two[4] = 8'h44; two[5] = 8'h45;
    packed_value = 16'ha5c3;
    #1;
    reject_index("top.one[1]");
    reject_index("top.one[-2]");
    reject_index("top.two[1]");
    reject_index("top.two[6]");
    if (one[-1] !== 8'h30 || one[0] !== 8'h31 ||
        two[2] !== 8'h42 || two[3] !== 8'h43 ||
        two[4] !== 8'h44 || two[5] !== 8'h45) begin
      $display("FAIL out-of-range deposit changed an array word"); errors = errors + 1;
    end
    value = '0;
    result = uvm_hdl_read("top.one[-1]", value);
    if (result != 1 || value[7:0] !== 8'h30) begin
      $display("FAIL in-range read result=%0d value=%h", result, value[7:0]); errors = errors + 1;
    end
    result = uvm_hdl_deposit("top.one[0]", 1024'h5a);
    if (result != 1 || one[0] !== 8'h5a) begin
      $display("FAIL in-range deposit result=%0d value=%h", result, one[0]); errors = errors + 1;
    end
    value = '0;
    result = uvm_hdl_read("top.packed_value[7:4]", value);
    if (result != 1 || value[3:0] !== 4'hc) begin
      $display("FAIL packed-select read result=%0d value=%h", result, value[3:0]); errors = errors + 1;
    end
    value = '0;
    result = uvm_hdl_read("top.one[-1][7:4]", value);
    if (result != 1 || value[3:0] !== 4'h3) begin
      $display("FAIL array-word packed-select read result=%0d value=%h", result, value[3:0]); errors = errors + 1;
    end
    if (errors == 0) $display("PASS uvm_hdl_oob_uarray_index_test");
    else $display("FAIL uvm_hdl_oob_uarray_index_test (%0d)", errors);
    $finish;
  end
endmodule

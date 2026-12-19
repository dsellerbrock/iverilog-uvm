int unit_value = 41;
let UnitLet() = unit_value;

package package_lets;
  let package_plus(x) = x + 1;
  int package_value = 7;
  let read_unit = unit_value;
  let default_unit(x = unit_value) = x;
  let qualified = $unit::UnitLet();
  let same_name_formal(unit_value) = unit_value;
  let identity(x) = x;
  let package_control = package_plus(package_value);
endpackage

package provider;
  let imported_let(x) = x + 1;
endpackage

package consumer;
  import provider::imported_let;
  let from_import(x) = imported_let(x);
endpackage

package call_unit_let;
  function automatic int call_unit();
    return $unit::UnitLet();
  endfunction
endpackage

module test;
  int unit_value = 99;
  initial begin
    if (package_lets::read_unit !== 41)
      $fatal(1, "package let body did not read unit value: %0d",
             package_lets::read_unit);
    if (package_lets::default_unit() !== 41)
      $fatal(1, "package let default did not read unit value: %0d",
             package_lets::default_unit());
    if (package_lets::qualified !== 41)
      $fatal(1, "qualified unit let expansion failed: %0d",
             package_lets::qualified);
    if (package_lets::identity(unit_value) !== 99)
      $fatal(1, "caller actual did not keep caller scope: %0d",
             package_lets::identity(unit_value));
    if (package_lets::same_name_formal(unit_value) !== 99)
      $fatal(1, "same-name formal did not keep caller value: %0d",
             package_lets::same_name_formal(unit_value));
    if (package_lets::package_control !== 8)
      $fatal(1, "package reference control failed: %0d",
             package_lets::package_control);
    if (consumer::from_import(4) !== 5)
      $fatal(1, "imported package let control failed: %0d",
             consumer::from_import(4));
    if (call_unit_let::call_unit() !== 41)
      $fatal(1, "package function $unit::let expansion failed: %0d",
             call_unit_let::call_unit());
    $display("PASSED");
  end
endmodule

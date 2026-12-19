int P = 1;
int clk = 0;

checker UnitChecker;
  int state;
endchecker

package p;
  checker PackageChecker;
    UnitChecker u();
  endchecker

  property UnusedQ;
    $unit::P;
  endproperty

  property BareR;
    @(posedge clk) P;
  endproperty

  sequence BareS;
    P;
  endsequence

  property FormalP(logic P, logic clk);
    @(posedge clk) P;
  endproperty
endpackage

package owned;
  int P = 0;
  int clk = 0;

  property NamedProperty;
    @(posedge clk) P;
  endproperty

  property UsesNamedProperty;
    NamedProperty;
  endproperty

  sequence S;
    P;
  endsequence

  checker OwnedLocal;
    int state;
  endchecker

  checker OwnedCheck;
    OwnedLocal l();
  endchecker
endpackage

package shadow;
  checker ShadowCheck;
    checker UnitChecker;
      int state;
    endchecker
    UnitChecker l();
  endchecker
endpackage

module test;
  p::PackageChecker pc();
  owned::OwnedCheck oc();
  shadow::ShadowCheck sc();
  initial begin
    $display("PASSED");
  end
endmodule

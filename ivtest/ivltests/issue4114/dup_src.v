// Issue #4114 (part 1/4 of #3421): the same interface declared twice in
// one library must keep the settled duplicate-definition error (IEEE
// 1800 25.3/33.3.1); the second spelling lexes as TYPE_IDENTIFIER.
interface bus;
  logic [7:0] w;
endinterface

interface bus;
  logic [15:0] w;
endinterface

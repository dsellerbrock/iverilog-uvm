// IEEE 1800-2023 37.79: the LHS of a force with a concatenation target
// is a vpiOperation/vpiConcatOp with the source operand order, exposed
// through both the statement node and the force statement record.
module top;
    wire [7:0] a;
    wire [7:0] b;
    wire [7:0] c;
    wire [7:0] d;
    wire [7:0] e;
    wire [7:0] x;

    initial begin
	force {a[2], b[5:4]} = 3'b10x;
	$probe(1);
	release {a[2], b[5:4]};
	force {a, {c, d}} = 24'b10011000_01100011_10010101;
	$probe(2);
	release {a, {c, d}};
	force {e} = 1'b1;
	$probe(3);
	release {e};
	force x = 1'b1;
	$probe(4);
	release x;
	$finish;
    end
endmodule

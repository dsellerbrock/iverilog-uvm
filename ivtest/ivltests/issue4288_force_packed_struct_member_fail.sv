// Issue #4288: IEEE 1800-2023 10.6.2 says the left side of a force or
// release shall not be a bit-select or part-select of a variable. A member
// of a packed structure is part of the variable's packed value, even when
// the member itself has no further index. This must be rejected whether the
// structure is a plain variable, an element of an unpacked array, or a
// nested member, and for release as well as force.

typedef struct packed { logic read_lock, write_lock; } access_t;
typedef struct packed { logic [1:0] t; access_t inner; } nested_t;
typedef struct packed { logic [1:0] m; } vec_member_t;

module issue4288_force_packed_struct_member_fail;
  access_t scalar;
  access_t [1:0] parts;
  nested_t nested;
  vec_member_t vec_member;

  initial begin
    force scalar.read_lock = 1'b1;          // E1
    force parts[0].read_lock = 1'b1;        // E2
    force nested.inner.read_lock = 1'b1;    // E3
    force vec_member.m[0] = 1'b1;           // E4
    release parts[1].write_lock;            // E5
  end
endmodule

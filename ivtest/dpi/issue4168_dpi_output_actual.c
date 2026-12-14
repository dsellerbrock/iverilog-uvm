/* Issue #4168: a DPI import with an output formal that leaves the actual
   untouched, so only the always_comb sensitivity rule is exercised. */
#include "svdpi.h"

int c_no_write(svLogicVecVal* v)
{
      (void)v;
      return 0;
}

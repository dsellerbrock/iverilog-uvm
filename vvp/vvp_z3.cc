/*
 * Z3 SMT solver integration for SystemVerilog constrained randomization.
 *
 * Constraint IR format (S-expression):
 *   (lt  p:N:W  c:V)     -- prop[N] <  V
 *   (le  p:N:W  c:V)     -- prop[N] <= V
 *   (gt  p:N:W  c:V)     -- prop[N] >  V
 *   (ge  p:N:W  c:V)     -- prop[N] >= V
 *   (eq  p:N:W  c:V)     -- prop[N] == V
 *   (ne  p:N:W  c:V)     -- prop[N] != V
 *   r:I.J.K:W[:s]        -- integral object property; state or active rand graph ref
 *   x:I.J.P:W:E[:s]      -- fixed element E below object path I.J, property P
 *   (and expr expr)      -- logical AND
 *   (or  expr expr)      -- logical OR
 *   (not expr)           -- logical NOT
 *   (cast c:W c:S expr)  -- integral cast; W=0 inherits expression width,
 *                            S=0 unsigned, S=1 signed, S=2 inherits sign
 *   (trunc:W[:s] expr)   -- self-determined W-bit integral result
 *   (inside p:N:W [c:lo,c:hi] c:val ...) -- prop[N] inside ranges/values
 *   (dist expr (b MODE W item) ...) -- weighted distribution; MODE is
 *                                      `:=' (per range member) or `:/'
 *                                      (one aggregate range weight)
 *     Historical `(b W item)' branches remain accepted. An unmarked range
 *     has the old runtime meaning `:/'; MODE is immaterial for a scalar.
 *   Multiple top-level exprs in one IR string are implicitly AND'd.
 */

# include  "class_type.h"
# include  "vvp_cobject.h"
# include  "vvp_darray.h"
# include  "vvp_assoc.h"
# include  "vvp_z3.h"
# include  "vvp_perf_stats.h"
# include  "z3_bdd.h"

# include  <z3.h>
# include  <z3_optimization.h>
# include  <cassert>
# include  <chrono>
# include  <cerrno>
# include  <cctype>
# include  <cstdlib>
# include  <cstring>
# include  <memory>
# include  <utility>
# include  <sstream>
# include  <map>
# include  <set>
# include  <string>
# include  <vector>
# include  <stdint.h>
# include  <climits>
# include  <algorithm>
# include  <functional>
# include  <iterator>
# include  <memory>
# include  <cmath>
# include  <limits>

using namespace std;

#ifdef VVP_PERF_STATS
#define Z3_mk_context(config) \
      (vvp_perf_stats_z3_context(), Z3_mk_context(config))
#define Z3_mk_context_rc(config) \
      (vvp_perf_stats_z3_context(), Z3_mk_context_rc(config))
#define Z3_solver_check(context, solver) \
      (vvp_perf_stats_z3_check(), Z3_solver_check(context, solver))
#define Z3_solver_check_assumptions(context, solver, count, assumptions) \
      (vvp_perf_stats_z3_check(), \
       Z3_solver_check_assumptions(context, solver, count, assumptions))
#define Z3_model_eval(context, model, term, completion, result) \
      (vvp_perf_stats_z3_model_eval(), \
       Z3_model_eval(context, model, term, completion, result))
#endif

static uint64_t z3_real_bits_(double value)
{
      uint64_t bits;
      memcpy(&bits, &value, sizeof(bits));
      return bits;
}

static double z3_bits_real_(uint64_t bits)
{
      double value;
      memcpy(&value, &bits, sizeof(value));
      return value;
}

/* Ordered keys for finite binary64 values. Negative keys are complemented;
 * nonnegative keys flip the sign bit. Both zero encodings stay distinct. */
static const uint64_t Z3_REAL_KEY_MIN = UINT64_C(0x0010000000000000);
static const uint64_t Z3_REAL_KEY_MAX = UINT64_C(0xffefffffffffffff);
static const uint64_t Z3_REAL_NEG_ZERO_KEY = UINT64_C(0x7fffffffffffffff);
static const uint64_t Z3_REAL_POS_ZERO_KEY = UINT64_C(0x8000000000000000);

static uint64_t z3_real_order_key_(uint64_t bits)
{
      return (bits & UINT64_C(0x8000000000000000))
	    ? ~bits : bits ^ UINT64_C(0x8000000000000000);
}

static uint64_t z3_real_key_bits_(uint64_t key)
{
      return (key & UINT64_C(0x8000000000000000))
	    ? key ^ UINT64_C(0x8000000000000000) : ~key;
}

/* Find the finite binary64 source-key interval whose rounded product with a
 * nonzero finite multiplier lies in the closed finite range [lo,hi]. */
static bool z3_real_product_key_interval_(double multiplier, double lo,
					  double hi, uint64_t&lower, uint64_t&upper)
{
      lower = 1;
      upper = 0;
      if (!isfinite(multiplier) || multiplier == 0.0
	  || !isfinite(lo) || !isfinite(hi) || lo > hi)
	    return false;
      auto product_at = [&](uint64_t key) -> double {
	    volatile double value = z3_bits_real_(z3_real_key_bits_(key));
	    volatile double product = value * multiplier;
	    return product;
      };
      auto first_true = [&](bool increasing, uint64_t&out) -> bool {
	    auto pred = [&](uint64_t key) {
		  double product = product_at(key);
		  return increasing ? product >= lo : product <= hi;
	    };
	    if (!pred(Z3_REAL_KEY_MAX)) return false;
	    uint64_t low = Z3_REAL_KEY_MIN, high = Z3_REAL_KEY_MAX;
	    while (low < high) {
		  uint64_t mid = low + (high - low) / 2;
		  if (pred(mid)) high = mid;
		  else low = mid + 1;
	    }
	    out = low;
	    return true;
      };
      auto last_true = [&](bool increasing, uint64_t&out) -> bool {
	    auto pred = [&](uint64_t key) {
		  double product = product_at(key);
		  return increasing ? product <= hi : product >= lo;
	    };
	    if (!pred(Z3_REAL_KEY_MIN)) return false;
	    uint64_t low = Z3_REAL_KEY_MIN, high = Z3_REAL_KEY_MAX;
	    while (low < high) {
		  uint64_t mid = low + (high - low + 1) / 2;
		  if (pred(mid)) low = mid;
		  else high = mid - 1;
	    }
	    out = low;
	    return true;
      };
      bool increasing = multiplier > 0.0;
      uint64_t first = 0, last = 0;
      if (!first_true(increasing, first) || !last_true(increasing, last)
	  || first > last)
	    return false;
      lower = first;
      upper = last;
      return true;
}

static Z3_ast z3_real_order_key_bv_(Z3_context ctx, Z3_ast variable)
{
      Z3_sort bv64 = Z3_mk_bv_sort(ctx, 64);
      Z3_sort bv1 = Z3_mk_bv_sort(ctx, 1);
      Z3_ast sign = Z3_mk_extract(ctx, 63, 63, variable);
      Z3_ast one = Z3_mk_unsigned_int64(ctx, 1, bv1);
      Z3_ast sign_mask = Z3_mk_unsigned_int64(
	    ctx, UINT64_C(0x8000000000000000), bv64);
      Z3_ast all_ones = Z3_mk_unsigned_int64(ctx, UINT64_MAX, bv64);
      Z3_ast mask = Z3_mk_ite(ctx, Z3_mk_eq(ctx, sign, one),
				 all_ones, sign_mask);
      return Z3_mk_bvxor(ctx, variable, mask);
}

static Z3_ast z3_real_key_range_(Z3_context ctx, Z3_ast variable,
				 uint64_t lower_key, uint64_t upper_key)
{
      Z3_sort bv64 = Z3_mk_bv_sort(ctx, 64);
      Z3_ast key = z3_real_order_key_bv_(ctx, variable);
      Z3_ast lower = Z3_mk_unsigned_int64(ctx, lower_key, bv64);
      Z3_ast upper = Z3_mk_unsigned_int64(ctx, upper_key, bv64);
      Z3_ast bounds[2] = {Z3_mk_bvuge(ctx, key, lower),
			  Z3_mk_bvule(ctx, key, upper)};
      return Z3_mk_and(ctx, 2, bounds);
}

/* Opt-in constraint-solver trace (set IVL_Z3_DYNDBG=1). Off by default so
 * production runs are unaffected. Used to localize the Windows-only
 * dynamic-foreach corner (m3_constraint_dynforeach_test): it prints the
 * expansion element count, the per-element index each foreach instance folds
 * to, and the solved element value written back — the values that differ
 * between the Linux/macOS (correct) and Windows (garbage) builds. */
static bool z3_dyndbg()
{
      static int on = -1;
      if (on < 0) {
	    const char*e = getenv("IVL_Z3_DYNDBG");
	    on = (e && *e && strcmp(e, "0") != 0) ? 1 : 0;
      }
      return on != 0;
}

static bool z3_solve_trace(const class_type*defn)
{
      const char*e = getenv("IVL_Z3_SOLVE_TRACE");
      if (!(e && *e) || strcmp(e, "0") == 0)
	    return false;
      if (strcmp(e, "1") == 0 || strcmp(e, "true") == 0
	  || strcmp(e, "ALL") == 0 || strcmp(e, "*") == 0)
	    return true;
      return defn && strstr(defn->class_name().c_str(), e) != 0;
}

#ifdef VVP_PERF_STATS
static bool z3_t4_ir_(const string&ir)
{
      // `order` is the IR form of solve-before; dist needs full semantics until T1/T2 land.
      static const char*features[] = {
            "(soft ", "(disable-soft ", "(order ", "(dist ",
            "(unique ", "(distinct ", "(dynforeach ", "(qforeach ",
            "(assocforeach "
      };
      for (size_t idx = 0; idx < sizeof(features) / sizeof(features[0]); ++idx)
            if (ir.find(features[idx]) != string::npos) return true;
      return false;
}

static bool z3_t4_owner_(const class_type*defn, const vvp_cobject*cobj,
                         const vector<string>&extra_ir)
{
      if (!extra_ir.empty() || !defn) return true;
      if (!defn->constraint_state_calls().empty()) return true;
      for (size_t pid = 0; pid < defn->property_count(); ++pid) {
            if (defn->property_is_randc(pid)) return true;
            if (!defn->property_is_rand(pid)) continue;
            const string&type = defn->property_base_type(pid);
            if (!defn->property_dimensions(pid).empty()
                || (!type.empty() && (type[0] == 'D' || type[0] == 'Q'
                                      || type[0] == 'M'))
                || type == "o" || type.compare(0, 3, "oc:") == 0)
                  return true;
      }
      for (size_t ci = 0; ci < defn->constraint_count(); ++ci)
            if ((!cobj || cobj->constraint_mode(ci))
                && z3_t4_ir_(defn->constraint_ir(ci))) return true;
      return false;
}
#endif

/* Evaluate `var` under `model` and extract it as a uint64.
 *
 * Robustness note (Windows corner, m3_constraint_dynforeach_test): the
 * MSYS2/MinGW Z3 build does not fully reduce equality-eliminated variables
 * in Z3_model_eval. A constraint like `elem == base + 1` lets the solver
 * substitute `elem := base + 1` and drop `elem` from the model; evaluating
 * `elem` then returns a term still containing the `base` constant (not its
 * value), which Z3_get_numeral_uint64 rejects — the element was never
 * written back and kept its random fill. The `+ 0` equation orients the
 * other way (base := e0), which is why elem 0 and base themselves evaluated
 * fine and only the i>=1 elements failed, and only on Windows (the
 * Linux/macOS Z3 reduces to a numeral in one pass).
 *
 * So: iterate model_eval — each pass substitutes the model's known
 * interpretations into the term, so a residue like `bvadd(base, 1)` folds
 * once `base`'s own value is substituted — and Z3_simplify between passes
 * to constant-fold. On well-behaved builds the first pass is already a
 * numeral and the loop exits immediately. */
/* String-level ground evaluator: parse the SMT-LIB2 text of a term and
 * fold it. Last-resort fallback for Z3 builds whose C-API inspection
 * calls misbehave (the MSYS2/Windows probe showed z3_ground_uint64 below
 * failing on `(bvneg #xffffff92)` even though the identical AST folds
 * fine through the same code against the Linux Z3 — while
 * Z3_ast_to_string demonstrably works there, since the trace printed the
 * term). Handles numerals (#x/#b/decimal), bvneg/bvnot, and n-ary
 * bvadd/bvsub/bvmul; the caller masks to the term's width. Anything else
 * (symbols, unhandled ops) fails, so a non-ground term can never be
 * silently misread. */
static bool z3_str_fold_(const char*&p, uint64_t& out)
{
      while (*p == ' ' || *p == '\n' || *p == '\t') p++;
      if (*p == '#') {
	    p++;
	    int base = 0;
	    if (*p == 'x') base = 16;
	    else if (*p == 'b') base = 2;
	    else return false;
	    p++;
	    char*end = nullptr;
	    out = strtoull(p, &end, base);
	    if (end == p) return false;
	    p = end;
	    return true;
      }
      if (*p >= '0' && *p <= '9') {
	    char*end = nullptr;
	    out = strtoull(p, &end, 10);
	    p = end;
	    return true;
      }
      if (*p != '(') return false;
      p++;
      while (*p == ' ') p++;
      char op[16];
      size_t oi = 0;
      while (*p && *p != ' ' && *p != '(' && *p != ')' && oi + 1 < sizeof op)
	    op[oi++] = *p++;
      op[oi] = 0;
      bool is_neg = !strcmp(op, "bvneg"), is_not = !strcmp(op, "bvnot");
      bool is_add = !strcmp(op, "bvadd"), is_sub = !strcmp(op, "bvsub");
      bool is_mul = !strcmp(op, "bvmul");
      if (!(is_neg || is_not || is_add || is_sub || is_mul)) return false;
      uint64_t acc = 0;
      bool first = true;
      for (;;) {
	    while (*p == ' ' || *p == '\n' || *p == '\t') p++;
	    if (*p == ')') { p++; break; }
	    if (!*p) return false;
	    uint64_t v = 0;
	    if (!z3_str_fold_(p, v)) return false;
	    if (first) { acc = v; first = false; }
	    else if (is_add) acc += v;
	    else if (is_sub) acc -= v;
	    else if (is_mul) acc *= v;
	    else return false;   // unary op with >1 args
      }
      if (first) return false;   // no operands
      if (is_neg) acc = 0 - acc;
      if (is_not) acc = ~acc;
      out = acc;
      return true;
}

static bool z3_str_ground_uint64(Z3_context ctx, Z3_ast t, unsigned width,
                                 uint64_t& out)
{
      if (width == 0 || width > 64) return false;
      Z3_string s = Z3_ast_to_string(ctx, t);
      if (!s) return false;
      const char*p = s;
      uint64_t v = 0;
      if (!z3_str_fold_(p, v)) return false;
      while (*p == ' ' || *p == '\n') p++;
      if (*p) return false;   // trailing junk: not a fully parsed term
      uint64_t mask = (width == 64) ? ~UINT64_C(0)
                                    : ((UINT64_C(1) << width) - 1);
      out = v & mask;
      return true;
}

/* Structurally evaluate a GROUND bitvector term to uint64.
 *
 * The MSYS2/Windows Z3 build hands back model values like
 * `(bvneg #xffffff92)` — bvneg of a numeral, i.e. the correct value in an
 * unreduced wrapper — and fails to fold it in BOTH Z3_model_eval and
 * Z3_simplify (verified via the CI probe residue trace; Linux/macOS Z3
 * folds the same term to a numeral). So do the constant folding here for
 * the ground bitvector operators, masking each step to the term's width. */
/* Extract a (possibly NEGATIVE) numeral via its decimal string, reduced
 * mod 2^width. ROOT CAUSE of the whole m3 Windows corner (proven by
 * reproducing with a -DZ3_USE_LIB_GMP=ON build of Z3 4.16.0 on Linux —
 * MSYS2 builds Z3 with GMP, official Linux builds do not): the
 * GMP-backed Optimize model stores an equality-eliminated bitvector
 * value as a NEGATIVE numeral. It prints as `(bvneg #xffffff92)`, the C
 * API classifies it Z3_NUMERAL_AST, Z3_get_numeral_uint64 rejects the
 * negative, the app-inspection view is meaningless for it (decl kind is
 * not BNEG, nargs 0), and Z3_get_numeral_int64 even returns success
 * with a WRONG value (0). The one API that tells the truth is
 * Z3_get_numeral_string: "-4294967186" — i.e. -(0xffffff92), which is
 * exactly the solved value mod 2^32 (= 110 = base+1). */
static bool z3_numstr_uint64(Z3_context ctx, Z3_ast t, uint64_t& out)
{
      if (Z3_get_ast_kind(ctx, t) != Z3_NUMERAL_AST)
	    return false;
      Z3_sort s = Z3_get_sort(ctx, t);
      if (Z3_get_sort_kind(ctx, s) != Z3_BV_SORT)
	    return false;
      unsigned w = Z3_get_bv_sort_size(ctx, s);
      if (w == 0 || w > 64)
	    return false;
      Z3_string str = Z3_get_numeral_string(ctx, t);
      if (!str || !*str)
	    return false;
      bool neg = (*str == '-');
      const char*p = str + (neg ? 1 : 0);
      if (!*p)
	    return false;
      uint64_t acc = 0;
      for ( ; *p ; p += 1) {
	    if (*p < '0' || *p > '9')
		  return false;
	    acc = acc * 10 + (uint64_t)(*p - '0');   // wraps mod 2^64; we
      }						     // only need mod 2^w<=64
      if (neg)
	    acc = 0 - acc;
      uint64_t mask = (w == 64) ? ~UINT64_C(0) : ((UINT64_C(1) << w) - 1);
      out = acc & mask;
      return true;
}

static bool z3_ground_uint64(Z3_context ctx, Z3_ast t, uint64_t& out,
                             int depth = 0)
{
      if (Z3_get_numeral_uint64(ctx, t, &out))
	    return true;
      if (z3_numstr_uint64(ctx, t, out))
	    return true;
      if (depth > 8)
	    return false;
      if (Z3_get_ast_kind(ctx, t) != Z3_APP_AST)
	    return false;
      Z3_sort s = Z3_get_sort(ctx, t);
      if (Z3_get_sort_kind(ctx, s) != Z3_BV_SORT)
	    return false;
      unsigned w = Z3_get_bv_sort_size(ctx, s);
      if (w == 0 || w > 64)
	    return false;
      uint64_t mask = (w == 64) ? ~UINT64_C(0) : ((UINT64_C(1) << w) - 1);
      Z3_app app = Z3_to_app(ctx, t);
      Z3_decl_kind k = Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app));
      unsigned n = Z3_get_app_num_args(ctx, app);
      uint64_t a = 0;
      switch (k) {
	  case Z3_OP_BNEG:
	    if (n != 1) return false;
	    if (!z3_ground_uint64(ctx, Z3_get_app_arg(ctx, app, 0), a, depth+1))
		  return false;
	    out = (0 - a) & mask;
	    return true;
	  case Z3_OP_BNOT:
	    if (n != 1) return false;
	    if (!z3_ground_uint64(ctx, Z3_get_app_arg(ctx, app, 0), a, depth+1))
		  return false;
	    out = ~a & mask;
	    return true;
	  case Z3_OP_BADD:
	  case Z3_OP_BMUL: {
		  // n-ary in Z3
		uint64_t acc = (k == Z3_OP_BADD) ? 0 : 1;
		for (unsigned i = 0 ; i < n ; i += 1) {
		      if (!z3_ground_uint64(ctx, Z3_get_app_arg(ctx, app, i),
					    a, depth+1))
			    return false;
		      acc = (k == Z3_OP_BADD) ? (acc + a) : (acc * a);
		}
		out = acc & mask;
		return true;
	  }
	  case Z3_OP_BSUB: {
		if (n != 2) return false;
		uint64_t b = 0;
		if (!z3_ground_uint64(ctx, Z3_get_app_arg(ctx, app, 0), a, depth+1))
		      return false;
		if (!z3_ground_uint64(ctx, Z3_get_app_arg(ctx, app, 1), b, depth+1))
		      return false;
		out = (a - b) & mask;
		return true;
	  }
	  case Z3_OP_ZERO_EXT:
	  case Z3_OP_SIGN_EXT: {
		if (n != 1) return false;
		Z3_ast arg = Z3_get_app_arg(ctx, app, 0);
		Z3_sort as = Z3_get_sort(ctx, arg);
		if (Z3_get_sort_kind(ctx, as) != Z3_BV_SORT) return false;
		unsigned aw = Z3_get_bv_sort_size(ctx, as);
		if (aw == 0 || aw > 64) return false;
		if (!z3_ground_uint64(ctx, arg, a, depth+1))
		      return false;
		if (k == Z3_OP_SIGN_EXT && aw < 64 && (a >> (aw - 1)) & 1)
		      a |= ~((UINT64_C(1) << aw) - 1);
		out = a & mask;
		return true;
	  }
	  default:
	    return false;
      }
}

static bool z3_eval_uint64(Z3_context ctx, Z3_model model, Z3_ast var,
                           uint64_t& out)
{
	// The variables we create are all bitvector consts of known width;
	// take the width from the var itself for the string-fallback mask.
      unsigned width = 64;
      {
	    Z3_sort vs = Z3_get_sort(ctx, var);
	    if (Z3_get_sort_kind(ctx, vs) == Z3_BV_SORT) {
		  unsigned w = Z3_get_bv_sort_size(ctx, vs);
		  if (w >= 1 && w <= 64) width = w;
	    }
      }
      Z3_ast interp = var;
      for (int pass = 0 ; pass < 4 ; pass += 1) {
	    Z3_ast next = nullptr;
	    if (!(Z3_model_eval(ctx, model, interp, 1, &next) && next))
		  break;
	    next = Z3_simplify(ctx, next);
	    if (z3_ground_uint64(ctx, next, out))
		  return true;
	    if (z3_str_ground_uint64(ctx, next, width, out))
		  return true;
	    if (next == interp)   // no progress; further passes are futile
		  break;
	    interp = next;
      }
      if (z3_dyndbg()) {
	      // Z3_ast_to_string reuses one internal buffer per context, so
	      // the two strings must be copied out before printing together.
	    std::string vs = Z3_ast_to_string(ctx, var);
	    std::string rs = interp ? Z3_ast_to_string(ctx, interp) : "(null)";
	      // Dump the raw C-API answers for the residue so a build whose
	      // inspection calls misbehave reveals exactly which one.
	    int akind = -1, skind = -1, dkind = -1, nargs = -1;
	    unsigned rw = 0;
	    if (interp) {
		  akind = (int)Z3_get_ast_kind(ctx, interp);
		  Z3_sort rs2 = Z3_get_sort(ctx, interp);
		  skind = (int)Z3_get_sort_kind(ctx, rs2);
		  if (skind == (int)Z3_BV_SORT)
			rw = Z3_get_bv_sort_size(ctx, rs2);
		  if (akind == (int)Z3_APP_AST) {
			Z3_app app = Z3_to_app(ctx, interp);
			dkind = (int)Z3_get_decl_kind(ctx,
					Z3_get_app_decl(ctx, app));
			nargs = (int)Z3_get_app_num_args(ctx, app);
		  }
	    }
	    fprintf(stderr, "[z3dyn] eval-fail var=<%s> residue=<%s> "
		    "astkind=%d sortkind=%d width=%u declkind=%d nargs=%d "
		    "(BNEG=%d APP=%d BV=%d)\n",
		    vs.c_str(), rs.c_str(), akind, skind, rw, dkind, nargs,
		    (int)Z3_OP_BNEG, (int)Z3_APP_AST, (int)Z3_BV_SORT);
      }
      return false;
}

static bool z3_eval_vec4_(Z3_context ctx, Z3_model model, Z3_ast var,
                          vvp_vector4_t&out)
{
      Z3_sort sort = Z3_get_sort(ctx, var);
      if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT) return false;
      unsigned width = Z3_get_bv_sort_size(ctx, sort);
      if (width == 0) return false;
      Z3_ast value = nullptr;
      if (!Z3_model_eval(ctx, model, var, 1, &value) || !value) return false;
      value = Z3_simplify(ctx, value);
      out = vvp_vector4_t(width, BIT4_0);
      for (unsigned low = 0; low < width; low += 64) {
            unsigned high = min(width - 1, low + 63);
            Z3_ast chunk = Z3_simplify(ctx,
                  Z3_mk_extract(ctx, high, low, value));
            uint64_t bits = 0;
            if (!z3_ground_uint64(ctx, chunk, bits)
                && !z3_str_ground_uint64(ctx, chunk, high - low + 1, bits))
                  return false;
            for (unsigned bit = low; bit <= high; ++bit)
                  out.set_bit(bit, (bits >> (bit - low)) & 1
                                    ? BIT4_1 : BIT4_0);
      }
      return true;
}

/* ---------------------------------------------------------------
 * Simple recursive-descent tokenizer/parser for the IR format.
 * --------------------------------------------------------------- */

struct IRParser {
      const char* p;
      IRParser(const string&s) : p(s.c_str()) {}

      void skip_ws() { while (*p == ' ' || *p == '\t' || *p == '\n') ++p; }

      bool at_end() { skip_ws(); return !*p; }

      // Peek at next non-whitespace char
      char peek() { skip_ws(); return *p; }

      // Consume one char
      char consume() { return *p++; }

      // Read a token until whitespace or delimiter
      string read_token() {
	    skip_ws();
	    string tok;
	    while (*p && *p != ' ' && *p != '\t' && *p != '\n'
		   && *p != '(' && *p != ')' && *p != '[' && *p != ']'
		   && *p != ',') {
		  tok += *p++;
	    }
	    return tok;
      }

      bool expect(char c) {
	    skip_ws();
	    if (*p == c) { ++p; return true; }
	    return false;
      }

      bool skip_expr() {
	    skip_ws();
	    if (*p != '(') return !read_token().empty();
	    unsigned depth = 0;
	    do {
		  char c = *p++;
		  if (c == '(') ++depth;
		  else if (c == ')') --depth;
	    } while (*p && depth);
	    return depth == 0;
      }
};

struct constraint_integral_type_t {
      unsigned width = 0;
      bool sign = false;
};

struct constraint_real_bounds_t {
      double lower = -numeric_limits<double>::max();
      double upper = numeric_limits<double>::max();
      bool has_lower = false;
      bool has_upper = false;
      bool lower_open = false;
      bool upper_open = false;
};

struct constraint_real_product_t {
      Z3_ast source;
      double multiplier;
};

struct constraint_real_product_interval_t {
      bool has = false;
      bool valid = false;
      uint64_t lower_key = 0;
      uint64_t upper_key = 0;
};

static bool infer_constraint_integral_type_(
      IRParser&par, constraint_integral_type_t&out);
static bool infer_constraint_inside_type_(
      IRParser&par, constraint_integral_type_t&out);

/* An `inside' member that is a bare variable or state token (`p:', `r:',
 * `e:', `v:' ...) rather than a literal, wildcard or container expansion. */
static bool constraint_inside_token_is_variable_(IRParser par)
{
      string tok = par.read_token();
      return !tok.empty() && tok.compare(0, 3, "cw:") != 0
	    && tok.compare(0, 2, "c:") != 0 && tok.compare(0, 2, "f:") != 0
	    && tok.compare(0, 5, "qbad:") != 0
	    && tok != "qbadconst"
	    && tok.compare(0, 6, "qempty") != 0 && tok.compare(0, 2, "q:") != 0;
}

/* Constant wildcard patterns emitted for unpacked-array `inside' members:
 * cw:VALUE:KNOWN_MASK:WIDTH[:s]. X and Z bits in the source pattern have a
 * zero in KNOWN_MASK and therefore match either subject bit. */
static bool parse_constraint_inside_wildcard_(
      const string&token, uint64_t&value, uint64_t&known,
      unsigned&width, bool&is_signed)
{
      vector<string>fields;
      string field;
      istringstream input(token);
      while (getline(input, field, ':')) fields.push_back(field);
      if (fields.size() < 4 || fields[0] != "cw"
          || (fields.size() > 5)
          || (fields.size() == 5 && fields[4] != "s")) return false;
      char*end = nullptr;
      value = strtoull(fields[1].c_str(), &end, 10);
      if (end == fields[1].c_str() || *end) return false;
      known = strtoull(fields[2].c_str(), &end, 10);
      if (end == fields[2].c_str() || *end) return false;
      unsigned long parsed_width = strtoul(fields[3].c_str(), &end, 10);
      if (end == fields[3].c_str() || *end || !parsed_width
          || parsed_width > 64) return false;
      width = (unsigned)parsed_width;
      is_signed = fields.size() == 5;
      uint64_t width_mask = width == 64 ? UINT64_MAX
            : (UINT64_C(1) << width) - 1;
      value &= width_mask;
      known &= width_mask;
      return true;
}

static bool constraint_ir_uint_token_(const string&token, uint64_t&value)
{
      if (token.compare(0, 2, "c:") != 0) return false;
      char*end = nullptr;
      value = strtoull(token.c_str() + 2, &end, 10);
      return end && (*end == 0 || *end == ':');
}

static bool constraint_ir_header_type_(const string&token,
                                        constraint_integral_type_t&out)
{
      vector<string> fields;
      string part;
      istringstream input(token);
      while (getline(input, part, ':')) fields.push_back(part);
      if (fields.empty()) return false;
      if (fields[0] == "s") {
            out.width = 32;
            out.sign = true; // size() returns int; alias in typed value pass
            return true;
      }
      if (fields[0] == "e" && fields.back() == "r") return false;
      bool sign = fields.back() == "s";
      size_t count = fields.size() - (sign ? 1 : 0);
      size_t width_field = 0;
      if (fields[0] == "p" || fields[0] == "g" || fields[0] == "v")
            width_field = 2;
      else if (fields[0] == "xbad") width_field = 1;
      else if (fields[0] == "m" || fields[0] == "a") width_field = 3;
      else if (fields[0] == "e") width_field = 2;
      else if (fields[0] == "r" || fields[0] == "pp")
            width_field = count - 1;
      else return false;
      if (width_field >= count) return false;
      char*end = nullptr;
      unsigned long width = strtoul(fields[width_field].c_str(), &end, 10);
      if (end == fields[width_field].c_str() || *end || !width
          || width > UINT_MAX) return false;
      out.width = (unsigned)width;
      out.sign = sign;
      return true;
}

static bool infer_constraint_integral_type_(IRParser&par,
                                             constraint_integral_type_t&out)
{
      par.skip_ws();
      if (par.peek() != '(') {
            string token = par.read_token();
            if (token.compare(0, 3, "cw:") == 0) {
                  uint64_t value, known;
                  unsigned width;
                  bool is_signed;
                  if (!parse_constraint_inside_wildcard_(
                        token, value, known, width, is_signed)) return false;
                  out.width = width;
                  out.sign = is_signed;
                  return true;
            }
            if (token.compare(0, 2, "c:") == 0) {
                  const char*text = token.c_str() + 2;
                  char*end = nullptr;
                  (void)strtoull(text, &end, 10);
                  out.width = 32; out.sign = false;
                  if (end && *end == ':') {
                        unsigned long width = strtoul(end + 1, &end, 10);
                        if (!width || width > UINT_MAX) return false;
                        out.width = (unsigned)width;
                        out.sign = end && *end == ':' && end[1] == 's'
                              && end[2] == 0;
                        if (end && *end && !out.sign) return false;
                  }
                  return true;
            }
            return constraint_ir_header_type_(token, out);
      }
      par.consume();
      string op = par.read_token();
      if (op == "cast" || op == "tolerance-range") {
            uint64_t width = 0, sign = 0;
            if (!constraint_ir_uint_token_(par.read_token(), width)
                || !constraint_ir_uint_token_(par.read_token(), sign)
                || width > UINT_MAX || sign > 2
                || !infer_constraint_integral_type_(par, out)
                || !par.expect(')')) return false;
            if (width) out.width = (unsigned)width;
            if (sign != 2) out.sign = sign == 1;
            return out.width != 0;
      }
      if (op == "trunc-real") {
	    uint64_t width = 0, sign = 0;
	    if (!constraint_ir_uint_token_(par.read_token(), width)
		|| !constraint_ir_uint_token_(par.read_token(), sign)
		|| !width || width > UINT_MAX || sign > 1
		|| !par.skip_expr() || !par.expect(')')) return false;
	    out.width = (unsigned)width;
	    out.sign = sign == 1;
	    return true;
      }
      if (op.compare(0, 6, "trunc:") == 0) {
            const char*spec = op.c_str() + 6;
            char*end = nullptr;
            unsigned long width = strtoul(spec, &end, 10);
            constraint_integral_type_t ignored;
            if (!width || width > UINT_MAX
                || !infer_constraint_integral_type_(par, ignored)
                || !par.expect(')')) return false;
            out.width = (unsigned)width;
            out.sign = end && *end == ':' && end[1] == 's';
            return true;
      }
      if (op == "neg" || op == "bnot") {
            return infer_constraint_integral_type_(par, out) && par.expect(')');
      }
      if (op == "unsupported") {
            par.skip_ws(); (void)par.read_token();
            out.width = 1; out.sign = false;
            return par.expect(')');
      }
      if (op == "not" || op == "redand" || op == "redor"
          || op == "redxor" || op == "onehot" || op == "onehot0"
          || op == "countones") {
            constraint_integral_type_t ignored;
            if (!infer_constraint_integral_type_(par, ignored)
                || !par.expect(')')) return false;
            out.width = op == "countones" ? 32 : 1;
            out.sign = op == "countones";
            return true;
      }
      if (op == "add" || op == "sub" || op == "mul" || op == "div"
          || op == "mod" || op == "band" || op == "bor" || op == "bxor") {
            constraint_integral_type_t left, right;
            if (!infer_constraint_integral_type_(par, left)
                || !infer_constraint_integral_type_(par, right)
                || !par.expect(')')) return false;
            out.width = max(left.width, right.width);
            out.sign = left.sign && right.sign;
            return out.width != 0;
      }
      if (op == "shl" || op == "lshr" || op == "ashr" || op == "pow") {
            constraint_integral_type_t left, right;
            if (!infer_constraint_integral_type_(par, left)
                || !infer_constraint_integral_type_(par, right)
                || !par.expect(')')) return false;
            out = left; return out.width != 0;
      }
      if (op == "lt" || op == "le" || op == "gt" || op == "ge"
          || op == "eq" || op == "ne" || op == "real-unique-ne" || op == "idxeq"
          || op == "and" || op == "or"
          || op == "impl" || op == "iff") {
            constraint_integral_type_t left, right;
            if (!infer_constraint_integral_type_(par, left)
                || !infer_constraint_integral_type_(par, right)
                || !par.expect(')')) return false;
            out.width = 1; out.sign = false; return true;
      }
      if (op == "ite") {
            constraint_integral_type_t condition, yes, no;
            if (!infer_constraint_integral_type_(par, condition)
                || !infer_constraint_integral_type_(par, yes)
                || !infer_constraint_integral_type_(par, no)
                || !par.expect(')')) return false;
            out.width = max(yes.width, no.width);
            out.sign = yes.sign && no.sign;
            return out.width != 0;
      }
      if (op == "bit" || op == "bit4") {
            constraint_integral_type_t base, index;
            if (!infer_constraint_integral_type_(par, base)
                || !infer_constraint_integral_type_(par, index)
                || !par.expect(')')) return false;
            out.width = 1; out.sign = false; return true;
      }
      if (op == "part") {
            constraint_integral_type_t base;
            uint64_t hi = 0, lo = 0;
            if (!infer_constraint_integral_type_(par, base)
                || !constraint_ir_uint_token_(par.read_token(), hi)
                || !constraint_ir_uint_token_(par.read_token(), lo)
                || hi < lo || hi - lo >= UINT_MAX || !par.expect(')'))
                  return false;
            out.width = (unsigned)(hi - lo + 1); out.sign = false; return true;
      }
      if (op == "idxpart") {
            constraint_integral_type_t base, index;
            uint64_t width = 0, direction = 0, msb = 0, lsb = 0;
            uint64_t element_width = 0;
            if (!infer_constraint_integral_type_(par, base)
                || !infer_constraint_integral_type_(par, index)
                || !constraint_ir_uint_token_(par.read_token(), width)
                || !constraint_ir_uint_token_(par.read_token(), direction)
                || !constraint_ir_uint_token_(par.read_token(), msb)
                || !constraint_ir_uint_token_(par.read_token(), lsb)
                || !constraint_ir_uint_token_(par.read_token(), element_width)
                || !width || !element_width || width > UINT_MAX
                || element_width > UINT_MAX / width || direction > 1
                || !par.expect(')')) return false;
            (void)msb; (void)lsb;
            out.width = (unsigned)(width * element_width);
            out.sign = false; return true;
      }
      if (op == "concat") {
            out.width = 0; out.sign = false;
            while (par.peek() && par.peek() != ')') {
                  constraint_integral_type_t item;
                  if (!infer_constraint_integral_type_(par, item)
                      || item.width > UINT_MAX - out.width) return false;
                  out.width += item.width;
            }
            return out.width && par.expect(')');
      }
      if (op == "fsel" || op == "psel" || op == "delem" || op == "qmelem"
          || op == "qfield" || op == "qkeymember" || op == "hselectfield"
          || op == "qkeyelem" || op == "skelem" || op == "dsum"
          || op == "dsumw" || op == "dsum2" || op == "dsum2w"
          || op == "qsel") {
            string header = par.read_token();
            vector<string> fields;
            string field;
            istringstream input(header);
            while (getline(input, field, ':')) fields.push_back(field);
            if (op == "fsel" && !fields.empty() && fields.back() == "r")
                  return false;
            bool sign = !fields.empty() && fields.back() == "s";
            size_t n = fields.size() - (sign ? 1 : 0);
            size_t wi = op == "psel" ? 0 : op == "qmelem" ? 2
                  : op == "delem" && fields.size() > 1
                        && !fields[1].empty() && fields[1][0] == '#' ? 2
                  : op == "hselectfield" ? 1 : op == "qfield" ? 3
                  : (op == "dsum2" || op == "dsum2w") ? 2 : 1;
            if (wi >= n) return false;
            char*end = nullptr;
            unsigned long width = strtoul(fields[wi].c_str(), &end, 10);
            if (end == fields[wi].c_str() || *end || !width
                || width > UINT_MAX) return false;
            int depth = 0;
            while (*par.p) {
                  char c = *par.p++;
                  if (c == '(') ++depth;
                  else if (c == ')' && depth-- == 0) break;
            }
            out.width = (unsigned)width; out.sign = sign; return true;
      }
      if (op == "inside") {
            constraint_integral_type_t ignored;
            if (!infer_constraint_inside_type_(par, ignored)) return false;
            out.width = 1; out.sign = false; return true;
      }
      return false;
}

static bool infer_constraint_inside_container_type_(
      const string&token, constraint_integral_type_t&out)
{
      bool empty = token.compare(0, 7, "qempty:") == 0;
      bool bad = token.compare(0, 5, "qbad:") == 0;
      if (!empty && !bad && token.compare(0, 2, "q:") != 0) return false;
      vector<string> fields;
      string field;
      istringstream input(token);
      while (getline(input, field, ':')) fields.push_back(field);
      bool sign = !fields.empty() && fields.back() == "s";
      size_t count = fields.size() - (sign ? 1 : 0);
      size_t width_field = empty || bad ? 1 : 2;
      if (count != width_field + 1) return false;
      char*end = nullptr;
      unsigned long width = strtoul(fields[width_field].c_str(), &end, 10);
      if (end == fields[width_field].c_str() || *end || !width
          || width > UINT_MAX)
            return false;
      out.width = (unsigned)width;
      out.sign = sign;
      return true;
}

static bool infer_constraint_inside_type_(
      IRParser&par, constraint_integral_type_t&out)
{
      if (!infer_constraint_integral_type_(par, out) || !out.width)
            return false;
      auto merge = [&](const constraint_integral_type_t&item) {
            out.width = max(out.width, item.width);
            out.sign = out.sign && item.sign;
      };

      par.skip_ws();
      while (par.peek() != ')' && !par.at_end()) {
            if (par.peek() == '[') {
                  par.consume();
                  par.skip_ws();
                  if (par.peek() == '*') {
                        par.consume();
                  } else {
                        constraint_integral_type_t item;
                        if (!infer_constraint_integral_type_(par, item))
                              return false;
                        merge(item);
                  }
                  if (!par.expect(',')) return false;
                  par.skip_ws();
                  if (par.peek() == '*') {
                        par.consume();
                  } else {
                        constraint_integral_type_t item;
                        if (!infer_constraint_integral_type_(par, item))
                              return false;
                        merge(item);
                  }
                  if (!par.expect(']')) return false;
            } else if (par.peek() == '(') {
                  constraint_integral_type_t item;
                  if (!infer_constraint_integral_type_(par, item))
                        return false;
                  merge(item);
            } else {
                  string token = par.read_token();
                  if (token == "qempty") {
                        // An empty unpacked container contributes no element.
                  } else {
                        constraint_integral_type_t item;
                        if (token.compare(0, 2, "q:") == 0
                            || token.compare(0, 7, "qempty:") == 0
                            || token.compare(0, 5, "qbad:") == 0) {
                              if (!infer_constraint_inside_container_type_(
                                    token, item)) return false;
                        } else {
                              IRParser item_parser(token);
                              if (!infer_constraint_integral_type_(
                                    item_parser, item)
                                  || !item_parser.at_end()) return false;
                        }
                        merge(item);
                  }
            }
            par.skip_ws();
      }
      return par.expect(')');
}

/* ---------------------------------------------------------------
 * Z3 expression builder context
 * --------------------------------------------------------------- */

/* Canonical property identity for a complete selected object graph (IEEE
 * 1800-2017 18.5.9 / 1800-2023 18.5.8). Syntax paths are only lookups; a
 * static property shared by several instances still has one storage cell. */
class z3_object_graph_t {
    public:
      struct binding_t {
            const vvp_z3_object_s*scope;
            unsigned pid;
      };
      struct property_t {
            vvp_cobject*object;
            unsigned pid;
            vvp_cobject*rng_owner;
            vector<binding_t> bindings;
      };
      const vector<vvp_z3_object_s>&objects;
      vector<property_t> properties;
      bool valid = true;

      explicit z3_object_graph_t(const vector<vvp_z3_object_s>&selected)
      : objects(selected)
      {
            for (const auto&scope : objects) {
                  for (unsigned pid = 0;
                       pid < scope.object->get_defn()->property_count(); ++pid) {
                        unsigned idx = intern(scope.object, pid);
                        properties[idx].bindings.push_back({&scope, pid});
                        if (properties[idx].bindings.size() == 1)
                              properties[idx].rng_owner = scope.rng_owner;
                  }
            }
      }

      unsigned intern(vvp_cobject*object, unsigned pid)
      {
            if (!object || pid >= object->get_defn()->property_count()) {
                  valid = false;
                  return UINT_MAX;
            }
            auto key = make_pair(object, pid);
            auto found = instance_ids_.find(key);
            if (found != instance_ids_.end()) return found->second;
            const class_type*type = object->get_defn();
            vpiHandle storage = type->property_is_static(pid)
                  ? type->static_property_storage(pid) : nullptr;
            if (storage) {
                  auto shared = static_ids_.find(storage);
                  if (shared != static_ids_.end()) {
                        instance_ids_[key] = shared->second;
                        return shared->second;
                  }
            }
            unsigned idx = (unsigned)properties.size();
            properties.push_back({object, pid, object, {}});
            instance_ids_[key] = idx;
            if (storage) static_ids_[storage] = idx;
            return idx;
      }

      bool active(unsigned idx) const;
      bool element_active(unsigned idx, unsigned elem) const;
      bool member_active(unsigned idx, unsigned member) const;
      bool size_active(unsigned idx, unsigned leaf = 0) const;
      void select_storage_owners();

    private:
      map<pair<vvp_cobject*, unsigned>, unsigned> instance_ids_;
      map<vpiHandle, unsigned> static_ids_;
};

struct Z3Builder {
      Z3_context ctx;
      z3_object_graph_t*graph;

      unsigned property_index(unsigned pid) const
            { return graph ? graph->intern(cobj, pid) : pid; }
      vvp_cobject*object(unsigned idx) const
            { return graph ? graph->properties.at(idx).object : cobj; }
      unsigned local_index(unsigned idx) const
            { return graph ? graph->properties.at(idx).pid : idx; }
      const class_type*type(unsigned idx) const
            { return graph ? object(idx)->get_defn() : defn; }
      // One Z3 bitvector constant per property index/width pair
      struct PropVar {
	    unsigned idx;
	    unsigned width;
	    bool is_real;
	    Z3_ast var;
      };
      vector<PropVar> prop_vars;

      set<unsigned> real_ast_ids;
      map<unsigned, double> real_constants;
      struct RealAffineExpr {
	    Z3_ast variable;
	    double scale;
	    double offset;
      };
      map<unsigned, RealAffineExpr> real_affine;
      map<Z3_ast, constraint_real_bounds_t> real_bounds;
      typedef constraint_real_product_t RealProductExpr;
      map<unsigned, RealProductExpr> real_product_exprs;
      map<Z3_ast, constraint_real_product_interval_t> real_product_bounds;
      map<Z3_ast, vector<double> > real_inside_points;
      // Keep binary64 leaves out of the integral element samplers.
      map<pair<unsigned,unsigned>, Z3_ast> real_elem_vars;
      // Real container element keys in real_elem_vars (dynamic arrays/queues).
      set<pair<unsigned,unsigned> > dynamic_real_elems;
      struct RealIntervalAtom {
	    Z3_ast var;
	    string relation;
	    Z3_ast endpoint;
      };
      map<Z3_ast, RealIntervalAtom> real_interval_atoms;
      map<Z3_ast, pair<Z3_ast, vector<Z3_ast> > > real_point_atoms;
      map<Z3_ast, pair<Z3_ast, Z3_ast> > real_unique_atoms;
      bool collect_real_bounds = true;

      void mark_real(Z3_ast value) {
	    if (value) real_ast_ids.insert(Z3_get_ast_id(ctx, value));
      }
      bool is_real(Z3_ast value) const {
	    return value && real_ast_ids.count(Z3_get_ast_id(ctx, value));
      }
      unsigned real_property(Z3_ast value) const {
	    for (const PropVar&var : prop_vars)
		  if (var.is_real && var.var == value) return var.idx;
	    return UINT_MAX;
      }
      bool is_real_elem(Z3_ast value) const {
	    if (!real_elem_vars.empty() && is_real(value))
		  for (const auto&leaf : real_elem_vars)
			if (leaf.second == value) return true;
	    return false;
      }
      bool real_constant(Z3_ast value, double&number) const {
	    if (!value) return false;
	    map<unsigned, double>::const_iterator it =
		  real_constants.find(Z3_get_ast_id(ctx, value));
	    if (it != real_constants.end()) {
		  number = it->second;
		  return true;
	    }
	    if (Z3_get_sort_kind(ctx, Z3_get_sort(ctx, value))
		  != Z3_BV_SORT || !Z3_is_numeral_ast(ctx, value)) return false;
	    unsigned width = Z3_get_bv_sort_size(ctx, Z3_get_sort(ctx, value));
	    uint64_t bits = 0;
	    if (!width || width > 64 || !Z3_get_numeral_uint64(ctx, value, &bits))
		  return false;
	    bool negative = is_signed(value)
		  && ((bits >> (width - 1)) & 1);
	    if (negative) {
		  uint64_t mask = width == 64 ? UINT64_MAX
			: (UINT64_C(1) << width) - 1;
		  number = -(double)(((~bits) & mask) + 1);
	    } else {
		  number = (double)bits;
	    }
	    return true;
      }

	// One-level scalar members of an object-backed unpacked-struct
	// property ("m:OUTER:MEMBER:WIDTH[:s]"). The pair, rather than the
	// member index alone, is the solver identity because every synthetic
	// struct type numbers its own members from zero.
      struct MemberVar {
	    unsigned outer;
	    unsigned member;
	    unsigned width;
	    Z3_ast var;
      };
      vector<MemberVar> member_vars;

	// Legacy state-only reads through a handle collection. The graph
	// path resolves active element fields to canonical PropVars instead.
      struct QElemVar {
	    unsigned qprop; unsigned elem; unsigned member;
	    unsigned width; Z3_ast var;
      };
      vector<QElemVar> qelem_vars;

      Z3_ast get_qelem_var(unsigned qprop, unsigned elem, unsigned member,
			   unsigned width) {
	    for (auto& v : qelem_vars)
		  if (v.qprop == qprop && v.elem == elem && v.member == member)
			return v.var;
	    char nm[64];
	    snprintf(nm, sizeof(nm), "qm%u_%u_%u", qprop, elem, member);
	    Z3_sort srt = Z3_mk_bv_sort(ctx, width ? width : 32);
	    Z3_ast var = Z3_mk_const(ctx, Z3_mk_string_symbol(ctx, nm), srt);
	    QElemVar qv;
	    qv.qprop = qprop; qv.elem = elem; qv.member = member;
	    qv.width = width ? width : 32; qv.var = var;
	    qelem_vars.push_back(qv);
	    return var;
      }

      const class_type* defn;
      vvp_cobject* cobj;
      const vector<vvp_object_t>*object_vals = nullptr;
      const vector<bool>*prop_active = nullptr;
      // Keep invalid state reads until enclosing guards can exclude them
      // (IEEE 1800-2017 18.5.13 / 1800-2023 18.5.12).
      vector<string> state_errors;
      vector<Z3_ast> side_constraints;
      struct StateCheck {
            Z3_ast error;
            string message;
      };
      vector<StateCheck> state_checks;
      bool nonground_weight_state_checks = false;
      // C7 (Phase 62b): optional optimize handle for soft asserts.
      // When non-null, dist branches emit Z3_optimize_assert_soft per
      // branch with the user-specified weight, biasing the model toward
      // higher-weight values.  The builder also collects pending soft
      // asserts here so the caller can apply them once.
      Z3_optimize opt;
      // C7/I4: pending soft assertions.  `from_soft_kw` distinguishes the
      // explicit `soft` keyword (deterministic preference — should force
      // optimize even if hard constraints are already satisfied) from
      // `dist` branches (probabilistic — bvxor diversity randomizes the
      // pick across branches; early-return on hard satisfaction is OK).
      struct VarRef {
	    // These values are consumed from class_type dependency metadata.
	    enum Kind {
		  PROP = class_type::constraint_dependency_t::PROP,
		  MEMBER = class_type::constraint_dependency_t::MEMBER,
		  ELEM = class_type::constraint_dependency_t::ELEM,
		  SIZE = class_type::constraint_dependency_t::SIZE,
		  MEMBER_ELEM, NESTED_ELEM, PACKED_SLICE
	    } kind;
	    unsigned idx;
	    unsigned leaf;
	    unsigned subleaf;
	    VarRef() : kind(PROP), idx(0), leaf(0), subleaf(0) { }
	    VarRef(Kind k, unsigned i, unsigned l, unsigned s = 0)
	    : kind(k), idx(i), leaf(l), subleaf(s) { }

	    bool operator<(const VarRef&that) const {
		  if (kind != that.kind) return kind < that.kind;
		  if (idx != that.idx) return idx < that.idx;
		  if (leaf != that.leaf) return leaf < that.leaf;
		  return subleaf < that.subleaf;
	    }
	 };
      struct SoftAssert { Z3_ast a; unsigned weight; bool from_soft_kw;
			  std::set<VarRef> refs; size_t priority; };
      vector<SoftAssert> pending_soft;
      size_t preference_order = 0;

	// Preference-producing nodes are parsed once while the hard constraint
	// set is built. Some later feasibility checks reparse the same IR into
	// the existing builder; suppressing side effects there prevents duplicate
	// soft/dist groups while retaining the identical hard expression.
      bool collect_preferences;
      unsigned soft_keyword_depth;

      // A soft constraint (or a dist preference) nested on the right of
      // a constraint implication is active only while every enclosing
      // guard is true. The IR parser is recursive and records soft/dist
      // preferences as side effects, so retain those guards explicitly
      // while parsing the implication RHS.
      vector<Z3_ast> soft_guards;
      Z3_ast guard_soft_assert(Z3_ast assertion) const {
	    for (size_t i = soft_guards.size() ; i-- > 0 ; )
		  assertion = Z3_mk_implies(ctx, soft_guards[i], assertion);
	    return assertion;
      }

      // RANDOM-DIST fix #2 (2023 18.5.3; 2017 18.5.4): a `dist` node's
      // branches, recorded
      // structurally (not just as OR'd hard clauses + soft preferences)
      // so the solver can draw a value with probability proportional to
      // its weight instead of merely preferring the heaviest branch.
      // The subject may be any integral expression. Z3 represents
      // relational/logical expressions as Bool, so the parser converts
      // those subjects back to their SystemVerilog one-bit value before
      // recording the distribution.
      struct DistBranch {
	    unsigned weight;
	    bool is_range;
	    bool range_weight_per_value;
	    unsigned value_width;
	    bool comparison_signed;
	      // A range stores order-preserving coordinates at value_width;
	      // a scalar stores its coerced bit pattern in lo (lo==hi).
	    uint64_t lo, hi;
	      // Ordered-coordinate numerals when value_width exceeds 64.
	    Z3_ast wide_lo, wide_hi;
	    // A non-state weight is evaluated only after its solve-before prefix is
	    // pinned. The integer weight above is then replaced for that draw.
	    Z3_ast weight_expression;
	    bool is_default;
	    Z3_ast default_condition;
      };
      struct RealDistPoint {
	    Z3_ast value;
	    unsigned weight;
      };
      struct RealDistRange {
	    double lower;
	    double upper;
	    unsigned weight;
      };
      struct DistSpec {
            vvp_cobject*rng_owner = nullptr;
            size_t priority = 0;
	    Z3_ast subject;
	    std::vector<Z3_ast> guards;
	    unsigned width;
	    std::set<VarRef> refs;
	    std::set<VarRef> disable_refs;
	    std::vector<DistBranch> branches;
	    std::vector<SoftAssert> fallback;
	    bool exact_supported;
	    bool exact_supported_without_guard;
            bool requires_large_exact;
            bool state_weights;
            bool weight_state_refs = false;
	    bool legacy_range_weights = false;
	    bool disableable;
	    bool real_subject = false;
	    bool real_points_supported = false;
	    std::vector<RealDistPoint> real_points;
	    std::vector<RealDistRange> real_ranges;
      };
      std::vector<DistSpec> dist_specs;

      // M3B-3 (`disable soft <var>`, IEEE 1800-2017 18.5.14.1): keep the
      // complete variable identity. A struct member, array element, array
      // size, and their owning property can share a numeric outer index but
      // are not interchangeable leaves. Disabling an aggregate property is
      // deliberately broader and covers every descendant with that index.
      // IEEE 1800-2017 18.5.14.2 / 1800-2023 18.5.13.2: disable soft
      // discards only lower-priority preferences, including across owners.
      std::map<VarRef, size_t> disabled_soft_refs;
      std::set<VarRef>* collect_refs = nullptr;
      bool collect_refs_only = false;
      bool allow_planner_value_slots = false;
      vvp_cobject*assoc_foreach_key = nullptr;
	// Non-null while expanding a string-key associative foreach.
      const string*assoc_foreach_string_key = nullptr;
	// Current entry of an associative foreach over class or string keys.
      size_t assoc_foreach_pos = SIZE_MAX;
      unsigned assoc_foreach_prop = UINT_MAX;
      bool soft_ref_disabled(const VarRef&ref, size_t priority) const {
	    for (const auto&entry : disabled_soft_refs) {
                  if (entry.second <= priority) continue;
                  const VarRef&disabled = entry.first;
		  if (disabled.kind == ref.kind && disabled.idx == ref.idx
		      && disabled.leaf == ref.leaf
		      && disabled.subleaf == ref.subleaf)
			return true;
		  if (disabled.kind == VarRef::PROP && disabled.idx == ref.idx)
			return true;
                  // Canonical struct members have their own property IDs.
                  // Disabling the containing value still covers those leaves
                  // (2017 18.5.14.2 / 2023 18.5.13.2); class handles do not
                  // establish this value-containment relationship.
                  if (graph && disabled.kind == VarRef::PROP
                      && disabled.idx < graph->properties.size()
                      && ref.idx < graph->properties.size()
                      && type(disabled.idx)->property_base_type(local_index(disabled.idx)).compare(0, 3, "oc:") == 0) {
                        vvp_object_t record;
                        object(disabled.idx)->get_object(local_index(disabled.idx), record, 0);
                        if (record.peek<vvp_cobject>() == object(ref.idx)) return true;
                  }
	    }
	    return false;
      }
      bool any_soft_kw_assert() const {
            for (const auto& s : pending_soft) if (s.from_soft_kw) return true;
            return false;
      }

	// Dynamic-container size variables ("s:N:T", or "s:N:#L:T" for a
	// fixed-array leaf): one 32-bit BV per property and selected leaf.
	// T is either %new/darray-style element type text,
	// or Q<MAX>:<element-type> for a queue (MAX=0 means unbounded).
	// IEEE 1800-2017 18.4 randomizes the size before the elements.
      struct SizeVar {
	    unsigned idx;
	    unsigned leaf;
	    string container_type;
	    Z3_ast var;
      };
      vector<SizeVar> size_vars;

	// Array element variables ("e:N:W:I"): property index, element
	// width, constant element index (IEEE 1800-2017 18.5.8.1
	// iterative constraints over static arrays).
      struct ElemVar {
	    unsigned idx;
	    unsigned width;
	    unsigned elem;
	    unsigned leaf; // Fixed-array leaf containing a queue when nested.
	    bool nested;
	    Z3_ast var;
      };
      vector<ElemVar> elem_vars;
	// Direct references to elements past a container's solved size. Each
	// is a fresh unknown; the solve fails unless every constraint naming
	// it is vacuous in the model (see z3_solve_pass_).
      struct AbsentElem {
	    Z3_ast var;
	    string message;
	    vector<Z3_ast> guards;
      };
      vector<AbsentElem> absent_elems;
	struct DynamicElemRead {
	    Z3_ast var;
	    vector<Z3_ast> guards;
	};
	vector<DynamicElemRead> dynamic_elem_reads;
	// A direct read of an absent element is an evaluation error unless an
	// enclosing constraint guard eliminates the constraint that contains it.
	// Keep the guards with the read: formula independence alone is insufficient
	// (for example, `v[0] <= 1' is true for either value of a missing bit, but
	// still evaluates the out-of-range read).
      vector<Z3_ast> constraint_guards;

	// One selected element of a fixed unpacked array member inside an
	// unpacked-struct property ("a:OUTER:MEMBER:WIDTH:ELEM[:s]").
	// Graph solves canonicalize this to ElemVar; this form retains the same
	// identity for the legacy single-object solver.
      struct MemberElemVar {
	    unsigned outer;
	    unsigned member;
	    unsigned width;
	    unsigned elem;
	    Z3_ast var;
      };
      vector<MemberElemVar> member_elem_vars;

      Z3_ast get_size_var(unsigned idx, const string&dtype,
			 unsigned leaf = 0, bool selected = false) {
	    for (auto& v : size_vars)
		  if (v.idx == idx && v.leaf == leaf) return v.var;
	    char name[32];
	    if (selected)
		  snprintf(name, sizeof(name), "s%u_%u", idx, leaf);
	    else
		  snprintf(name, sizeof(name), "s%u", idx);
	    Z3_sort sort = Z3_mk_bv_sort(ctx, 32);
	    Z3_ast var = Z3_mk_const(ctx, Z3_mk_string_symbol(ctx, name), sort);
	    SizeVar sv; sv.idx = idx; sv.leaf = leaf;
	    sv.container_type = dtype; sv.var = var;
	    size_vars.push_back(sv);
	    return var;
      }

      Z3_ast get_elem_var(unsigned idx, unsigned width, unsigned elem,
			  unsigned leaf = 0, bool nested = false) {
	    for (auto& v : elem_vars)
		  if (v.idx == idx && v.elem == elem && v.leaf == leaf
		      && v.nested == nested) return v.var;
	    char name[64];
	    if (nested) snprintf(name, sizeof(name), "ne%u_%u_%u", idx, leaf, elem);
	    else snprintf(name, sizeof(name), "e%u_%u", idx, elem);
	    Z3_sort sort = Z3_mk_bv_sort(ctx, width ? width : 32);
	    Z3_ast var = Z3_mk_const(ctx, Z3_mk_string_symbol(ctx, name), sort);
	    ElemVar ev; ev.idx = idx; ev.width = width ? width : 32;
	    ev.elem = elem; ev.leaf = leaf; ev.nested = nested; ev.var = var;
	    elem_vars.push_back(ev);
	    return var;
      }

      Z3_ast get_member_elem_var(unsigned outer, unsigned member,
				 unsigned width, unsigned elem) {
	    for (auto&v : member_elem_vars)
		  if (v.outer == outer && v.member == member && v.elem == elem)
			return v.var;
	    char name[64];
	    snprintf(name, sizeof(name), "a%u_%u_%u", outer, member, elem);
	    Z3_sort sort = Z3_mk_bv_sort(ctx, width ? width : 32);
	    Z3_ast var = Z3_mk_const(ctx, Z3_mk_string_symbol(ctx, name), sort);
	    MemberElemVar value = {outer, member, width ? width : 32, elem, var};
	    member_elem_vars.push_back(value);
	    return var;
      }

	// Variables whose SystemVerilog type is signed. Comparisons where
	// a signed variable participates use the signed BV predicates
	// (IEEE 1800-2017 11.8.1; integer literals are signed).
      std::set<Z3_ast> signed_vars;
      bool is_signed(Z3_ast a) const
	    { return signed_vars.find(a) != signed_vars.end(); }

	/* Z3 bitvector sorts do not carry SystemVerilog type metadata, and Z3
	 * hash-conses equal numeral/identity ASTs. Give each occurrence whose type
	 * metadata changes a fresh alias, constrained equal to its raw bits, so
	 * marking that alias cannot contaminate another occurrence of the same AST.
	 * Property/member variables stay unaliased because ordering and write-back
	 * depend on their stable raw identity. */
      std::vector<std::pair<Z3_ast,Z3_ast> > constant_aliases;

	/* Replace occurrence aliases by their raw values when a caller must fold an
	 * item, endpoint, exponent, weight, or guard outside the surrounding
	 * assertion. The assertion parser separately appends alias==raw clauses. */
      Z3_ast resolve_constant_aliases(Z3_ast value) const {
	    if (!value || constant_aliases.empty()) return value;
	    vector<Z3_ast> from;
	    vector<Z3_ast> to;
	    from.reserve(constant_aliases.size());
	    to.reserve(constant_aliases.size());
	    for (const auto& alias : constant_aliases) {
		  from.push_back(alias.first);
		  to.push_back(alias.second);
	    }
	    return Z3_substitute(ctx, value, (unsigned)from.size(),
				 from.data(), to.data());
      }

	// IEEE 1800-2017 11.6.1 expression width. Arithmetic here is
	// built at FULL precision -- an 8-bit add lands in a 9-bit
	// bitvector -- so nothing is lost while the expression is being
	// assembled. What the LRM actually specifies is a truncation to
	// the CONTEXT width, and the context is not known until the
	// comparison the expression feeds is reached. So each AST also
	// carries its SELF-DETERMINED width (max of its operands' , per
	// Table 11-21), which is a property of the expression alone;
	// the comparison takes the max of its two sides and coerces both
	// to exactly that many bits, truncating or extending. An AST
	// with no entry is its own width, which is right for every leaf.
	//
	// Without this, arithmetic was evaluated at the OPERAND width:
	// `a + b == 300' with two 8-bit rand variables wrapped mod 256
	// and came back UNSAT, and `s == a * b' with a 32-bit s solved
	// s to the low 8 bits of the product.
      std::map<Z3_ast,unsigned> sv_wid;
      // Width supplied by an enclosing assignment-like integral cast. A
      // nested cast replaces (and therefore fences) this context while its
      // operand is built.
      unsigned integral_context_width = 0;
      int integral_context_sign = -1; // -1 derives from this expression
      bool integral_typed_mode = false;
      bool strict_ir = false;
      void set_sv(Z3_ast a, unsigned w) { sv_wid[a] = w; }
      unsigned sv_of(Z3_ast a) {
	    std::map<Z3_ast,unsigned>::const_iterator it = sv_wid.find(a);
	    if (it != sv_wid.end()) return it->second;
	    return bv_width_(a);
      }
	// Coerce to exactly `w' bits: truncate the high bits away (the
	// LRM's context truncation) or extend, signed when the value is.
      Z3_ast coerce(Z3_ast a, unsigned w) {
	    unsigned aw = bv_width_(a);
	    if (aw == w) return a;
	    if (aw > w) return Z3_mk_extract(ctx, w - 1, 0, a);
	    return is_signed(a) ? Z3_mk_sign_ext(ctx, w - aw, a)
				: Z3_mk_zero_ext(ctx, w - aw, a);
      }
	// Binary expression propagation first determines one common signedness
	// for both operands. In an unsigned context even a narrower signed
	// operand is zero-extended; consulting that operand's leaf type here
	// would implement two different contexts for one operation.
      Z3_ast coerce_in_context(Z3_ast a, unsigned w, bool signed_context) {
	    unsigned aw = bv_width_(a);
	    if (aw == w) return a;
	    if (aw > w) return Z3_mk_extract(ctx, w - 1, 0, a);
	    return signed_context ? Z3_mk_sign_ext(ctx, w - aw, a)
			  : Z3_mk_zero_ext(ctx, w - aw, a);
      }
      unsigned bv_width_(Z3_ast a) const {
	    Z3_sort s = Z3_get_sort(ctx, a);
	    if (Z3_get_sort_kind(ctx, s) != Z3_BV_SORT) return 1;
	    return Z3_get_bv_sort_size(ctx, s);
      }

	// Dynamic-array foreach templates "(dynforeach P:W[:s] <body>)"
	// (IEEE 1800-2017 18.5.8.2). In the size pass (dyn_sizes null)
	// the body is captured raw and the form contributes `true`; in
	// the element pass (dyn_sizes set to the solved sizes) the body
	// is expanded once per element with the loop token L bound to
	// the element index, and "(delem P:W[:s] <idx>)" references
	// resolve to e:P:W:I element variables.
      struct DynForeach {
	    unsigned pidx;
	    unsigned leaf;
	    bool nested;
	    unsigned ewid;
	    bool esigned;
	    std::string body;
	      // (dynrows ...): a template over the ROWS of a rand dynamic array
	      // of dynamic arrays (row R is leaf R+1).
	    bool rows = false;
      };
      std::vector<DynForeach> dyn_foreach;
      const std::map<std::pair<unsigned,unsigned>,uint64_t>*dyn_sizes = nullptr;
	// Row-size pass: dyn_sizes holds only the outer sizes; (dynrows) bodies
	// expand over those rows, (dynforeach) element templates stay deferred.
      bool row_pass = false;

	// solve...before ordering pairs (IEEE 1800-2017 18.5.10). A
	// selected static-array element and a dynamic-container size are
	// distinct ordering variables, rather than collapsing to their owning
	// property. This preserves directives such as `solve n before a.size'.
      struct OrderRef {
	  enum Kind {
		  PROP = VarRef::PROP, MEMBER = VarRef::MEMBER,
		  ELEM = VarRef::ELEM, SIZE = VarRef::SIZE,
		  MEMBER_ELEM = VarRef::MEMBER_ELEM,
		  NESTED_ELEM = VarRef::NESTED_ELEM,
		  PACKED_SLICE = VarRef::PACKED_SLICE
	    } kind;
	    unsigned idx;
	    unsigned elem;
	    unsigned subelem;
	    OrderRef() : kind(PROP), idx(0), elem(0), subelem(0) { }
	    OrderRef(Kind k, unsigned i, unsigned e, unsigned s = 0)
	    : kind(k), idx(i), elem(e), subelem(s) { }

	    bool operator<(const OrderRef&that) const {
		  if (kind != that.kind) return kind < that.kind;
		  if (idx != that.idx) return idx < that.idx;
		  if (elem != that.elem) return elem < that.elem;
		  return subelem < that.subelem;
	    }
	    bool operator==(const OrderRef&that) const {
		  return kind == that.kind && idx == that.idx
			&& elem == that.elem && subelem == that.subelem;
	    }
      };
      std::vector<std::pair<OrderRef,OrderRef> > order_pairs;

      Z3Builder(Z3_context c, const class_type* d, vvp_cobject* o,
                z3_object_graph_t*g = nullptr)
      : ctx(c), graph(g), defn(d), cobj(o), opt(0), collect_preferences(true),
	soft_keyword_depth(0) {}

      Z3_ast get_prop_var(unsigned idx, unsigned width,
			  bool real_value = false) {
            if (idx == UINT_MAX)
                  return Z3_mk_unsigned_int64(ctx, 0,
                        Z3_mk_bv_sort(ctx, width ? width : 32));
	    for (auto& v : prop_vars)
		  if (v.idx == idx) {
			if (real_value) {
			      v.is_real = true;
			      mark_real(v.var);
			}
			return v.var;
		  }
	    char name[32];
	    snprintf(name, sizeof(name), "p%u", idx);
	    Z3_sort sort = Z3_mk_bv_sort(ctx, width ? width : 32);
	    Z3_symbol sym = Z3_mk_string_symbol(ctx, name);
	    Z3_ast var = Z3_mk_const(ctx, sym, sort);
	    PropVar pv;  pv.idx = idx;  pv.width = width;
	    pv.is_real = real_value;  pv.var = var;
	    prop_vars.push_back(pv);
	    if (real_value) mark_real(var);
	    return var;
      }

      Z3_ast get_member_var(unsigned outer, unsigned member,
			    unsigned width) {
	    for (auto& v : member_vars)
		  if (v.outer == outer && v.member == member) return v.var;
	    char name[48];
	    snprintf(name, sizeof(name), "m%u_%u", outer, member);
	    Z3_sort sort = Z3_mk_bv_sort(ctx, width ? width : 32);
	    Z3_ast var = Z3_mk_const(ctx, Z3_mk_string_symbol(ctx, name), sort);
	    MemberVar mv;
	    mv.outer = outer;
	    mv.member = member;
	    mv.width = width ? width : 32;
	    mv.var = var;
	    member_vars.push_back(mv);
	    return var;
      }

      // Build a Z3 boolean from "1" (true) or "0" (false)
      Z3_ast mk_true()  { return Z3_mk_true(ctx); }
      Z3_ast mk_false() { return Z3_mk_false(ctx); }

	/* Signedness is occurrence metadata, not part of a Z3 bitvector sort.
	 * A fresh alias is collision-free even when the source itself contains an
	 * identity expression such as -(-x); parse_constraint_ir constrains it to
	 * the raw constant, while ground evaluators substitute it directly. */
      Z3_ast tag_signed_constant(Z3_ast raw) {
	    Z3_sort sort = Z3_get_sort(ctx, raw);
	    Z3_ast alias = Z3_mk_fresh_const(ctx, "sv_signed_constant", sort);
	    set_sv(alias, sv_of(raw));
	    signed_vars.insert(alias);
	    constant_aliases.push_back(std::make_pair(alias, raw));
	    return alias;
      }

      Z3_ast tag_real_constant(double value) {
	    Z3_sort sort = Z3_mk_bv_sort(ctx, 64);
	    Z3_ast raw = Z3_mk_unsigned_int64(ctx, z3_real_bits_(value), sort);
	    Z3_ast alias = Z3_mk_fresh_const(ctx, "sv_real_constant", sort);
	    mark_real(alias);
	    real_constants[Z3_get_ast_id(ctx, alias)] = value;
	    constant_aliases.push_back(std::make_pair(alias, raw));
	    return alias;
      }

	/* A cast changes occurrence-local width/sign metadata. Z3 hash-conses
	 * identity extracts/extensions, so tagging `raw' directly could change
	 * another use of the same property or arithmetic AST. Give every cast a
	 * fresh equality-constrained result, just like a signed literal. */
      Z3_ast tag_integral_cast(Z3_ast raw, unsigned width, bool is_signed) {
	    Z3_sort sort = Z3_get_sort(ctx, raw);
	    Z3_ast alias = Z3_mk_fresh_const(ctx, "sv_integral_cast", sort);
	    set_sv(alias, width);
	    if (is_signed) signed_vars.insert(alias);
	    constant_aliases.push_back(std::make_pair(alias, raw));
	    return alias;
      }

      Z3_ast typed_result(Z3_ast raw, unsigned width, bool is_signed) {
	    if (integral_typed_mode)
		  return tag_integral_cast(raw, width, is_signed);
	    set_sv(raw, width);
	    if (is_signed) signed_vars.insert(raw);
	    return raw;
      }
};

static bool enter_typed_binary_context_(IRParser parser, Z3Builder&b,
                                         bool left_result,
                                         unsigned&saved_width,
                                         int&saved_sign,
                                         unsigned&width, bool&sign)
{
      saved_width = b.integral_context_width;
      saved_sign = b.integral_context_sign;
      constraint_integral_type_t left, right;
      if (!infer_constraint_integral_type_(parser, left)
          || !infer_constraint_integral_type_(parser, right)) return false;
      width = left_result ? left.width : max(left.width, right.width);
      if (saved_width > width) width = saved_width;
      sign = saved_sign >= 0 ? saved_sign != 0
            : left_result ? left.sign : left.sign && right.sign;
      b.integral_context_width = width;
      b.integral_context_sign = sign ? 1 : 0;
      return width != 0;
}

static void leave_typed_context_(Z3Builder&b, unsigned width, int sign)
{
      b.integral_context_width = width;
      b.integral_context_sign = sign;
}

// Forward declaration
static Z3_ast build_z3_expr(IRParser&, Z3Builder&, Z3_lbool* = nullptr, bool = false);
static Z3_ast build_z3_atom(IRParser&, Z3Builder&, Z3_lbool* = nullptr, bool = false);
static Z3_lbool state_guard_truth_(Z3Builder&, Z3_ast,
                                  const set<Z3Builder::VarRef>&);
static bool rand_active_(const Z3Builder&, const vector<bool>*, unsigned);
static bool rand_elem_active_(const Z3Builder&, const vector<bool>*,
                              unsigned, unsigned);
static uint64_t cobj_prop_bits(vvp_cobject* cobj, unsigned idx);
static uint64_t cobj_prop_real_bits_(vvp_cobject*cobj, unsigned idx);
static uint64_t cobj_member_bits(vvp_cobject* cobj, unsigned outer,
				 unsigned member);
static uint64_t cobj_member_elem_bits(vvp_cobject*cobj, unsigned outer,
				      unsigned member, unsigned elem);
static uint64_t cobj_elem_bits(vvp_cobject* cobj, unsigned idx, unsigned elem,
                                size_t leaf = 0);
static bool cobj_elem_vec4_(vvp_cobject*cobj, unsigned idx, unsigned elem,
                            vvp_vector4_t&value, size_t leaf = 0);
static bool rand_size_active_(const Z3Builder&, const vector<bool>*,
                              unsigned, unsigned);
static bool rand_nested_elem_active_(const Z3Builder&, const vector<bool>*,
                                     unsigned, unsigned, unsigned);
static uint64_t cobj_qelem_member_bits(vvp_cobject* cobj, unsigned qprop,
				       unsigned elem, unsigned member);
static uint64_t cobj_darray_size(vvp_cobject* cobj, unsigned idx,
				 size_t leaf = 0);

/* Leaf addressing of a container property. A fixed array of queues has one
 * queue per fixed word (the leaf). A rand dynamic array of dynamic arrays has
 * the outer array at leaf 0 and row R at leaf R+1, so the fixed-leaf element
 * and size machinery serves its rows unchanged. */
static void get_leaf_object_(vvp_cobject*cobj, unsigned idx, size_t leaf,
			     vvp_object_t&out)
{
      if (cobj->get_defn()->property_is_dyn2(idx)) {
	    vvp_object_t outer;
	    cobj->get_object(idx, outer, 0);
	    if (leaf == 0) { out = outer; return; }
	    out = vvp_object_t();
	    vvp_darray*rows = outer.peek<vvp_darray>();
	    if (rows && leaf - 1 < rows->get_size())
		  rows->get_word((unsigned)(leaf - 1), out);
	    return;
      }
      cobj->get_object(idx, out, leaf);
}

static void set_leaf_object_(vvp_cobject*cobj, unsigned idx, size_t leaf,
			     const vvp_object_t&obj)
{
      if (leaf > 0 && cobj->get_defn()->property_is_dyn2(idx)) {
	    vvp_object_t outer;
	    cobj->get_object(idx, outer, 0);
	    vvp_darray*rows = outer.peek<vvp_darray>();
	    if (rows && leaf - 1 < rows->get_size())
		  rows->set_word((unsigned)(leaf - 1), obj);
	    return;
      }
      cobj->set_object(idx, obj, leaf);
}
static bool vec4_to_uint64_(const vvp_vector4_t&value, uint64_t&bits);

static bool vec4_is_two_state_(const vvp_vector4_t&value)
{
      for (unsigned bit = 0; bit < value.size(); ++bit)
            if (value.value(bit) != BIT4_0 && value.value(bit) != BIT4_1)
                  return false;
      return true;
}

/* Ground a two-state state value as a constant of the given bit-vector
 * width, zero-extended or truncated like Z3_mk_unsigned_int64, at any width
 * (IEEE 1800-2017/2023 18.3). X/Z still fails. */
static bool vec4_to_bv_const_(Z3_context ctx, const vvp_vector4_t&value,
			      unsigned width, Z3_ast&out)
{
      if (value.size() == 0 || width == 0 || !vec4_is_two_state_(value))
	    return false;
      std::unique_ptr<bool[]> bits(new bool[width]);
      for (unsigned bit = 0; bit < width; ++bit)
	    bits[bit] = bit < value.size() && value.value(bit) == BIT4_1;
      out = Z3_mk_bv_numeral(ctx, width, bits.get());
      return true;
}

/* Add the XOR-distance diversity objective for one variable. A 64-bit
 * target zero-extended to a wider variable steers the objective to the
 * feasible value with the smallest upper bits, so a wide variable would never
 * vary; a full-width objective is correct but makes the optimizer very slow.
 * Wider variables therefore minimize the distance of their top and bottom
 * 64-bit slices to a random full-width target. */
static void z3_minimize_diversity_(Z3_context ctx, Z3_optimize opt,
				   Z3_ast var, unsigned width,
				   uint64_t low_bits,
				   const vvp_vector4_t&full = vvp_vector4_t())
{
      Z3_ast target;
      if (width <= 64 || !vec4_to_bv_const_(ctx, full, width, target)) {
	    target = Z3_mk_unsigned_int64(ctx, low_bits, Z3_mk_bv_sort(ctx, width));
	    Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx, var, target));
	    return;
      }
      Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
	    Z3_mk_extract(ctx, width - 1, width - 64, var),
	    Z3_mk_extract(ctx, width - 1, width - 64, target)));
      Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
	    Z3_mk_extract(ctx, 63, 0, var), Z3_mk_extract(ctx, 63, 0, target)));
}

/* Object reads must retain identity, not property_object::get_vec4's
 * intentional nullness view (IEEE 1800-2017/2023 8.4, 11.4.5, 18.4).
 * A null final handle is a value; a null owner or invalid index is an error. */
enum constraint_handle_failure_t {
      HANDLE_FAILURE_NONE,
      HANDLE_FAILURE_STRUCTURAL,
      HANDLE_FAILURE_ACCESS
};

static bool constraint_object_property_(vvp_cobject*owner, unsigned pid,
      vvp_object_t&value, string&error, uint64_t word = 0,
      bool class_only = true,
      constraint_handle_failure_t*failure = nullptr)
{
      if (!owner) {
            error = "null/non-class constraint object owner";
            if (failure) *failure = HANDLE_FAILURE_ACCESS;
      }
      else {
            const class_type*type = owner->get_defn();
            if (pid >= type->property_count()
                || word >= type->property_array_size(pid)
                || (type->property_base_type(pid) != "o"
                    && (class_only || type->property_base_type(pid).compare(0, 3, "oc:") != 0)))
                  {
                        error = "invalid class-handle property metadata";
                        if (failure) *failure = HANDLE_FAILURE_STRUCTURAL;
                  }
            else {
                  owner->get_object(pid, value, word);
                  return true;
            }
      }
      return false;
}

static bool constraint_object_element_(vvp_cobject*owner, unsigned pid,
      uint64_t index, vvp_object_t&value, string&error,
      constraint_handle_failure_t*failure = nullptr)
{
      if (!owner || pid >= owner->get_defn()->property_count()) {
            error = "invalid constraint object collection owner";
            if (failure) *failure = owner ? HANDLE_FAILURE_STRUCTURAL
                                          : HANDLE_FAILURE_ACCESS;
            return false;
      }
      const class_type*type = owner->get_defn();
      const string&base = type->property_base_type(pid);
      if (base == "o")
            return constraint_object_property_(owner, pid, value, error, index,
                                               true, failure);
      if (base == "Mo") {
            vvp_object_t collection;
            owner->get_object(pid, collection, 0);
            vvp_assoc_base*assoc = collection.peek<vvp_assoc_base>();
            if (!assoc || index > UINT_MAX) {
                  error = "invalid class-handle associative array metadata";
                  if (failure) *failure = HANDLE_FAILURE_STRUCTURAL;
                  return false;
            }
            for (size_t position = 0; position < assoc->size(); ++position) {
                  int key_kind = -1;
                  string string_key;
                  const vvp_object*object_key = nullptr;
                  vvp_vector4_t key;
                  vvp_object_t element;
                  if (!assoc->peek_entry_identity(position, key_kind,
                        string_key, object_key, key, element)) break;
                  uint64_t key_value = 0;
                  if (key_kind == 2 && vec4_to_uint64_(key, key_value)
                      && key_value == index) {
                        value = element;
                        return true;
                  }
            }
            error = "associative class-handle constraint key does not exist";
            if (failure) *failure = HANDLE_FAILURE_ACCESS;
            return false;
      }
      if ((base != "Do" && base != "Qo")
          || type->property_array_size(pid) != 1) {
            error = "unsupported class-handle collection metadata";
            if (failure) *failure = HANDLE_FAILURE_STRUCTURAL;
            return false;
      }
      vvp_object_t collection;
      owner->get_object(pid, collection, 0);
      vvp_darray*array = collection.peek<vvp_darray>();
      if (!array || index >= array->get_size() || index > UINT_MAX) {
            error = "out-of-bounds class-handle constraint index";
            if (failure) *failure = HANDLE_FAILURE_ACCESS;
            return false;
      }
      array->get_word((unsigned)index, value);
      return true;
}

static Z3_ast scalar_property_ref_(Z3Builder&b, unsigned idx,
                                    unsigned width, bool sflag)
{
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {Z3Builder::VarRef::PROP, idx, 0};
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
      // IEEE 1800-2017 18.3/18.5.9 and 1800-2023 18.3/18.5.8:
      // state operands are fixed for this call. Ground them before expanding
      // operators such as power, while retaining source refs above for soft
      // priority and guards. Actual active aliases remain solver variables.
      if (b.graph && idx < b.graph->properties.size() && !b.graph->active(idx)) {
            vvp_vector4_t data;
            b.object(idx)->get_vec4(b.local_index(idx), data);
            Z3_ast value;
            if (!vec4_to_bv_const_(b.ctx, data, width, value)) {
                  b.state_checks.push_back({Z3_mk_true(b.ctx),
                        "X/Z value in constraint guard (IEEE 1800-2017/2023 18.3)"});
                  value = Z3_mk_unsigned_int64(b.ctx, 0,
                                               Z3_mk_bv_sort(b.ctx, width));
            }
            return sflag ? b.tag_signed_constant(value) : value;
      }
      Z3_ast var = b.get_prop_var(idx, width);
      if (sflag) b.signed_vars.insert(var);
      return var;
}

static Z3_ast scalar_real_property_ref_(Z3Builder&b, unsigned idx)
{
      const unsigned width = 64;
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {Z3Builder::VarRef::PROP, idx, 0};
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only) {
	    Z3_ast zero = Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    b.mark_real(zero);
	    return zero;
      }
      if (b.graph && idx < b.graph->properties.size()
	  && !b.graph->active(idx)) {
	    vvp_cobject*owner = b.object(idx);
	    if (!owner) {
		  b.state_errors.push_back("missing real constraint property owner");
		  return b.mk_true();
	    }
	    double value = owner->get_real(b.local_index(idx));
	    Z3_ast constant = Z3_mk_unsigned_int64(
		  b.ctx, z3_real_bits_(value), Z3_mk_bv_sort(b.ctx, width));
	    b.mark_real(constant);
	    b.real_constants[Z3_get_ast_id(b.ctx, constant)] = value;
	    return constant;
      }
      return b.get_prop_var(idx, width, true);
}


// Parse "p:N:W[:s]" — returns Z3 bitvector variable
static Z3_ast parse_prop(IRParser&, Z3Builder& b, const string& tok)
{
      const char* s = tok.c_str() + 2; // skip "p:"
      unsigned idx = (unsigned)atoi(s);
      while (*s && *s != ':') ++s;
      unsigned width = 32;
      if (*s == ':') { width = (unsigned)atoi(s + 1); ++s; }
      while (*s && *s != ':') ++s;
      bool sflag = (*s == ':' && s[1] == 's');
      bool real_value = (*s == ':' && s[1] == 'r' && s[2] == 0);
      if (real_value && width != 64) {
	    b.state_errors.push_back("invalid binary64 constraint property width");
	    return b.mk_true();
      }
      // g: is emitted only by state-foreach expansion against this graph.
      if (tok[0] == 'g') {
            if (!b.graph || idx >= b.graph->properties.size() || !width) {
                  b.state_errors.push_back("invalid canonical constraint property");
                  return b.mk_true();
            }
	  } else idx = b.property_index(idx);
      if (real_value) return scalar_real_property_ref_(b, idx);
      return scalar_property_ref_(b, idx, width, sflag);
}

// Parse "u:PROPERTY:OFFSET:WIDTH:PARENT_WIDTH" as a selected packed
// class-property slice. The order identity is the slice, while Z3 shares the
// parent property's bitvector with ordinary constraint references.
static Z3_ast parse_packed_slice(IRParser&, Z3Builder&b, const string&tok)
{
      auto invalid = [&]() -> Z3_ast {
	    b.state_errors.push_back("invalid packed-property solve-before slice");
	    return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, 1));
      };
      unsigned long fields[4];
      const char*text = tok.c_str() + 2;
      for (unsigned i = 0; i < 4; ++i) {
	    errno = 0;
	    char*end = nullptr;
	    fields[i] = strtoul(text, &end, 10);
	    if (end == text || errno == ERANGE || fields[i] > UINT_MAX
		  || (i < 3 && *end != ':') || (i == 3 && *end != 0))
		  return invalid();
	    text = i < 3 ? end + 1 : end;
      }
      unsigned local = (unsigned)fields[0];
      unsigned offset = (unsigned)fields[1];
      unsigned width = (unsigned)fields[2];
      unsigned parent_width = (unsigned)fields[3];
      if (!width || width > 64 || !parent_width
	  || offset >= parent_width || width > parent_width - offset)
	  return invalid();
      unsigned idx = b.property_index(local);
      const class_type*type = b.type(idx);
      unsigned actual_width = type && local < type->property_count()
	    ? type->property_vec4_width(local) : 0;
      if (!type || actual_width != parent_width
	  || !type->property_is_rand(local)
	  || type->property_is_randc(local)) return invalid();

      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {Z3Builder::VarRef::PACKED_SLICE,
		  idx, offset, width};
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(b.ctx, 0,
		  Z3_mk_bv_sort(b.ctx, width));

      Z3_ast parent;
      if (b.graph && idx < b.graph->properties.size()
	  && !b.graph->active(idx)) {
	    vvp_vector4_t data;
	    b.object(idx)->get_vec4(b.local_index(idx), data);
	    if (!vec4_to_bv_const_(b.ctx, data, parent_width, parent)) {
		  b.state_errors.push_back(
			"X/Z value in inactive packed constraint property");
		  parent = Z3_mk_unsigned_int64(b.ctx, 0,
			Z3_mk_bv_sort(b.ctx, parent_width));
	    }
      } else {
	    parent = b.get_prop_var(idx, parent_width);
      }
      return Z3_mk_extract(b.ctx, offset + width - 1, offset, parent);
}

// Parse "m:OUTER:MEMBER:WIDTH[:s]" -- one scalar member of an unpacked
// struct class property.
static Z3_ast parse_member(IRParser&, Z3Builder& b, const string& tok)
{
      const char*s = tok.c_str() + 2;
      unsigned outer = (unsigned)atoi(s);
      while (*s && *s != ':') ++s;
      if (*s == ':') ++s;
      unsigned member = (unsigned)atoi(s);
      while (*s && *s != ':') ++s;
      unsigned width = 32;
      if (*s == ':') { width = (unsigned)atoi(s + 1); ++s; }
      while (*s && *s != ':') ++s;
      bool sflag = (*s == ':' && s[1] == 's');
      if (b.graph) {
            vvp_object_t value;
            b.cobj->get_object(outer, value, 0);
            unsigned idx = b.graph->intern(value.peek<vvp_cobject>(), member);
            return scalar_property_ref_(b, idx, width, sflag);
      }
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {
		  Z3Builder::VarRef::MEMBER, outer, member
	    };
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
      Z3_ast var = b.get_member_var(outer, member, width);
      if (sflag) b.signed_vars.insert(var);
      return var;
}

static Z3_ast mk_free_bv(Z3Builder& b, unsigned wid);

/* Resolve a constraint property path such as `outer.inner' to its live
 * canonical solver property. Intermediate components are rand class handles;
 * the final component is the property being constrained. */
static bool resolve_constraint_property_path_(Z3Builder&b,
					       const string&path,
					       unsigned&idx)
{
      vector<unsigned> properties;
      istringstream input(path);
      string part;
      while (getline(input, part, '.')) {
	    if (part.empty()) return false;
	    errno = 0;
	    char*end = nullptr;
	    unsigned long value = strtoul(part.c_str(), &end, 10);
	    if (end == part.c_str() || *end || errno == ERANGE || value > UINT_MAX)
		  return false;
	    properties.push_back((unsigned)value);
      }
      if (properties.empty()) return false;
      if (properties.size() == 1) {
	    idx = b.property_index(properties.front());
	    return true;
      }
      if (!b.cobj) return false;
      vvp_cobject*owner = b.cobj;
      string error;
      for (size_t pos = 0; owner && pos + 1 < properties.size(); ++pos) {
	    vvp_object_t handle;
	    if (!constraint_object_property_(owner, properties[pos], handle,
					     error, 0, true)) {
		  owner = nullptr;
		  break;
	    }
	    owner = handle.peek<vvp_cobject>();
      }
      if (!owner || !owner->get_defn()
	  || properties.back() >= owner->get_defn()->property_count()) {
	    b.state_errors.push_back(error.empty()
		  ? "null/invalid nested constraint array owner" : error);
	    return false;
      }
      idx = b.graph ? b.graph->intern(owner, properties.back())
		    : properties.back();
      return true;
}

// Parse "s:N:T" or "s:N:#L:T" -- returns one container's 32-bit size.
static Z3_ast parse_size(Z3Builder& b, const string& tok,
			 unsigned*idx_out = nullptr)
{
      auto invalid = [&]() -> Z3_ast {
	    b.state_errors.push_back("invalid indexed queue size token");
	    return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, 32));
      };
      const char*s = tok.c_str() + 2;
      char*end = nullptr;
      errno = 0;
      unsigned long property = strtoul(s, &end, 10);
      if (end == s || errno == ERANGE || (*end != ':' && *end != '.')
	  || property > UINT_MAX) return invalid();
      vector<unsigned> property_path(1, (unsigned)property);
      while (*end == '.') {
	    s = end + 1;
	    errno = 0;
	    unsigned long next = strtoul(s, &end, 10);
	    if (end == s || errno == ERANGE || *end != ':' || next > UINT_MAX)
		  return invalid();
	    property_path.push_back((unsigned)next);
      }
	unsigned idx = property_path.back();
	s = end + 1;
      unsigned leaf = 0;
      bool selected = false;
      if (*s == '#') {
	    selected = true;
	    errno = 0;
	    unsigned long leaf_value = strtoul(s + 1, &end, 10);
	    if (end == s + 1 || errno == ERANGE || *end != ':'
		|| leaf_value > UINT_MAX)
		  return invalid();
	    leaf = (unsigned)leaf_value;
	    s = end + 1;
      }
      string dtype = *s ? string(s) : string("v32");
      bool row_leaf = selected && dtype.size() > 1 && dtype[0] == 'R';
      if (row_leaf) {
	      // s:P:#R:<inner element type>: the size of one row of a rand
	      // dynamic array of dynamic arrays. The row must exist (after the
	      // outer size pass); before that the size is not yet meaningful.
	    unsigned prop = b.property_index(idx);
	    const class_type*type = b.type(prop);
	    unsigned local = b.local_index(prop);
	    if (!b.cobj || !type || local >= type->property_count()
		|| !type->property_is_dyn2(local) || leaf == 0)
		  return invalid();
	    if (!b.dyn_sizes && !b.row_pass) {
		    // Outer-size pass: the rows do not exist yet.
		  if (idx_out) *idx_out = prop;
		  return mk_free_bv(b, 32);
	    }
	    uint64_t rows = cobj_darray_size(b.object(prop), local, 0);
	    if (b.dyn_sizes) {
		  auto found = b.dyn_sizes->find(make_pair(prop, 0u));
		  if (found != b.dyn_sizes->end()) rows = found->second;
	    }
	    if (leaf - 1 >= rows) return invalid();
	    dtype = dtype.substr(1);
	    idx = prop;
	    if (idx_out) *idx_out = idx;
	    if (b.collect_refs) {
		  Z3Builder::VarRef ref = {Z3Builder::VarRef::SIZE, idx, leaf};
		  b.collect_refs->insert(ref);
	    }
	    if (b.collect_refs_only)
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, 32));
	    return b.get_size_var(idx, dtype, leaf, true);
      }
      if (selected) {
	    const char*max_text = dtype.c_str() + 1;
	    char*max_end = nullptr;
	    if (dtype[0] != 'Q') return invalid();
	    errno = 0;
	    (void)strtoull(max_text, &max_end, 10);
	    if (max_end == max_text || errno == ERANGE || *max_end != ':')
		  return invalid();
	    const char*elem = max_end + 1;
	    if (*elem == 's') ++elem;
	    if (*elem != 'b' && *elem != 'v') return invalid();
	    ++elem;
	    char*width_end = nullptr;
	    errno = 0;
	    unsigned long width = strtoul(elem, &width_end, 10);
	    if (width_end == elem || errno == ERANGE || *width_end || width == 0
		|| width > UINT_MAX) return invalid();
      }
      if (selected && (!b.cobj || !b.cobj->get_defn()
	  || idx >= b.cobj->get_defn()->property_count()
	  || b.cobj->get_defn()->property_dimensions(idx).empty()
	  || leaf >= b.cobj->get_defn()->property_array_size(idx)
	  || b.cobj->get_defn()->property_base_type(idx).empty()
	  || b.cobj->get_defn()->property_base_type(idx)[0] != 'Q'
	  || dtype.empty() || dtype[0] != 'Q')) return invalid();
	if (property_path.size() == 1) {
	      idx = b.property_index(idx);
	} else {
	      vvp_cobject*owner = b.cobj;
	      string path_error;
	      for (size_t pos = 0; owner && pos + 1 < property_path.size(); ++pos) {
		    vvp_object_t handle;
		    if (!constraint_object_property_(owner, property_path[pos],
		    handle, path_error, 0, false)) {
			  owner = nullptr;
			  break;
		    }
		    owner = handle.peek<vvp_cobject>();
	      }
	      if (!owner || !owner->get_defn()
		  || idx >= owner->get_defn()->property_count()) {
		    b.state_errors.push_back(path_error.empty()
			  ? "null/invalid nested constraint array owner" : path_error);
		    return Z3_mk_unsigned_int64(b.ctx, 0,
			  Z3_mk_bv_sort(b.ctx, 32));
	      }
	      idx = b.graph ? b.graph->intern(owner, idx) : idx;
	}
      if (idx_out) *idx_out = idx;
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {Z3Builder::VarRef::SIZE, idx, leaf};
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, 32));
      return b.get_size_var(idx, dtype, leaf, selected);
}

static bool z3_real_container_type_(const string&base)
{
      return base.size() >= 2
	    && (base[0] == 'D' || base[0] == 'Q')
	    && (base[1] == 'r' || base[1] == 'f');
}

static bool cobj_real_elem_get_(vvp_cobject*cobj, unsigned pid,
                                unsigned elem, double&value)
{
      value = 0.0;
      if (!cobj) return false;
      vvp_object_t collection;
      cobj->get_object(pid, collection, 0);
      if (vvp_queue_real*queue = collection.peek<vvp_queue_real>()) {
	    if (elem >= queue->get_size()) return false;
	    queue->get_word(elem, value);
	    return true;
      }
      if (vvp_darray_real*array = collection.peek<vvp_darray_real>()) {
	    if (elem >= array->get_size()) return false;
	    array->get_word(elem, value);
	    return true;
      }
      return false;
}

static Z3_ast z3_real_elem_var_(Z3Builder&b, unsigned idx, unsigned elem,
                                bool dynamic)
{
      auto entry = b.real_elem_vars.emplace(make_pair(idx, elem), nullptr);
      if (entry.second) {
	    char name[48];
	    snprintf(name, sizeof(name), "re%u_%u", idx, elem);
	    entry.first->second = Z3_mk_const(b.ctx,
		  Z3_mk_string_symbol(b.ctx, name), Z3_mk_bv_sort(b.ctx, 64));
	    b.mark_real(entry.first->second);
	    if (dynamic) b.dynamic_real_elems.insert(make_pair(idx, elem));
      } else if (dynamic) {
	    b.dynamic_real_elems.insert(make_pair(idx, elem));
      }
      return entry.first->second;
}

/* Read the current binary64 value of a fixed unpacked-array leaf. The key
 * is the canonical property and flattened index used by integral e: leaves.
 * Do not register an integral ElemVar for a real state read. */
static Z3_ast fixed_real_leaf_(Z3Builder&b, unsigned idx, unsigned leaf,
                               unsigned width)
{
      if (b.collect_refs_only) return b.tag_real_constant(0.0);
      vvp_cobject*owner = b.graph && idx >= b.graph->properties.size()
	    ? nullptr : b.object(idx);
      const class_type*type = owner ? owner->get_defn() : nullptr;
      unsigned pid = owner ? b.local_index(idx) : UINT_MAX;
      if (width != 64 || !type || pid >= type->property_count()
	  || type->property_base_type(pid) != "r"
	  || type->property_dimensions(pid).empty()
	  || leaf >= type->property_array_size(pid)) {
	    b.state_errors.push_back("invalid fixed real-array state leaf in constraint");
	    return b.tag_real_constant(0.0);
      }
      // State reads are equality-pinned by tag_real_constant, including
      // disabled leaves and leaves omitted by an explicit selection.
      if (!rand_elem_active_(b, b.prop_active, idx, leaf))
	    return b.tag_real_constant(owner->get_real(pid, leaf));
      auto entry = b.real_elem_vars.emplace(make_pair(idx, leaf), nullptr);
      if (entry.second) {
	    char name[48];
	    snprintf(name, sizeof(name), "re%u_%u", idx, leaf);
	    entry.first->second = Z3_mk_const(b.ctx,
		  Z3_mk_string_symbol(b.ctx, name), Z3_mk_bv_sort(b.ctx, 64));
	    b.mark_real(entry.first->second);
      }
      return entry.first->second;
}

// Parse "e:N:W:I[:s|:r]" -- returns the selected array element.
static Z3_ast parse_elem(IRParser&, Z3Builder& b, const string& tok)
{
      const char*s = tok.c_str() + 2; // skip "e:"
	const char*path_end = strchr(s, ':');
	if (!path_end) {
	      b.state_errors.push_back("invalid dynamic-array element property path");
	      return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, 32));
	}
	string property_path(s, path_end - s);
	unsigned idx = 0;
	if (!resolve_constraint_property_path_(b, property_path, idx)) {
	      b.state_errors.push_back("invalid dynamic-array element property path");
	      return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, 32));
	}
	s = path_end;
      unsigned width = 32;
      if (*s == ':') { width = (unsigned)atoi(s + 1); ++s; }
      while (*s && *s != ':') ++s;
      unsigned elem = 0;
      if (*s == ':') { elem = (unsigned)atoi(s + 1); ++s; }
      while (*s && *s != ':') ++s;
      bool sflag = (*s == ':' && s[1] == 's');
      bool real_leaf = strcmp(s, ":r") == 0;
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {Z3Builder::VarRef::ELEM, idx, elem};
	    b.collect_refs->insert(ref);
      }
      if (real_leaf) return fixed_real_leaf_(b, idx, elem, width);
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
      if (b.collect_preferences
	  && !rand_elem_active_(b, b.prop_active, idx, elem)) {
	    vvp_vector4_t value;
	    if (!cobj_elem_vec4_(b.object(idx), b.local_index(idx), elem, value)
		|| value.size() != width || !vec4_is_two_state_(value))
		  b.state_checks.push_back({Z3_mk_true(b.ctx),
			"unknown or invalid fixed-array state element in constraint"});
      }
      Z3_ast var = b.get_elem_var(idx, width, elem);
      if (sflag) b.signed_vars.insert(var);
      return var;
}

// Parse "a:OUTER:MEMBER:WIDTH:ELEM[:s]" -- one selected element of an
// unpacked array member in an unpacked-struct class property.
static Z3_ast parse_member_elem(IRParser&, Z3Builder&b, const string&tok)
{
      const char*s = tok.c_str() + 2;
      auto parse_number = [&](unsigned&value) {
	    errno = 0;
	    char*end = nullptr;
	    unsigned long number = strtoul(s, &end, 10);
	    if (end == s || errno == ERANGE || number > UINT_MAX) return false;
	    value = (unsigned)number;
	    s = end;
	    return true;
      };
      auto parse_colon = [&]() {
	    if (*s != ':') return false;
	    ++s;
	    return true;
      };
      unsigned outer = 0, member = 0, width = 0, first = 0;
	if (!parse_number(outer) || !parse_colon() || !parse_number(member)
	  || !parse_colon() || !parse_number(width) || width == 0
	  || !parse_colon() || !parse_number(first)) {
	    b.state_errors.push_back("malformed unpacked-struct member-array element");
	    return b.mk_true();
      }
      unsigned elem = first, leaf = 0;
      bool nested = false;
      if (*s == ':') {
	    errno = 0;
	    char*end = nullptr;
	    unsigned long second = strtoul(s + 1, &end, 10);
	    if (end != s + 1 && errno != ERANGE && second <= UINT_MAX) {
		  if (first == UINT_MAX) {
			b.state_errors.push_back("invalid nested struct-array row");
			return b.mk_true();
		  }
		  nested = true;
		  leaf = first + 1;
		  elem = (unsigned)second;
		  s = end;
	    }
      }
      bool sflag = (*s == ':' && s[1] == 's' && s[2] == 0);
      if (*s != 0 && !sflag) {
	    b.state_errors.push_back("malformed unpacked-struct member-array element");
	    return b.mk_true();
      }
      if (nested && !b.graph) {
	    b.state_errors.push_back(
		  "nested unpacked-struct array constraints require object-graph randomization");
	    return b.mk_true();
      }
      if (b.graph) {
	    vvp_object_t value;
	    b.cobj->get_object(outer, value, 0);
	    vvp_cobject*owner = value.peek<vvp_cobject>();
	    if (!owner || member >= owner->get_defn()->property_count()
		|| (nested && !owner->get_defn()->property_is_dyn2(member))) {
		  b.state_errors.push_back("invalid unpacked-struct member-array storage");
		  return b.mk_true();
	    }
	    unsigned idx = b.graph->intern(owner, member);
	    if (b.collect_refs) {
		  Z3Builder::VarRef ref = nested
			? Z3Builder::VarRef{Z3Builder::VarRef::NESTED_ELEM,
					    idx, leaf, elem}
			: Z3Builder::VarRef{Z3Builder::VarRef::ELEM, idx, elem};
		  b.collect_refs->insert(ref);
	    }
	    if (b.collect_refs_only)
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    vvp_vector4_t data;
	    if (!cobj_elem_vec4_(owner, member, elem, data, leaf)) {
		  b.state_errors.push_back("invalid unpacked-struct member-array element");
		  return b.mk_true();
	    }
	    bool active = nested
		  ? rand_nested_elem_active_(b, b.prop_active, idx, leaf, elem)
		  : b.graph->element_active(idx, elem);
	    if (!active) {
		  Z3_ast ground;
		  if (!vec4_to_bv_const_(b.ctx, data, width, ground)) {
			b.state_errors.push_back(
			      "X/Z value in constraint guard "
			      "(IEEE 1800-2017/2023 18.3)");
			ground = Z3_mk_unsigned_int64(
			      b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
		  }
		  return sflag ? b.tag_signed_constant(ground) : ground;
	    }
	    Z3_ast var = b.get_elem_var(idx, width, elem, leaf, nested);
	    if (sflag) b.signed_vars.insert(var);
	    return var;
      }
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = {
		  Z3Builder::VarRef::MEMBER_ELEM, outer, member, elem
	    };
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
      Z3_ast var = b.get_member_elem_var(outer, member, width, elem);
      if (sflag) b.signed_vars.insert(var);
      return var;
}

/* Parse x:I.J.P:W:E[:s] or x:I.J.P:W:d:E[:s]. I.J is a live class-object
 * property path; P is the terminal array property. Resolve it before
 * interning P so aliases, activity, randc history and write-back share the
 * owning object's canonical element variable. */
static Z3_ast parse_nested_elem(Z3Builder&b, const string&tok)
{
      const char*p = tok.c_str() + 2;
      vector<unsigned> path;
      while (*p) {
	    char*end = nullptr;
	    unsigned long idx = strtoul(p, &end, 10);
	    if (end == p || idx > UINT_MAX) break;
	    path.push_back((unsigned)idx);
	    p = end;
	    if (*p == '.') { ++p; continue; }
	    break;
      }
      char*end = nullptr;
      unsigned long width_ul = 0;
      unsigned long elem_ul = ULONG_MAX;
      unsigned long row_ul = ULONG_MAX;
      bool dynamic_element = false;
      bool dynamic_nested_element = false;
      bool fields_ok = *p == ':';
      if (fields_ok) {
	    const char*field = p + 1;
	    width_ul = strtoul(field, &end, 10);
	    fields_ok = end != field && *end == ':';
	    p = end;
      }
      if (fields_ok) {
	    const char*field = p + 1;
	    if (*field == 'd' && field[1] == 'd' && field[2] == ':') {
		  dynamic_nested_element = true;
		  field += 3;
		  row_ul = strtoul(field, &end, 10);
		  fields_ok = end != field && *end == ':'
			&& row_ul < UINT_MAX;
		  if (fields_ok) field = end + 1;
	    } else if (*field == 'd' && field[1] == ':') {
		  dynamic_element = true;
		  field += 2;
	    }
	    if (fields_ok) {
		  elem_ul = strtoul(field, &end, 10);
		  fields_ok = end != field && (*end == 0 || *end == ':');
		  p = end;
	    }
      }
      bool sflag = fields_ok && *p == ':' && p[1] == 's';
      if (sflag) p += 2;
      bool state_read = fields_ok && *p == ':' && p[1] == 't' && p[2] == 0;
      bool suffix_ok = fields_ok && (*p == 0 || state_read);
      unsigned width = width_ul <= UINT_MAX ? (unsigned)width_ul : 0;

      vvp_cobject*owner = b.cobj;
      string error;
      if (!b.graph || path.size() < 2 || width_ul > UINT_MAX
	  || !width
	    || elem_ul > UINT_MAX || !suffix_ok
	    || (dynamic_nested_element && row_ul >= UINT_MAX)) {
	    error = "invalid nested fixed-array constraint metadata";
      } else {
	    for (size_t pos = 0; owner && pos + 1 < path.size(); ++pos) {
		  vvp_object_t nested;
		  if (!constraint_object_property_(owner, path[pos], nested,
			error, 0, true)) break;
		  owner = nested.peek<vvp_cobject>();
	    }
	    if (error.empty() && !owner)
		  error = "null nested constraint object owner";
      }
      unsigned idx = UINT_MAX;
      if (error.empty()) {
	    unsigned pid = path.back();
	    if (pid >= owner->get_defn()->property_count()) {
		  error = "invalid nested array constraint property";
	    } else if (dynamic_nested_element) {
		  if (!owner->get_defn()->property_is_dyn2(pid)) {
			error = "invalid nested dynamic-array-of-arrays constraint property";
		  } else {
			  idx = b.graph->intern(owner, pid);
		  }
	    } else if (dynamic_element) {
		  const string&base_type =
			owner->get_defn()->property_base_type(pid);
		  if (base_type.empty()
		      || (base_type[0] != 'D' && base_type[0] != 'Q')) {
			error = "invalid nested dynamic-array constraint property";
		  } else {
			  idx = b.graph->intern(owner, pid);
		  }
	    } else if (elem_ul >= owner->get_defn()->property_array_size(pid)) {
		  error = "invalid nested fixed-array constraint element";
	    } else {
		  vvp_vector4_t current;
		  owner->get_vec4(pid, current, (unsigned)elem_ul);
		  if (current.size() != width)
			error = "invalid nested fixed-array constraint width";
		  else idx = b.graph->intern(owner, pid);
	    }
      }
      if (!error.empty() || idx == UINT_MAX) {
	    b.state_errors.push_back(state_read
		  ? "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"
		  : error.empty()
		  ? "invalid nested constraint graph identity" : error);
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width ? width : 1));
      }
      if (b.collect_refs) {
	    Z3Builder::VarRef ref = dynamic_nested_element
		  ? Z3Builder::VarRef{Z3Builder::VarRef::NESTED_ELEM, idx,
				     (unsigned)row_ul + 1, (unsigned)elem_ul}
		  : Z3Builder::VarRef{Z3Builder::VarRef::ELEM, idx,
				     (unsigned)elem_ul};
	    b.collect_refs->insert(ref);
      }
      if (b.collect_refs_only)
	    return Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	  if (dynamic_nested_element) {
	    unsigned local = b.local_index(idx);
	    unsigned leaf = (unsigned)row_ul + 1;
	    bool active = rand_nested_elem_active_(b, b.prop_active,
						      idx, leaf, (unsigned)elem_ul);
	    /* Before the outer/row size passes run, a newly randomized nested
	     * dynamic array has no allocated row storage yet. Its rand property is
	     * nevertheless an active solver variable (18.5.8); defer shape checks
	     * until the solved dynamic sizes are available. */
	    if (!b.dyn_sizes && b.graph && b.graph->active(idx)) active = true;
	    uint64_t count = cobj_darray_size(owner, local, leaf);
	    uint64_t rows = cobj_darray_size(owner, local, 0);
	    bool sizes_known = false;
	    if (b.dyn_sizes) {
		  auto outer = b.dyn_sizes->find(make_pair(idx, 0u));
		  auto found = b.dyn_sizes->find(make_pair(idx, leaf));
		  if (outer != b.dyn_sizes->end() && found != b.dyn_sizes->end()) {
			rows = outer->second;
			count = found->second;
			sizes_known = true;
		  }
	    }
	    if ((sizes_known && (row_ul >= rows || elem_ul >= count))
		|| (!active && (row_ul >= rows || elem_ul >= count))) {
		  ostringstream msg;
		  msg << "nested selected dynamic-array element is outside property "
		      << path.back() << " row " << row_ul << " size " << count;
		  Z3_ast absent = Z3_mk_fresh_const(b.ctx, "absent",
			Z3_mk_bv_sort(b.ctx, width));
		  b.absent_elems.push_back({absent, msg.str(), b.constraint_guards});
		  return absent;
	    }
	    if (!active) {
		  vvp_vector4_t current;
		  Z3_ast ground;
		  if (!cobj_elem_vec4_(owner, path.back(), (unsigned)elem_ul,
				      current, leaf)
		      || current.size() != width
		      || !vec4_to_bv_const_(b.ctx, current, width, ground)) {
			b.state_errors.push_back(state_read
			      ? "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"
			      : "X/Z value in constraint guard (IEEE 1800-2017/2023 18.3)");
			ground = Z3_mk_unsigned_int64(b.ctx, 0,
			      Z3_mk_bv_sort(b.ctx, width));
		  }
		  return sflag ? b.tag_signed_constant(ground) : ground;
	    }
	    Z3_ast var = b.get_elem_var(idx, width, (unsigned)elem_ul,
				       leaf, true);
	    if (sflag) b.signed_vars.insert(var);
	    return var;
	  }
	  if (dynamic_element) {
		bool active = b.graph->element_active(idx, (unsigned)elem_ul);
		if (b.dyn_sizes || !active) {
		      uint64_t count = cobj_darray_size(owner, b.local_index(idx));
		      if (b.dyn_sizes) {
			    auto found = b.dyn_sizes->find(make_pair(idx, 0u));
			    if (found != b.dyn_sizes->end()) count = found->second;
		      }
		      if (elem_ul >= count) {
			    ostringstream msg;
			    msg << "nested selected element " << elem_ul
				  << " is outside property " << path.back()
				  << " size " << count;
			    Z3_ast absent = Z3_mk_fresh_const(b.ctx, "absent",
					  Z3_mk_bv_sort(b.ctx, width));
			    b.absent_elems.push_back({absent, msg.str(),
						      b.constraint_guards});
			    return absent;
		      }
		}
		if (!active) {
		      vvp_vector4_t current;
		      Z3_ast ground;
		      if (!cobj_elem_vec4_(owner, path.back(),
				    (unsigned)elem_ul, current)
			  || current.size() != width
			  || !vec4_to_bv_const_(b.ctx, current, width, ground)) {
			    b.state_errors.push_back(state_read
				  ? "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"
				  : "X/Z value in constraint guard (IEEE 1800-2017/2023 18.3)");
			    ground = Z3_mk_unsigned_int64(b.ctx, 0,
				  Z3_mk_bv_sort(b.ctx, width));
		      }
		      return sflag ? b.tag_signed_constant(ground) : ground;
		}
		Z3_ast var = b.get_elem_var(idx, width, (unsigned)elem_ul);
		if (sflag) b.signed_vars.insert(var);
		return var;
	  }
      // An element outside the randomization (a non-random alias or state
	    // handle) is a ground read of its current value.
	      if (!b.graph->element_active(idx, (unsigned)elem_ul)) {
		    vvp_vector4_t data;
		    owner->get_vec4(path.back(), data, (unsigned)elem_ul);
		    Z3_ast ground;
		    if (!vec4_to_bv_const_(b.ctx, data, width, ground)) {
			  b.state_errors.push_back(state_read
				? "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"
				: "X/Z value in constraint guard (IEEE 1800-2017/2023 18.3)");
			  ground = Z3_mk_unsigned_int64(
				b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
		    }
		    return sflag ? b.tag_signed_constant(ground) : ground;
	      }
	      Z3_ast var = b.get_elem_var(idx, width, (unsigned)elem_ul);
      if (sflag) b.signed_vars.insert(var);
      return var;
}

/* Parse r:I.J.K:W[:s] through live class properties and unpacked-struct
 * members at randomize(). Without an active graph leaf this is state (IEEE
 * 1800-2017/2023 18.3); an active rand leaf resolves to its canonical graph
 * variable. */
static Z3_ast parse_state_path(Z3Builder&b, const string&tok)
{
      const char*p = tok.c_str() + 2;
      vector<unsigned> path;
      while (*p) {
	    char*end = nullptr;
	    unsigned idx = (unsigned)strtoul(p, &end, 10);
	    if (end == p) break;
	    path.push_back(idx);
	    p = end;
	    if (*p == '.') { ++p; continue; }
	    break;
      }

      unsigned width = 32;
      bool sflag = false;
	/* :z reads the size of the dynamic array or queue at the path, as
	   state (a non-rand link, 18.3). */
      bool size_read = false;
      if (*p == ':') {
	    char*end = nullptr;
	    width = (unsigned)strtoul(p + 1, &end, 10);
	    if (width == 0) width = 32;
	    p = end;
	    sflag = (*p == ':' && p[1] == 's');
	    size_read = (*p == ':' && p[1] == 'z');
      }

      vvp_vector4_t state_value;
      vvp_cobject*cur = b.cobj;
      string path_error;
      bool static_state_read = false;
      if (!path.empty()) {
	    size_t next = 0;
	    const class_type*defn = cur ? cur->get_defn() : nullptr;
	    if (defn && path.size() == 2
		&& path[0] < defn->property_count()) {
		  const class_type*declared =
			defn->property_declared_class_type(path[0]);
		  if (declared && path[1] < declared->property_count()
		      && declared->property_is_static(path[1])) {
			vvp_object_t handle;
			cur->get_object(path[0], handle, 0);
			if (!handle.peek<vvp_cobject>()) {
			      /* A static member is owned by its class, not by the
			       * handle used to name it. In particular, a null handle
			       * does not prevent reading this final path component. */
			      declared->get_vec4(nullptr, path[1], state_value);
			      static_state_read = true;
			}
		  }
	    }
	    if (static_state_read) {
		  cur = nullptr;
	    } else if (defn && path[0] < defn->property_count()
		&& !defn->property_dimensions(path[0]).empty()
		&& defn->property_base_type(path[0]).compare(0, 3, "oc:") == 0) {
		  /* Indexed fixed arrays of class-backed unpacked structs encode the
		   * flattened element word between the owner property and its member
		   * path. */
		  if (path.size() < 3) {
			path_error = "incomplete indexed constraint object path";
		  } else {
			vvp_object_t element;
			if (constraint_object_property_(cur, path[0], element,
			      path_error, path[1], false)) {
			      cur = element.peek<vvp_cobject>();
			      next = 2;
			}
		  }
	    } else if (path.size() > 1) {
		  vvp_object_t nested;
		  if (constraint_object_property_(cur, path[0], nested,
			      path_error, 0, false)) {
			cur = nested.peek<vvp_cobject>();
			next = 1;
		  }
	    }
	    for (size_t i = next ; cur && i + 1 < path.size() ; i += 1) {
		  vvp_object_t nested;
		  if (!constraint_object_property_(cur, path[i], nested,
                                                    path_error, 0, false)) break;
		  cur = nested.peek<vvp_cobject>();
	    }
	    if (!static_state_read
		&& (!cur || path.back() >= cur->get_defn()->property_count()))
                  path_error = "null/invalid constraint object path";
	    if (path_error.empty() && !static_state_read && size_read) {
		  uint64_t size = cobj_darray_size(cur, path.back());
		  return Z3_mk_unsigned_int64(b.ctx, size,
			Z3_mk_bv_sort(b.ctx, width));
	    }
	    if (path_error.empty() && !static_state_read) {
		  cur->get_vec4(path.back(), state_value);
	    }
      }

      if (!path_error.empty()) {
            // A null or invalid path is a run-time error only when this
            // operand is evaluated. Keep it as a guarded state check so
            // enclosing short-circuit operators can suppress it for the
            // selected rand solution (IEEE 1800-2017/2023 11.3.5).
            b.state_checks.push_back({Z3_mk_true(b.ctx), path_error});
            return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
      }

      if (b.graph && cur && !path.empty())
            return scalar_property_ref_(b, b.graph->intern(cur, path.back()),
                                        width, sflag);
      Z3_ast val;
      if (!vec4_to_bv_const_(b.ctx, state_value, width, val)) {
            b.state_checks.push_back({Z3_mk_true(b.ctx),
                  "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"});
            return Z3_mk_unsigned_int64(b.ctx, 0,
                                        Z3_mk_bv_sort(b.ctx, width));
      }
      if (sflag) val = b.tag_signed_constant(val);
      return val;
}

/* Compare an array index to a declared integral index as mathematical
 * integers, preserving each operand's signed extension. The extra guard bit
 * prevents a 64-bit unsigned all-ones index from aliasing signed -1. */
static Z3_ast constraint_index_equal_(Z3Builder&b, Z3_ast index,
                                      int64_t declared)
{
      unsigned common = max(b.sv_of(index), 64u) + 1;
      Z3_ast bits = Z3_mk_unsigned_int64(b.ctx, (uint64_t)declared,
                                         Z3_mk_bv_sort(b.ctx, 64));
      Z3_ast extended = declared < 0
            ? Z3_mk_sign_ext(b.ctx, common - 64, bits)
            : Z3_mk_zero_ext(b.ctx, common - 64, bits);
      return Z3_mk_eq(b.ctx, b.coerce(index, common), extended);
}

/* Capture the raw text of the remainder of the current form: the
 * parser is positioned after the form's operator/header tokens, and
 * this consumes characters through the MATCHING close paren (which is
 * consumed but not included in the returned text). */
/* A caller queue/darray read at an index (qelem) used to expand to a nested
 * ite chain over every element, per occurrence. A dynamic foreach instantiates
 * the body once per element with a literal index, so a copy constraint such as
 * `foreach (data[i]) data[i] == other[i]' built n chains of n ites: O(n^2)
 * Z3 nodes (OpenTitan spi_device spent minutes and gigabytes on it). Keep
 * the elements in a table and emit `(qsel ID:W[:s] <index>)'; the builder picks
 * the element directly when the index is a constant and builds the chain only
 * for a symbolic index. Tables are shared by id and pruned oldest-first. */
struct qsel_table_s {
      vector<string> elements;
      string missing;
};
static map<unsigned, shared_ptr<qsel_table_s> > qsel_tables_;
static unsigned qsel_next_id_ = 1;
static size_t qsel_total_elements_ = 0;

static unsigned qsel_register_(shared_ptr<qsel_table_s> table)
{
      static const size_t QSEL_RETAIN_ELEMENTS = 1u << 21;
      qsel_total_elements_ += table->elements.size();
      while (qsel_total_elements_ > QSEL_RETAIN_ELEMENTS
	     && !qsel_tables_.empty()) {
	    qsel_total_elements_ -= qsel_tables_.begin()->second->elements.size();
	    qsel_tables_.erase(qsel_tables_.begin());
      }
      unsigned id = qsel_next_id_++;
      qsel_tables_[id] = table;
      return id;
}

static string qsel_text_(shared_ptr<qsel_table_s> table, unsigned width,
			 bool is_signed, const string&index_ir)
{
      return "(qsel " + to_string(qsel_register_(table)) + ":"
	    + to_string(width) + (is_signed ? ":s " : " ") + index_ir + ")";
}

static string capture_balanced_form(IRParser& par)
{
      string text;
      int depth = 0;
      while (*par.p) {
	    char c = *par.p;
	    if (c == '(') depth++;
	    else if (c == ')') {
		  if (depth == 0) { par.p++; break; }
		  depth--;
	    }
	    text += c;
	    par.p++;
      }
      return text;
}

/* IEEE 1800-2017 18.5.8.1 / 1800-2023 18.5.7.1: queue/darray
 * indices are signed int. Substitute `L` with "c:<i>:32:s" at atom or
 * colon-delimited header boundaries, including struct-member element tokens. */
static string subst_loop_token_text(const string& body, const string& text)
{
      string out;
      const char* p = body.c_str();
      auto is_delim = [](char c) {
	    return c == ' ' || c == '\t' || c == '\n' || c == '('
		|| c == ')' || c == '[' || c == ']' || c == ',' || c == ':' || c == 0;
      };
      char prev = ' ';
      while (*p) {
	    if (*p == 'L' && is_delim(prev) && is_delim(p[1])) {
		  out += text;
		  prev = 'L';
		  p++;
		  continue;
	    }
	    prev = *p;
	    out += *p++;
      }
      return out;
}

/* A known two-state value as a constraint IR constant of the given width:
 * one c: atom up to 64 bits, otherwise 64-bit chunks joined by concat. */
static string vec4_ir_constant_(const vvp_vector4_t&value, unsigned width,
				bool is_signed)
{
      auto chunk = [&](unsigned low, unsigned chunk_width) {
	    uint64_t bits = 0;
	    for (unsigned bit = 0; bit < chunk_width; ++bit)
		  if (low + bit < value.size() && value.value(low + bit) == BIT4_1)
			bits |= UINT64_C(1) << bit;
	    return to_string(bits);
      };
      if (width <= 64)
	    return "c:" + chunk(0, width) + ":" + to_string(width)
		  + (is_signed ? ":s" : "");
      string parts;
      for (unsigned high = width; high > 0;) {
	    unsigned low = high > 64 ? high - 64 : 0;
	    parts += " c:" + chunk(low, high - low) + ":" + to_string(high - low);
	    high = low;
      }
      string ir = "(concat" + parts + ")";
      if (is_signed) ir = "(trunc:" + to_string(width) + ":s " + ir + ")";
      return ir;
}

static string subst_loop_token(const string& body, uint64_t i,
                               unsigned width = 32, bool sign = true,
                               char token = 'L')
{
      string out;
      const char* p = body.c_str();
      auto is_delim = [](char c) {
	    return c == ' ' || c == '\t' || c == '\n' || c == '('
		|| c == ')' || c == '[' || c == ']' || c == ',' || c == ':' || c == 0;
      };
      char prev = ' ';
      while (*p) {
	    if (*p == token && is_delim(prev) && is_delim(p[1])) {
		  if (prev == ':' && p[1] == ':')
			out += to_string(i);
		  else
			out += "c:" + to_string(i) + ":" + to_string(width)
			     + (sign ? ":s" : "");
		  prev = token;
		  p++;
		  continue;
	    }
	    prev = *p;
	    out += *p++;
      }
      return out;
}

/* Recover exact width/sign metadata for a constant or a chain of casts. The
 * legacy constant folder intentionally evaluates arithmetic in uint64
 * headroom, so only leaf/cast chains are safe to normalize here. */
static bool const_cast_source_type_(IRParser&par, unsigned&width, bool&sign)
{
      par.skip_ws();
      if (par.peek() != '(') {
	    string token = par.read_token();
	    if (token.compare(0, 2, "c:") != 0) return false;
	    const char*text = token.c_str() + 2;
	    char*end = nullptr;
	    (void)strtoull(text, &end, 10);
	    width = 32;
	    sign = false;
	    if (end && *end == ':') {
		  unsigned long parsed = strtoul(end + 1, &end, 10);
		  if (!parsed || parsed > 64) return false;
		  width = (unsigned)parsed;
		  sign = end && *end == ':' && end[1] == 's' && end[2] == 0;
		  if (end && *end && !sign) return false;
	    }
	    return true;
      }
      par.consume();
      if (par.read_token() != "cast") return false;
      auto header = [&](uint64_t&value) {
	    string token = par.read_token();
	    if (token.compare(0, 2, "c:") != 0) return false;
	    char*end = nullptr;
	    value = strtoull(token.c_str() + 2, &end, 10);
	    return end && (*end == 0 || *end == ':');
      };
      uint64_t cast_width = 0, cast_sign = 0;
      if (!header(cast_width) || !header(cast_sign)
	  || cast_width > 64 || cast_sign > 2) return false;
	if (!const_cast_source_type_(par, width, sign) || !par.expect(')'))
	  return false;
      if (cast_width) width = (unsigned)cast_width;
      if (cast_sign != 2) sign = cast_sign == 1;
      return true;
}

/* Constant-fold an index sub-expression of a (delem ...) form:
 * "c:V" tokens and (add|sub|mul|div|mod a b) forms, uint64
 * two's-complement arithmetic (matching the elaboration-side
 * folding). Returns false when anything else appears. */
static bool eval_const_ir_impl(IRParser& par, uint64_t& out)
{
      par.skip_ws();
      if (par.peek() == '(') {
	    par.consume();
	    string op = par.read_token();
	    if (op == "ite") {
		  uint64_t c = 0, t = 0, f = 0;
		  if (!eval_const_ir_impl(par, c) || !eval_const_ir_impl(par, t)
		      || !eval_const_ir_impl(par, f)) return false;
		  par.skip_ws();
		  if (!par.expect(')')) return false;
		  out = c ? t : f;
		  return true;
	    }
	    if (op == "cast") {
		  uint64_t width = 0, sign = 0, value = 0;
		  const char*value_begin = nullptr;
		  if (!eval_const_ir_impl(par, width)
		      || !eval_const_ir_impl(par, sign)) return false;
		  par.skip_ws();
		  value_begin = par.p;
		  if (!eval_const_ir_impl(par, value)
		      || width > 64 || sign > 2) return false;
		  string value_ir(value_begin, par.p - value_begin);
		  par.skip_ws();
		  if (!par.expect(')')) return false;
		  unsigned source_width = 0;
		  bool source_signed = false;
		  IRParser source(value_ir);
		  if (const_cast_source_type_(source, source_width, source_signed)
		      && source.at_end()
		      && source_width < 64) {
			uint64_t source_mask = ((uint64_t)1 << source_width) - 1;
			value &= source_mask;
			if (source_signed && (value & ((uint64_t)1 << (source_width - 1))))
			      value |= ~source_mask;
		  }
		  if (width && width < 64)
			value &= ((uint64_t)1 << width) - 1;
		  out = value;
		  return true;
	    }
	    uint64_t a = 0, b = 0;
	    if (!eval_const_ir_impl(par, a)) return false;
	    if (op == "not" || op == "neg") {
		  par.skip_ws();
		  if (!par.expect(')')) return false;
		  out = op == "not" ? !a : UINT64_C(0) - a;
		  return true;
	    }
	    if (!eval_const_ir_impl(par, b)) return false;
	    par.skip_ws();
	    if (!par.expect(')')) return false;
	    if (op == "add") out = a + b;
	    else if (op == "sub") out = a - b;
	    else if (op == "mul") out = a * b;
	    else if (op == "div") out = b ? a / b : 0;
	    else if (op == "mod") out = b ? a % b : 0;
	    else if (op == "lt") out = a < b;
	    else if (op == "le") out = a <= b;
	    else if (op == "gt") out = a > b;
	    else if (op == "ge") out = a >= b;
	    else if (op == "eq") out = a == b;
	    else if (op == "ne") out = a != b;
	    else if (op == "and") out = (a != 0) && (b != 0);
	    else if (op == "or") out = (a != 0) || (b != 0);
	    else return false;
	    return true;
      }
      string tok = par.read_token();
      if (tok.compare(0, 2, "c:") != 0) return false;
      out = (uint64_t)strtoull(tok.c_str() + 2, nullptr, 10);
      return true;
}

/* A failed speculative constant parse must not consume part of the next
 * expression. Dist weights and range endpoints share the same token stream;
 * leaving the cursor in the middle of a parenthesized nonconstant expression
 * can strand the outer parser on its closing `)' forever. */
static bool eval_const_ir(IRParser& par, uint64_t& out)
{
      const char* start = par.p;
      if (eval_const_ir_impl(par, out))
	    return true;
      par.p = start;
      return false;
}

/* Typed handle operands use the existing property/element paths, with
 * explicit h:null and h:N caller-object slots. Both solver and state-foreach
 * evaluation use this reader; neither converts an object to numeric bits. */
static bool read_constraint_handle_(IRParser&parser, vvp_cobject*receiver,
      const vector<vvp_object_t>*objects, const vector<vvp_object_t>*queues,
      const function<bool(IRParser&, uint64_t&, string&)>&index_value,
      vvp_object_t&value, string&error,
      constraint_handle_failure_t*failure = nullptr)
{
      auto fields = [](const string&text, vector<unsigned>&out, char separator) {
            istringstream input(text);
            string part;
            while (getline(input, part, separator)) {
                  if (part == "s") break;
                  char*end = nullptr;
                  unsigned long number = strtoul(part.c_str(), &end, 10);
                  if (part.empty() || end != part.c_str() + part.size()
                      || number > UINT_MAX) return false;
                  out.push_back((unsigned)number);
            }
            return !out.empty();
      };
      auto invalid = [&]() {
            if (error.empty()) error = "unsupported/malformed class-handle constraint operand";
            if (failure) *failure = HANDLE_FAILURE_STRUCTURAL;
            return false;
      };
      if (parser.peek() == '(') {
            parser.consume();
            string op = parser.read_token();
            string body = capture_balanced_form(parser);
            IRParser sub(body);
            string header = sub.read_token();
            vector<unsigned> ids;
            if (op == "qfield" && header.compare(0, 3, "qf:") == 0)
                  header.erase(0, 3);
            if (!fields(header, ids, ':')) return invalid();
            uint64_t index = 0;
            if (!index_value(sub, index, error) || !sub.at_end()) return invalid();
            vvp_object_t element;
            if (op == "qfield" || op == "qhandle") {
                  if (!queues || ids[0] >= queues->size()) return invalid();
                  vvp_darray*array = queues->at(ids[0]).peek<vvp_darray>();
                  if (!array || index >= array->get_size() || index > UINT_MAX) {
                        error = "out-of-bounds class-handle constraint index";
                        if (failure) *failure = HANDLE_FAILURE_ACCESS;
                        return false;
                  }
                  array->get_word((unsigned)index, element);
                  if (op == "qhandle" && ids.size() == 1) value = element;
                  else if (op != "qfield" || ids.size() != 3
                      || !constraint_object_property_(element.peek<vvp_cobject>(),
                            ids[1], value, error, 0, true, failure)) {
                        if (failure && *failure != HANDLE_FAILURE_NONE)
                              return false;
                        return invalid();
                  }
            } else if (op == "delem" || op == "qmelem") {
                  if (ids.size() != (op == "delem" ? 2u : 3u)) return invalid();
                  if (!constraint_object_element_(receiver, ids[0], index,
                                                  element, error, failure))
                        return false;
                  if (op == "delem") value = element;
                  else if (!constraint_object_property_(element.peek<vvp_cobject>(),
                              ids[1], value, error, 0, true, failure)) return false;
            } else return invalid();
      } else {
            string token = parser.read_token();
            if (token == "h:null") return true;
            if (token == "h:this") value = receiver;
            else if (token.compare(0, 2, "h:") == 0) {
                  vector<unsigned> ids;
                  if (!fields(token.substr(2), ids, ':') || ids.size() != 1
                      || !objects || ids[0] >= objects->size()) return invalid();
                  value = objects->at(ids[0]);
            } else {
                  if (token.size() < 3 || token[1] != ':') return invalid();
                  vector<unsigned> ids;
                  if (token[0] == 'r') {
                        size_t end = token.find(':', 2);
                        if (end == string::npos
                            || !fields(token.substr(2, end - 2), ids, '.')) return invalid();
                  } else {
                        if (!fields(token.substr(2), ids, ':')) return invalid();
                        if (token[0] == 'e' && ids.size() == 3)
                              return constraint_object_element_(receiver, ids[0],
                                    ids[2], value, error, failure);
                        if (token[0] == 'p' && ids.size() == 2) ids.resize(1);
                        else if (token[0] == 'm' && ids.size() == 3) ids.resize(2);
                        else return invalid();
                  }
                  vvp_cobject*owner = receiver;
                  for (size_t i = 0; i < ids.size(); ++i) {
                        if (!constraint_object_property_(owner, ids[i], value, error,
                              0, i + 1 == ids.size(), failure)) return false;
                        owner = value.peek<vvp_cobject>();
                  }
            }
      }
      if (!value.test_nil() && !value.peek<vvp_cobject>()) {
            error = "non-class constraint handle value";
            if (failure) *failure = HANDLE_FAILURE_ACCESS;
            return false;
      }
      return true;
}

// Get width from a Z3 bitvector AST
static unsigned bv_width(Z3_context ctx, Z3_ast a)
{
      Z3_sort sort = Z3_get_sort(ctx, a);
      if (Z3_get_sort_kind(ctx, sort) == Z3_BV_SORT)
	    return Z3_get_bv_sort_size(ctx, sort);
      return 32;
}

/* Phase 56: coerce a Z3 AST to Bool sort.  SV logical operators (&&, ||,
 * !) accept any-width vector operands and treat zero as false / non-zero
 * as true.  Our IR uses Bool-typed Z3 ops (Z3_mk_and / Z3_mk_or /
 * Z3_mk_not) so we have to bridge BitVec inputs by comparing to zero. */
static Z3_ast bv_to_bool(Z3_context ctx, Z3_ast a)
{
      Z3_sort sort = Z3_get_sort(ctx, a);
      if (Z3_get_sort_kind(ctx, sort) == Z3_BV_SORT) {
	    unsigned w = Z3_get_bv_sort_size(ctx, sort);
	    Z3_ast zero = Z3_mk_int(ctx, 0, Z3_mk_bv_sort(ctx, w));
	    /* (a != 0) is true when a is non-zero.  Use a named array (not a
	       compound literal) — older gcc treats `(Z3_ast[]){...}` in C++ as
	       a non-conforming GNU extension and rejects taking its address. */
	    Z3_ast args[2] = { a, zero };
	    return Z3_mk_distinct(ctx, 2, args);
      }
      return a;
}

/* Relational/logical expressions are one-bit integral values when they feed
 * an ordinary SystemVerilog expression. Z3 represents them as Bool, so a
 * mixed ternary such as cond ? 16'hffff : (nco < limit) must convert the
 * Boolean branch back to bit[0:0] before branch sizing. */
static Z3_ast bool_to_bv1(Z3_context ctx, Z3_ast a)
{
      Z3_sort sort = Z3_get_sort(ctx, a);
      if (Z3_get_sort_kind(ctx, sort) != Z3_BOOL_SORT) return a;
      Z3_sort bv1 = Z3_mk_bv_sort(ctx, 1);
      Z3_ast one = Z3_mk_unsigned_int64(ctx, 1, bv1);
      Z3_ast zero = Z3_mk_unsigned_int64(ctx, 0, bv1);
      return Z3_mk_ite(ctx, a, one, zero);
}

static Z3_sort z3_real_sort_(Z3_context ctx)
{
      return Z3_mk_fpa_sort_double(ctx);
}

static Z3_ast z3_to_real_(Z3Builder&b, Z3_ast value)
{
      if (b.is_real(value))
	    return Z3_mk_fpa_to_fp_bv(b.ctx, value, z3_real_sort_(b.ctx));
      value = bool_to_bv1(b.ctx, value);
      Z3_ast rounding = Z3_mk_fpa_rne(b.ctx);
      return b.is_signed(value)
	    ? Z3_mk_fpa_to_fp_signed(b.ctx, rounding, value,
				     z3_real_sort_(b.ctx))
	    : Z3_mk_fpa_to_fp_unsigned(b.ctx, rounding, value,
				       z3_real_sort_(b.ctx));
}

static Z3_ast z3_from_real_(Z3Builder&b, Z3_ast value)
{
      Z3_ast bits = Z3_mk_fpa_to_ieee_bv(b.ctx, value);
      b.mark_real(bits);
      return bits;
}

/* Fold a ground real constraint operand after resolving occurrence aliases.
 * Real bit patterns must be reinterpreted as binary64, not as integers. */
static bool z3_real_constant_fold_(Z3Builder&b, Z3_ast value, double&number)
{
      if (!value) return false;
      Z3_ast resolved = Z3_simplify(b.ctx,
	    b.resolve_constant_aliases(value));
      if ((b.is_real(resolved) || b.is_real(value))
	  && Z3_get_sort_kind(b.ctx, Z3_get_sort(b.ctx, resolved))
		    == Z3_BV_SORT
	  && Z3_get_bv_sort_size(b.ctx, Z3_get_sort(b.ctx, resolved)) == 64) {
	    Z3_ast fp = Z3_mk_fpa_to_fp_bv(b.ctx, resolved,
		  z3_real_sort_(b.ctx));
	    Z3_ast bits = Z3_simplify(b.ctx,
		  Z3_mk_fpa_to_ieee_bv(b.ctx, fp));
	    uint64_t raw = 0;
	    if (z3_ground_uint64(b.ctx, bits, raw)) {
		  number = z3_bits_real_(raw);
		  return true;
	    }
      }
      return b.real_constant(resolved, number)
	    || b.real_constant(value, number);
}

static Z3_ast constraint_value_to_bool_(Z3Builder&b, Z3_ast value)
{
      if (!b.is_real(value)) return bv_to_bool(b.ctx, value);
      Z3_ast zero = Z3_mk_fpa_numeral_double(
	    b.ctx, 0.0, z3_real_sort_(b.ctx));
      return Z3_mk_not(b.ctx,
	    Z3_mk_fpa_eq(b.ctx, z3_to_real_(b, value), zero));
}

static void restrict_real_interval_(constraint_real_bounds_t&bounds,
				    const string&relation, double value)
{
      auto lower = [&](bool open) {
	    if (!bounds.has_lower || value > bounds.lower) {
		  bounds.lower = value;
		  bounds.lower_open = open;
		  bounds.has_lower = true;
	    } else if (value == bounds.lower) {
		  bounds.lower_open = bounds.lower_open || open;
	    }
      };
      auto upper = [&](bool open) {
	    if (!bounds.has_upper || value < bounds.upper) {
		  bounds.upper = value;
		  bounds.upper_open = open;
		  bounds.has_upper = true;
	    } else if (value == bounds.upper) {
		  bounds.upper_open = bounds.upper_open || open;
	    }
      };
      if (relation == "gt") lower(true);
      else if (relation == "ge") lower(false);
      else if (relation == "lt") upper(true);
      else if (relation == "le") upper(false);
      else if (relation == "eq") {
	    lower(false);
	    upper(false);
      }
}

static void record_real_bound_(Z3Builder&b, bool mandatory,
			       const string&op, Z3_ast left, Z3_ast right,
			       Z3_ast atom)
{
      if (op == "ne") return;
      auto direct_real = [&](Z3_ast var) {
	    return b.is_real_elem(var) || b.real_property(var) != UINT_MAX;
      };
      bool reverse = !direct_real(left);
      if (reverse && !direct_real(right)) return;
      Z3_ast variable = reverse ? right : left;
      Z3_ast endpoint = reverse ? left : right;

      string relation = op;
      if (reverse) {
	    if (relation == "lt") relation = "gt";
	    else if (relation == "le") relation = "ge";
	    else if (relation == "gt") relation = "lt";
	    else if (relation == "ge") relation = "le";
      }
      // Tuple domains and independent fixed-array intervals use only
      // comparisons that are hard conjuncts of the complete problem.
      b.real_interval_atoms.emplace(atom,
	    Z3Builder::RealIntervalAtom{variable, relation, z3_to_real_(b, endpoint)});
      double value = 0.0;
      if (mandatory && b.real_property(variable) != UINT_MAX
	  && b.real_constant(endpoint, value) && isfinite(value))
	    restrict_real_interval_(b.real_bounds[variable], relation, value);
}

static Z3_ast constraint_side_conjunction_(Z3Builder&b,
                                            size_t begin, size_t end)
{
      if (begin >= end) return b.mk_true();
      if (end == begin + 1) return b.side_constraints[begin];
      return Z3_mk_and(b.ctx, (unsigned)(end - begin),
                       b.side_constraints.data() + begin);
}

static void constraint_guard_state_checks_(Z3Builder&b, size_t begin,
                                            size_t end, Z3_ast guard,
                                            bool guard_state_values = true)
{
      for (size_t idx = begin; idx < end; ++idx) {
            if (!guard_state_values
		&& b.state_checks[idx].message.find("constraint state")
		      != string::npos)
		  continue;
            Z3_ast guarded[2] = {guard, b.state_checks[idx].error};
            b.state_checks[idx].error = Z3_mk_and(b.ctx, 2, guarded);
      }
}

static Z3_ast constraint_state_error_disjunction_(Z3Builder&b,
                                                   size_t begin, size_t end)
{
      if (begin >= end) return Z3_mk_false(b.ctx);
      if (end == begin + 1) return b.state_checks[begin].error;
      vector<Z3_ast> errors;
      errors.reserve(end - begin);
      for (size_t idx = begin; idx < end; ++idx)
            errors.push_back(b.state_checks[idx].error);
      return Z3_mk_or(b.ctx, (unsigned)errors.size(), errors.data());
}

static Z3_ast build_z3_atom_impl_(IRParser& par, Z3Builder& b, Z3_lbool*guard, bool sift)
{
      par.skip_ws();
      if (par.peek() == '(') {
	    par.consume(); // '('
	    return build_z3_expr(par, b, guard, sift);
      }
      string tok = par.read_token();
      if (tok.empty()) return b.mk_true();
      if (tok.compare(0, 2, "f:") == 0) {
	    errno = 0;
	    char*end = nullptr;
	    uint64_t bits = (uint64_t)strtoull(tok.c_str() + 2, &end, 10);
	    if (end == tok.c_str() + 2 || !end || *end || errno == ERANGE) {
		  b.state_errors.push_back("malformed real constraint literal");
		  return b.mk_true();
	    }
	    Z3_ast value = Z3_mk_unsigned_int64(
		  b.ctx, bits, Z3_mk_bv_sort(b.ctx, 64));
	    b.mark_real(value);
	    b.real_constants[Z3_get_ast_id(b.ctx, value)] = z3_bits_real_(bits);
	    return value;
      }
      if (tok.compare(0, 5, "xbad:") == 0) {
	    char*end = nullptr;
	    unsigned long width = strtoul(tok.c_str() + 5, &end, 10);
	    if (end == tok.c_str() + 5 || width == 0 || width > UINT_MAX
		|| (*end != 0 && !(*end == ':' && end[1] == 's' && end[2] == 0))) {
		  b.state_errors.push_back("malformed X/Z constraint state slot");
		  return b.mk_true();
	    }
	    Z3Builder::StateCheck check = {
		  Z3_mk_true(b.ctx),
		  "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)"
	    };
	    b.state_checks.push_back(check);
	    return Z3_mk_unsigned_int64(b.ctx, 0,
		  Z3_mk_bv_sort(b.ctx, (unsigned)width));
      }
      if (tok.substr(0,2) == "p:" || tok.substr(0,2) == "g:")
            return parse_prop(par, b, tok);
      if (tok.substr(0,2) == "u:")
	    return parse_packed_slice(par, b, tok);
      if (tok.substr(0,2) == "m:") return parse_member(par, b, tok);
      if (tok.substr(0,2) == "a:") return parse_member_elem(par, b, tok);
      if (tok.substr(0,2) == "r:") return parse_state_path(b, tok);
      if (tok.substr(0,2) == "x:") return parse_nested_elem(b, tok);
      if (tok.substr(0,2) == "c:") {
	    const char*s = tok.c_str() + 2;
	    char*end = nullptr;
	    uint64_t v = (uint64_t)strtoull(s, &end, 10);
	    unsigned width = 32;
	    bool sflag = false;
	    if (end && *end == ':') {
		  width = (unsigned)strtoul(end + 1, &end, 10);
		  if (width == 0) width = 32;
		  if (end && *end == ':' && end[1] == 's') sflag = true;
	    }
	    Z3_sort sort = Z3_mk_bv_sort(b.ctx, width);
	    Z3_ast val = Z3_mk_unsigned_int64(b.ctx, v, sort);
	    if (sflag) val = b.tag_signed_constant(val);
	    return val;
      }
      if (tok.substr(0,2) == "s:") {
	      // s:N:T — size of dynamic-array property N, darray type T.
	    Z3_ast size = parse_size(b, tok);
	    return b.integral_typed_mode
		  ? b.tag_integral_cast(size, 32, true) : size;
      }
      if (tok.substr(0,2) == "e:") {
	    return parse_elem(par, b, tok);
      }
	/* Function-result slots are substituted with captured constants before
	 * an actual solve. The staging planner intentionally parses the original
	 * IR first, however, so retain the token's declared bit-vector sort there.
	 * Returning the generic Bool fallback made an arithmetic consumer such as
	 * `(add p:0:32:s v:1:32:s)' ill-sorted before its call could be scheduled. */
      if (tok.substr(0,2) == "v:") {
	    if (!b.allow_planner_value_slots) {
		  b.state_errors.push_back(
			"unsubstituted class constraint function capture slot");
		  return b.mk_true();
	    }
	    const char*text = tok.c_str() + 2;
	    char*end = nullptr;
	    unsigned long slot = strtoul(text, &end, 10);
	    if (end == text || *end != ':') {
		  b.state_errors.push_back(
			"malformed class constraint function capture slot");
		  return b.mk_true();
	    }
	    text = end + 1;
	    unsigned long width_value = strtoul(text, &end, 10);
	    bool is_signed = *end == ':' && end[1] == 's' && end[2] == 0;
	    if (end == text || width_value == 0 || width_value > UINT_MAX
		|| (*end != 0 && !is_signed)) {
		  b.state_errors.push_back(
			"invalid class constraint function capture slot width");
		  return b.mk_true();
	    }
	    (void)slot;
	    unsigned width = (unsigned)width_value;
	    Z3_ast value = Z3_mk_fresh_const(
		  b.ctx, "plan_value", Z3_mk_bv_sort(b.ctx, width));
	    b.set_sv(value, width);
	    if (is_signed) b.signed_vars.insert(value);
	    return value;
      }
      if (b.strict_ir)
	    b.state_errors.push_back("unsupported scope queue constraint token: " + tok);
      return b.mk_true();
}

static Z3_ast build_z3_atom(IRParser&par, Z3Builder&b, Z3_lbool*guard, bool sift)
{
      if (!guard) return build_z3_atom_impl_(par, b, nullptr, sift);
      if (b.collect_refs_only) {
            *guard = Z3_L_UNDEF;
            return build_z3_atom_impl_(par, b, nullptr, sift);
      }
      set<Z3Builder::VarRef> refs;
      auto*saved = b.collect_refs;
      b.collect_refs = &refs;
      size_t errors = b.state_errors.size();
      size_t checks = b.state_checks.size();
      *guard = Z3_L_UNDEF;
      Z3_ast value = build_z3_atom_impl_(par, b, guard, sift);
      b.collect_refs = saved;
      if (saved) saved->insert(refs.begin(), refs.end());
      if (b.state_errors.size() != errors) *guard = Z3_L_UNDEF;
      else if (*guard == Z3_L_UNDEF) *guard = state_guard_truth_(b, value, refs);
      if (sift && checks < b.state_checks.size()) {
            Z3_ast error = Z3_simplify(b.ctx, constraint_state_error_disjunction_(
                  b, checks, b.state_checks.size()));
            if (Z3_get_bool_value(b.ctx, error) != Z3_L_FALSE
                && state_guard_truth_(b, error, refs) != Z3_L_FALSE)
                  *guard = Z3_L_UNDEF;
      }
      return value;
}

/* Evaluate an integral expression at the point randomize() is called.
 * IEEE 1800-2017 18.5.4 permits dist weights to be integral expressions,
 * including ordinary object properties. Build the expression with the same
 * width/signedness rules as a constraint, replace every property leaf with
 * its current object value, then ground-fold it. This is deliberately
 * transactional: a nonground/malformed expression restores the cursor so a
 * caller can recover without corrupting the surrounding branch parse. */
static bool eval_runtime_integral_ir(IRParser& par, Z3Builder& b,
				     uint64_t& out, bool& overflow,
                                     bool*negative = nullptr,
                                     bool*state_value = nullptr,
                                     Z3_ast*symbolic_value = nullptr,
                                     bool*has_refs = nullptr,
                                     bool*has_state_checks = nullptr)
{
      if (has_state_checks) *has_state_checks = false;
      if (state_value) *state_value = false;
      if (symbolic_value) *symbolic_value = nullptr;
      if (has_refs) *has_refs = false;
      overflow = false;
      if (negative) *negative = false;
      const char* start = par.p;
      Z3Builder value_builder(b.ctx, b.defn, b.cobj, b.graph);
      value_builder.object_vals = b.object_vals;
      value_builder.prop_active = b.prop_active;
      set<Z3Builder::VarRef> refs;
      if (state_value) value_builder.collect_refs = &refs;
      Z3_ast value = build_z3_atom(par, value_builder);
      if (has_refs) *has_refs = !refs.empty();
      if (par.p == start || !value_builder.state_errors.empty()) {
	    par.p = start;
	    return false;
      }
      if (has_state_checks) *has_state_checks = !value_builder.state_checks.empty();
	/* A rejected weight must leave its owning constraint unchanged. Commit
	 * four-state checks only when the private expression has a ground value;
	 * enclosing implication/if guards can then sift an inactive weight. */
      auto commit_state_checks = [&]() {
	    b.state_checks.insert(b.state_checks.end(),
		  value_builder.state_checks.begin(),
		  value_builder.state_checks.end());
      };

      // Retain source activity before legacy prefill substitutions. The joint
      // sampler admits state weights only (2017 18.5.4; 2023 18.5.3).
      if (state_value)
            *state_value = state_guard_truth_(value_builder, value, refs) != Z3_L_UNDEF
                  && value_builder.state_errors.empty();

      Z3_sort sort = Z3_get_sort(b.ctx, value);
      bool was_bool = Z3_get_sort_kind(b.ctx, sort) == Z3_BOOL_SORT;
      bool was_signed = !was_bool && value_builder.is_signed(value);
      unsigned semantic_width = was_bool ? 1 : value_builder.sv_of(value);
      if (was_bool)
	    value = bool_to_bv1(b.ctx, value);
	// Arithmetic ASTs retain physical carry/product headroom. A weight is
	// the value of its ordinary SystemVerilog expression, so truncate or
	// extend to the self-determined semantic width before ground folding.
      value = value_builder.coerce(value, semantic_width);
	/* An X/Z state check must accompany the lowered dynamic weight. The
	 * caller rebuilds it in the owning solver if ground evaluation fails. */
      if (symbolic_value && state_value && !*state_value
	  && value_builder.state_checks.empty()) {
	    *symbolic_value = value;
	    if (!value_builder.constant_aliases.empty()) {
		  vector<Z3_ast> alias_from, alias_to;
		  for (const auto&alias : value_builder.constant_aliases) {
			alias_from.push_back(alias.first);
			alias_to.push_back(alias.second);
		  }
		  *symbolic_value = Z3_substitute(b.ctx, *symbolic_value,
				(unsigned)alias_from.size(), alias_from.data(),
				alias_to.data());
	    }
      }

      vector<Z3_ast> from;
      vector<Z3_ast> to;
      from.reserve(value_builder.prop_vars.size()
		   + value_builder.member_vars.size()
		   + value_builder.member_elem_vars.size()
		   + value_builder.constant_aliases.size());
      to.reserve(value_builder.prop_vars.size()
		 + value_builder.member_vars.size()
		 + value_builder.member_elem_vars.size()
		 + value_builder.constant_aliases.size());
	/* Occurrence-specific aliases preserve constant signedness while the
	 * expression is built. Restore their raw bits before this out-of-band
	 * ground fold; unlike assertion parsing, there is no enclosing equality
	 * clause here. */
      for (const auto& alias : value_builder.constant_aliases) {
	    from.push_back(alias.first);
	    to.push_back(alias.second);
      }
      for (const auto& pv : value_builder.prop_vars) {
	    if (!b.cobj) {
		  par.p = start;
		  return false;
	    }
	    unsigned width = pv.width ? pv.width : 32;
	    from.push_back(pv.var);
	    to.push_back(Z3_mk_unsigned_int64(
		  b.ctx, pv.is_real
			  ? cobj_prop_real_bits_(value_builder.object(pv.idx),
					      value_builder.local_index(pv.idx))
			  : cobj_prop_bits(value_builder.object(pv.idx),
					   value_builder.local_index(pv.idx)),
		  Z3_mk_bv_sort(b.ctx, width)));
      }
      for (const auto& mv : value_builder.member_vars) {
	    if (!b.cobj) {
		  par.p = start;
		  return false;
	    }
	    from.push_back(mv.var);
	    to.push_back(Z3_mk_unsigned_int64(
		  b.ctx, cobj_member_bits(value_builder.object(mv.outer), value_builder.local_index(mv.outer), mv.member),
		  Z3_mk_bv_sort(b.ctx, mv.width)));
      }
      for (const auto&av : value_builder.member_elem_vars) {
	    if (!b.cobj) { par.p = start; return false; }
	    from.push_back(av.var);
	    to.push_back(Z3_mk_unsigned_int64(
		  b.ctx, cobj_member_elem_bits(value_builder.object(av.outer),
			value_builder.local_index(av.outer), av.member, av.elem),
		  Z3_mk_bv_sort(b.ctx, av.width)));
      }
      if (!from.empty())
	    value = Z3_substitute(b.ctx, value, (unsigned)from.size(),
				  from.data(), to.data());
	/* Container sizes/elements are not currently weight value slots. Do not
	 * let the wide-value proof below mistake a genuinely free expression for
	 * a ground overflow or ground low64 result. */
      if (!value_builder.size_vars.empty() || !value_builder.elem_vars.empty()) {
	    par.p = start;
	    return false;
      }
      value = Z3_simplify(b.ctx, value);
      if (z3_ground_uint64(b.ctx, value, out)) {
            // A queue index retains its signed expression type, even when
            // narrower than int (IEEE 1800-2017/2023 7.10.1, 11.8.1).
            if (negative && was_signed && semantic_width <= 64)
                  *negative = (out >> (semantic_width - 1)) & 1;
            commit_state_checks();
            return true;
      }

	/* For a ground bitvector wider than uint64, prove whether every high bit
	 * is zero instead of relying on host extraction. This remains valid on
	 * Z3 builds that retain ground bvneg/arithmetic wrappers: a ground term
	 * makes exactly one of high==0 and high!=0 unsatisfiable. */
      Z3_sort value_sort = Z3_get_sort(b.ctx, value);
      if (Z3_get_sort_kind(b.ctx, value_sort) == Z3_BV_SORT) {
	    unsigned value_width = Z3_get_bv_sort_size(b.ctx, value_sort);
	    if (value_width > 64) {
		  Z3_ast high = Z3_mk_extract(b.ctx, value_width - 1, 64, value);
		  Z3_sort high_sort = Z3_get_sort(b.ctx, high);
		  Z3_ast high_zero = Z3_mk_unsigned_int64(b.ctx, 0, high_sort);
		  Z3_ast high_is_zero = Z3_mk_eq(b.ctx, high, high_zero);
		  auto check_one = [&](Z3_ast clause) -> Z3_lbool {
			Z3_solver solver = Z3_mk_simple_solver(b.ctx);
			Z3_solver_inc_ref(b.ctx, solver);
			Z3_solver_assert(b.ctx, solver, clause);
			Z3_lbool result = Z3_solver_check(b.ctx, solver);
			Z3_solver_dec_ref(b.ctx, solver);
			return result;
		  };
		  if (check_one(Z3_mk_not(b.ctx, high_is_zero)) == Z3_L_FALSE) {
			Z3_ast low = Z3_simplify(
			      b.ctx, Z3_mk_extract(b.ctx, 63, 0, value));
			if (z3_ground_uint64(b.ctx, low, out)) {
			      commit_state_checks();
			      return true;
			}
		  } else if (check_one(high_is_zero) == Z3_L_FALSE) {
			overflow = true;
			out = UINT64_MAX;
			commit_state_checks();
			return true;
		  }
	    }
      }

	/* A ground bitvector numeral can be wider than uint64 without being a
	 * malformed or nonground weight. Preserve that distinction: the caller
	 * keeps the branch, forces the documented weighted-soft fallback, and
	 * saturates only the approximation's host-sized objective. Small values
	 * in a wide sort remain exact when the C API can extract them above. */
      if (Z3_get_ast_kind(b.ctx, value) == Z3_NUMERAL_AST
	  && Z3_get_sort_kind(b.ctx, Z3_get_sort(b.ctx, value)) == Z3_BV_SORT) {
	    Z3_string numeral = Z3_get_numeral_string(b.ctx, value);
	    if (numeral && *numeral) {
		  const char*digits = numeral;
		  bool negative_numeral = *digits == '-';
		  if (*digits == '-' || *digits == '+') digits += 1;
		  while (*digits == '0') digits += 1;
		  size_t length = strlen(digits);
		  static const char max_uint64[] = "18446744073709551615";
		  bool fits = !negative_numeral && (length < sizeof max_uint64 - 1
			|| (length == sizeof max_uint64 - 1
			    && strcmp(digits, max_uint64) <= 0));
		  if (fits) {
			uint64_t parsed = 0;
			for (const char*p = digits ; *p ; p += 1) {
			      if (*p < '0' || *p > '9') {
				    fits = false;
				    break;
			      }
			      parsed = parsed * 10 + (uint64_t)(*p - '0');
			}
			if (fits) {
			      out = parsed;
			      commit_state_checks();
			      return true;
			}
		  }
		  overflow = true;
		  out = UINT64_MAX;
		  commit_state_checks();
		  return true;
	    }
      }

      par.p = start;
      return false;
}

/* Parse a "P:W[:s]" header token into property index / width / signed. */
static void parse_pws_header(const string& tok, unsigned& pidx,
			     unsigned& wid, bool& sflag)
{
      const char* s = tok.c_str();
      pidx = (unsigned)atoi(s);
      while (*s && *s != ':') ++s;
      wid = 32;
      if (*s == ':') { wid = (unsigned)atoi(s + 1); ++s; }
      while (*s && *s != ':') ++s;
      sflag = (*s == ':' && s[1] == 's');
      if (wid == 0) wid = 32;
}

/* Nested container elements use a flat leaf coordinate in s:P:#L:W
 * and delem P:#L:W:I headers (fixed-array queues and nested dynamic arrays). */
static bool parse_nested_pws_header_(const string&tok, unsigned&pidx,
		unsigned&leaf, unsigned&width, bool&sign)
{
      const char*s = tok.c_str();
      auto number = [&](unsigned&out) {
	    char*end = nullptr;
	    errno = 0;
	    unsigned long n = strtoul(s, &end, 10);
	    if (end == s || errno == ERANGE || n > UINT_MAX) return false;
	    out = (unsigned)n; s = end;
	    return true;
      };
      if (!number(pidx) || *s != ':') return false;
      ++s;
      if (*s != '#') return false;
      ++s;
      if (!number(leaf) || *s != ':') return false;
      ++s;
      if (!number(width) || width == 0) return false;
      sign = *s == ':' && s[1] == 's' && s[2] == 0;
      return *s == 0 || sign;
}

static bool selected_queue_leaf_(Z3Builder&b, unsigned&idx, unsigned leaf)
{
      if (!b.cobj || !b.defn || idx >= b.defn->property_count())
            return false;
      idx = b.property_index(idx);
      const class_type*type = b.type(idx);
      unsigned local = b.local_index(idx);
      if (type && local < type->property_count()
          && type->property_is_dyn2(local)) {
            // Rows of a dynamic array of dynamic arrays are leaves 1..N.
            if (leaf == 0 || type->property_is_randc(local)) return false;
            // During the outer-size pass, the rows have not been allocated
            // yet. A constant-index constraint can still refer to one: the
            // selected element will be checked against the solved row count
            // when dyn_sizes is available below.
            if (!b.dyn_sizes && !b.row_pass) return true;
            uint64_t rows = cobj_darray_size(b.object(idx), local, 0);
            if (b.dyn_sizes) {
                  auto found = b.dyn_sizes->find(make_pair(idx, 0u));
                  if (found != b.dyn_sizes->end()) rows = found->second;
            }
            return leaf - 1 < rows;
      }
      return type && local < type->property_count()
            && !type->property_dimensions(local).empty()
            && leaf < type->property_array_size(local)
            && !type->property_base_type(local).empty()
            && type->property_base_type(local)[0] == 'Q'
            && !type->property_is_randc(local);
}

/* A fresh unconstrained bitvector: fallback for element references
 * the expansion cannot resolve (non-constant index after loop-token
 * substitution, or an index outside the solved size). Nothing is
 * written back for these, so they only keep the AST well-sorted. */
static Z3_ast mk_free_bv(Z3Builder& b, unsigned wid)
{
      static unsigned counter = 0;
      char name[32];
      snprintf(name, sizeof(name), "dynfree%u", counter++);
      return Z3_mk_const(b.ctx, Z3_mk_string_symbol(b.ctx, name),
			 Z3_mk_bv_sort(b.ctx, wid));
}

static Z3_ast build_z3_expr(IRParser& par, Z3Builder& b, Z3_lbool*guard, bool sift)
{
      par.skip_ws();
      string op = par.read_token();
      if (op.empty()) return b.mk_true();
      bool real_bounds_parent = b.collect_real_bounds;
      struct real_bounds_scope_t {
	    Z3Builder& builder;
	    bool saved;
	    real_bounds_scope_t(Z3Builder&b, bool collect)
	    : builder(b), saved(b.collect_real_bounds) {
		  builder.collect_real_bounds = collect;
	    }
	    ~real_bounds_scope_t() { builder.collect_real_bounds = saved; }
      } real_bounds_scope(b,
	    real_bounds_parent && op == "and");

      /* (dunq operand...): a mixed uniqueness group (IEEE 1800-2017 18.5.5 /
       * 1800-2023 18.5.4) carrying typed dynamic-container operands. Each
       * "dq:P:W[:s]" operand expands to the container's live elements; the
       * resolved receiver's current count fixes cardinality before any value
       * is read, so empty containers stay vacuous. Every pair of leaves is
       * then checked distinct at a common bitvector width and repeated
       * occurrences are retained. */
      if (op == "dunq") {
            struct unique_dyn_operand_t {
                  string text;
                  bool container = false;
                  bool real_values = false;
                  unsigned pidx = 0, width = 0;
                  bool sflag = false;
            };
            vector<unique_dyn_operand_t> operands;
            for (;;) {
                  par.skip_ws();
                  if (par.at_end() || par.peek() == ')') break;
                  unique_dyn_operand_t operand;
                  if (par.peek() == '(') {
                        par.consume();
                        operand.text = "(" + capture_balanced_form(par) + ")";
                  } else {
                        operand.text = par.read_token();
                  }
                  if (operand.text.empty()) break;
                  if (operand.text.compare(0, 3, "dq:") == 0
                      || operand.text.compare(0, 3, "rq:") == 0) {
                        operand.container = true;
                        operand.real_values =
                              operand.text.compare(0, 3, "rq:") == 0;
                        parse_pws_header(operand.text.substr(3), operand.pidx,
                                         operand.width, operand.sflag);
                        if ((operand.real_values && operand.width != 64)
                            || operand.width == 0 || operand.width > 64) {
                              b.state_errors.push_back(operand.real_values
                                    ? "malformed real unique dynamic-container operand"
                                    : "malformed unique dynamic-container operand");
                              return b.mk_true();
                        }
                        operand.pidx = b.property_index(operand.pidx);
                        if (!b.object(operand.pidx)) {
                              b.state_errors.push_back(
                                    "unique dynamic-container receiver is not "
                                    "an object");
                              return b.mk_true();
                        }
                  }
                  operands.push_back(operand);
            }
            par.expect(')');
            bool any_active = false;
            for (const auto&operand : operands) {
                  if (!operand.container
                      || !rand_active_(b, b.prop_active, operand.pidx))
                        continue;
                  any_active = true;
            }
            if (any_active && (!b.dyn_sizes || b.row_pass)) {
                  if (!b.dyn_sizes && !b.row_pass) {
                        for (const auto&operand : operands) {
                              if (!operand.container
                                  || !rand_active_(b, b.prop_active,
                                                   operand.pidx))
                                    continue;
                              bool seen = false;
                              for (const auto&d : b.dyn_foreach)
                                    if (d.pidx == operand.pidx && d.leaf == 0
                                        && !d.nested && !d.rows
                                        && d.body.empty())
                                          { seen = true; break; }
                              if (!seen) {
                                    Z3Builder::DynForeach rec;
                                    rec.pidx = operand.pidx; rec.leaf = 0;
                                    rec.nested = false; rec.ewid = operand.width;
                                    rec.esigned = operand.sflag; rec.body = "";
                                    b.dyn_foreach.push_back(rec);
                              }
                        }
                  }
                  return b.mk_true();
            }
            vector<Z3_ast> leaves;
            for (const auto&operand : operands) {
                  if (!operand.container) {
                        unsigned outer_context = b.integral_context_width;
                        int outer_sign = b.integral_context_sign;
                        b.integral_context_width = 0;
                        b.integral_context_sign = -1;
                        IRParser sub(operand.text);
                        leaves.push_back(build_z3_atom(sub, b));
                        b.integral_context_width = outer_context;
                        b.integral_context_sign = outer_sign;
                        continue;
                  }
                  unsigned pidx = operand.pidx;
                  vvp_cobject*owner = b.object(pidx);
                  unsigned local = b.local_index(pidx);
                  if (operand.real_values) {
                        const class_type*type = owner ? owner->get_defn() : nullptr;
                        unsigned pid = owner ? b.local_index(pidx) : UINT_MAX;
                        const string base = type && pid < type->property_count()
                              ? type->property_base_type(pid) : string();
                        bool real_container = z3_real_container_type_(base);
                        if (!owner || !type || pid >= type->property_count()
                            || !type->property_dimensions(pid).empty()
                            || !real_container) {
                              b.state_errors.push_back(
                                    "invalid real dynamic array or queue property in unique constraint");
                              return b.mk_true();
                        }
                        bool active = rand_active_(b, b.prop_active, pidx);
                        uint64_t count = 0;
                        if (active && b.dyn_sizes) {
                              auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
                              count = found != b.dyn_sizes->end()
                                    ? found->second
                                    : cobj_darray_size(owner, local, 0);
                        } else {
                              count = cobj_darray_size(owner, local, 0);
                        }
                        if (active && b.collect_refs)
                              b.collect_refs->insert(Z3Builder::VarRef(
                                    Z3Builder::VarRef::SIZE, pidx, 0));
                        for (uint64_t elem = 0; elem < count; ++elem) {
                              if (elem > UINT_MAX) {
                                    b.state_errors.push_back(
                                          "real dynamic array or queue size exceeds supported unique leaf index");
                                    return b.mk_true();
                              }
                              if (b.collect_refs)
                                    b.collect_refs->insert(Z3Builder::VarRef(
                                          Z3Builder::VarRef::ELEM, pidx,
                                          (unsigned)elem));
                              if (b.collect_refs_only) {
                                    leaves.push_back(b.tag_real_constant(0.0));
                                    continue;
                              }
                              double value = 0.0;
                              cobj_real_elem_get_(owner, pid, (unsigned)elem,
                                                  value);
                              bool elem_active = active
                                    && rand_elem_active_(b, b.prop_active,
                                                         pidx, (unsigned)elem);
                              if (!elem_active) {
                                    leaves.push_back(b.tag_real_constant(value));
                                    continue;
                              }
                              leaves.push_back(z3_real_elem_var_(b, pidx,
                                                              (unsigned)elem, true));
                        }
                        continue;
                  }
                  bool active = rand_active_(b, b.prop_active, pidx);
                  uint64_t count = 0;
                  if (active && b.dyn_sizes) {
                        auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
                        count = found != b.dyn_sizes->end()
                              ? found->second
                              : cobj_darray_size(owner, local, 0);
                  } else {
                        count = cobj_darray_size(owner, local, 0);
                  }
                  if (active && b.collect_refs)
                        b.collect_refs->insert(Z3Builder::VarRef(
                              Z3Builder::VarRef::SIZE, pidx, 0));
                  for (uint64_t elem = 0; elem < count; ++elem) {
                        if (b.collect_refs)
                              b.collect_refs->insert(Z3Builder::VarRef(
                                    Z3Builder::VarRef::ELEM, pidx,
                                    (unsigned)elem));
                        if (b.collect_refs_only) {
                              leaves.push_back(Z3_mk_unsigned_int64(
                                    b.ctx, 0,
                                    Z3_mk_bv_sort(b.ctx, operand.width)));
                              continue;
                        }
                        if (active) {
                              Z3_ast var = b.get_elem_var(pidx, operand.width,
                                                          (unsigned)elem);
                              if (operand.sflag) b.signed_vars.insert(var);
                              leaves.push_back(var);
                              continue;
                        }
                        if (rand_elem_active_(b, b.prop_active, pidx,
                                              (unsigned)elem)) {
                              b.state_errors.push_back(
                                    "active dynamic-leaf elements in a mixed "
                                    "unique group are not yet supported");
                              return b.mk_true();
                        }
                        vvp_vector4_t value;
                        if (!cobj_elem_vec4_(owner, local, (unsigned)elem, value)
                            || value.size() != operand.width
                            || !vec4_is_two_state_(value))
                              b.state_checks.push_back({Z3_mk_true(b.ctx),
                                    "unknown or invalid dynamic-array "
                                    "state element in unique constraint"});
                        Z3_ast var = b.get_elem_var(pidx, operand.width,
                                                    (unsigned)elem);
                        if (operand.sflag) b.signed_vars.insert(var);
                        leaves.push_back(var);
                  }
            }
            // Fewer than two expanded leaves is vacuously unique.
            if (leaves.size() < 2)
                  return b.mk_true();
            bool any_real = false, all_real = true;
            for (const Z3_ast&leaf : leaves) {
                  if (b.is_real(leaf)) any_real = true;
                  else all_real = false;
            }
            if (any_real) {
                  if (!all_real) {
                        b.state_errors.push_back(
                              "unique group mixes real and integral leaves");
                        return b.mk_true();
                  }
                  Z3_ast distinct = b.mk_true();
                  for (size_t i = 0; i < leaves.size(); ++i) {
                        for (size_t j = i + 1; j < leaves.size(); ++j) {
                              Z3_ast lhs = z3_to_real_(b, leaves[i]);
                              Z3_ast rhs = z3_to_real_(b, leaves[j]);
                              Z3_ast term = Z3_mk_not(b.ctx,
                                    Z3_mk_fpa_eq(b.ctx, lhs, rhs));
                              b.real_unique_atoms.emplace(term,
                                    make_pair(leaves[i], leaves[j]));
                              Z3_ast both[2] = {distinct, term};
                              distinct = Z3_mk_and(b.ctx, 2, both);
                        }
                  }
                  return distinct;
            }
            unsigned common = 0;
            for (size_t i = 0; i < leaves.size(); ++i)
                  if (b.sv_of(leaves[i]) > common) common = b.sv_of(leaves[i]);
            Z3_ast distinct = b.mk_true();
            for (size_t i = 0; i < leaves.size(); ++i) {
                  for (size_t j = i + 1; j < leaves.size(); ++j) {
                        Z3_ast x = leaves[i];
                        Z3_ast y = leaves[j];
                        if (b.sv_of(x) < common)
                              x = Z3_mk_zero_ext(b.ctx,
                                    common - b.sv_of(x), x);
                        if (b.sv_of(y) < common)
                              y = Z3_mk_zero_ext(b.ctx,
                                    common - b.sv_of(y), y);
                        Z3_ast term = Z3_mk_not(b.ctx, Z3_mk_eq(b.ctx, x, y));
                        Z3_ast both[2] = {distinct, term};
                        distinct = Z3_mk_and(b.ctx, 2, both);
                  }
            }
            return distinct;
      }
      if (op == "heq" || op == "hne") {
            auto index_value = [](IRParser&index, uint64_t&value, string&error) {
                  if (eval_const_ir(index, value)) return true;
                  error = "class-handle constraint index is not constant after foreach expansion";
                  return false;
            };
            vvp_object_t left, right;
            string left_error, right_error;
            read_constraint_handle_(par, b.cobj, b.object_vals, nullptr,
                                    index_value, left, left_error);
            read_constraint_handle_(par, b.cobj, b.object_vals, nullptr,
                                    index_value, right, right_error);
            if (!par.expect(')')) left_error = "malformed class-handle comparison";
            if (!left_error.empty()) b.state_errors.push_back(left_error);
            if (!right_error.empty()) b.state_errors.push_back(right_error);
            bool equal = left == right;
            return Z3_mk_unsigned_int64(b.ctx, op == "heq" ? equal : !equal,
                                       Z3_mk_bv_sort(b.ctx, 1));
      }

      /* A scalar member selected through a conditional class handle. Keep
       * the condition symbolic and attach null/invalid access only to the
       * branch that selects it. Header: MEMBER:WIDTH[:s]. */
      if (op == "hselectfield") {
            string header = par.read_token();
            const char*p = header.c_str();
            char*end = nullptr;
            unsigned long member_ul = strtoul(p, &end, 10);
            if (end == p || *end != ':' || member_ul > UINT_MAX) {
                  b.state_errors.push_back("malformed conditional class-member constraint");
                  capture_balanced_form(par);
                  return b.mk_true();
            }
            p = end + 1;
            unsigned long width_ul = strtoul(p, &end, 10);
            bool sflag = *end == ':' && end[1] == 's' && end[2] == 0;
            if (end == p || width_ul == 0 || width_ul > 64
                || (*end && !sflag)) {
                  b.state_errors.push_back("malformed conditional class-member width");
                  capture_balanced_form(par);
                  return b.mk_true();
            }
            unsigned member = (unsigned)member_ul;
            unsigned width = (unsigned)width_ul;
            unsigned outer_context = b.integral_context_width;
            int outer_sign = b.integral_context_sign;
            b.integral_context_width = 0;
            b.integral_context_sign = -1;
            Z3_ast cond = bv_to_bool(b.ctx, build_z3_atom(par, b));
            b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
            auto index_value = [](IRParser&index, uint64_t&value, string&error) {
                  if (eval_const_ir(index, value)) return true;
                  error = "conditional class-handle index is not constant";
                  return false;
            };
            vvp_object_t yes_object, no_object;
            string yes_error, no_error;
            constraint_handle_failure_t yes_failure = HANDLE_FAILURE_NONE;
            constraint_handle_failure_t no_failure = HANDLE_FAILURE_NONE;
            bool yes_read = read_constraint_handle_(
                  par, b.cobj, b.object_vals, nullptr, index_value,
                  yes_object, yes_error, &yes_failure);
            bool no_read = read_constraint_handle_(
                  par, b.cobj, b.object_vals, nullptr, index_value,
                  no_object, no_error, &no_failure);
            if (!par.expect(')')) {
                  b.state_errors.push_back("malformed conditional class-member constraint");
                  return b.mk_true();
            }
            auto field = [&](const vvp_object_t&object, bool readable,
                             const string&read_error,
                             constraint_handle_failure_t read_failure,
                             Z3_ast validity,
                             Z3_ast&value) {
                  vvp_cobject*owner = readable ? object.peek<vvp_cobject>() : nullptr;
                  bool valid = owner && member < owner->get_defn()->property_count();
                  if (!valid) {
                        if (read_failure == HANDLE_FAILURE_STRUCTURAL
                            || (owner && member >= owner->get_defn()->property_count()))
                              b.state_errors.push_back(read_error.empty()
                                    ? "invalid conditional class-member metadata"
                                    : read_error);
                        else b.side_constraints.push_back(validity);
                        value = Z3_mk_unsigned_int64(
                              b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
                        return;
                  }
                  if (b.graph) {
                        unsigned idx = b.graph->intern(owner, member);
                        if (b.collect_refs) {
                              Z3Builder::VarRef ref = {
                                    Z3Builder::VarRef::PROP, idx, 0
                              };
                              b.collect_refs->insert(ref);
                        }
                        if (b.collect_refs_only) {
                              value = Z3_mk_unsigned_int64(
                                    b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
                              return;
                        }
                        if (b.graph->active(idx)) {
                              value = scalar_property_ref_(b, idx, width, sflag);
                              return;
                        }
                  }
                  vvp_vector4_t data;
                  owner->get_vec4(member, data);
                  uint64_t bits = 0;
                  if (!vec4_to_uint64_(data, bits)) {
                        b.side_constraints.push_back(
                              validity);
                        bits = 0;
                  }
                  value = Z3_mk_unsigned_int64(
                        b.ctx, bits, Z3_mk_bv_sort(b.ctx, width));
                  if (sflag) value = b.tag_signed_constant(value);
            };
            Z3_ast yes, no;
            field(yes_object, yes_read, yes_error, yes_failure,
                  Z3_mk_not(b.ctx, cond), yes);
            field(no_object, no_read, no_error, no_failure, cond, no);
            Z3_ast value = Z3_mk_ite(b.ctx, cond, yes, no);
            b.set_sv(value, width);
            if (sflag) b.signed_vars.insert(value);
            return value;
      }

	/* (qsel ID:W[:s] <index>): one element of a captured caller container,
	 * see qsel_table_s. A constant index selects the element in O(1). */
      if (op == "qsel") {
	    string hdr = par.read_token();
	    string index_ir = capture_balanced_form(par);
	    unsigned id = (unsigned)strtoul(hdr.c_str(), nullptr, 10);
	    unsigned width = 32; bool is_signed = false;
	    {
		  unsigned unused = 0;
		  parse_pws_header(hdr, unused, width, is_signed);
	    }
	    auto found = qsel_tables_.find(id);
	    if (found == qsel_tables_.end()) {
		  b.state_errors.push_back("expired container element table");
		  return Z3_mk_unsigned_int64(b.ctx, 0,
					      Z3_mk_bv_sort(b.ctx, width));
	    }
	    const qsel_table_s&table = *found->second;
	    string element;
	    IRParser constant_index(index_ir);
	    uint64_t selected = 0;
	    if (eval_const_ir(constant_index, selected)) {
		  constant_index.skip_ws();
		  if (constant_index.at_end()) {
			element = selected < table.elements.size()
			      ? table.elements[selected] : table.missing;
		  } else {
			element.clear();
		  }
	    }
	    if (element.empty()) {
		  element = table.missing;
		  for (size_t i = table.elements.size() ; i-- > 0 ; )
			element = "(ite (eq " + index_ir + " c:" + to_string(i)
			      + ":32) " + table.elements[i] + " " + element + ")";
	    }
	    IRParser sub(element);
	    return build_z3_atom(sub, b);
      }

	/* (dsum P:W[:s] OP): array reduction method over a RANDOM dynamic
	 * array or queue (IEEE 1800-2017 7.12.3, 18.5.8.2). Size pass: the
	 * element count is not known yet, so the value is left free and the
	 * array is recorded so that an element pass follows. Element pass:
	 * fold the elements of the solved size, truncated to the element type
	 * as the self-determined reduction result requires. */
      if (op == "dsum") {
	    string hdr = par.read_token();
	    string red = par.read_token();
	    par.skip_ws(); par.expect(')');
	    unsigned local = 0, ewid = 32; bool esig = false;
	    string::size_type colon = hdr.find(':');
	    string path = colon == string::npos ? string() : hdr.substr(0, colon);
	    string width_text = colon == string::npos ? string() : hdr.substr(colon + 1);
	    if (path.empty() || width_text.empty()) {
		  b.state_errors.push_back("malformed dynamic-array reduction header");
		  return b.mk_true();
	    }
	    parse_pws_header(path.substr(path.rfind('.') == string::npos
		  ? 0 : path.rfind('.') + 1) + ":" + width_text, local, ewid, esig);
	    unsigned pidx = 0;
	    if (!resolve_constraint_property_path_(b, path, pidx))
		  return b.mk_true();
	    if (!b.dyn_sizes) {
		  bool seen = false;
		  for (const auto& d : b.dyn_foreach)
			if (d.pidx == pidx && d.leaf == 0 && !d.nested) {
			      seen = true;
			      break;
			}
		  if (!seen) {
			Z3Builder::DynForeach rec;
			rec.pidx = pidx; rec.leaf = 0; rec.nested = false;
			rec.ewid = ewid; rec.esigned = esig; rec.body = string();
			b.dyn_foreach.push_back(rec);
		  }
		  Z3_ast free_value = Z3_mk_fresh_const(
			b.ctx, "dsum", Z3_mk_bv_sort(b.ctx, ewid));
		  if (esig) b.signed_vars.insert(free_value);
		  return free_value;
	    }
	    uint64_t count = 0;
	    auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
	    if (found != b.dyn_sizes->end()) count = found->second;
	    string chain;
	    for (uint64_t i = 0 ; i < count ; i += 1) {
		  string leaf = "(delem " + hdr + " c:" + to_string(i) + ":32)";
		  chain = chain.empty() ? leaf : "(" + red + " " + chain + " " + leaf + ")";
	    }
	    if (chain.empty()) {
		  uint64_t identity = red == "mul" ? 1
			: red == "band" ? (ewid >= 64 ? ~(uint64_t)0
					       : (((uint64_t)1 << ewid) - 1)) : 0;
		  chain = "c:" + to_string((unsigned long long)identity) + ":"
			+ to_string(ewid);
	    }
	    string text = "(trunc:" + to_string(ewid) + (esig ? ":s " : " ")
		  + chain + ")";
	    IRParser sub(text);
	    return build_z3_atom(sub, b);
      }

	/* (dsumw P:RW[:s] OP <template>): array reduction method WITH a with
	 * expression over a RANDOM dynamic array or queue (IEEE 1800-2017
	 * 7.12.3, 18.5.8.2). RW is the with expression's own result type. The
	 * template reads the element and its index through `(delem ..)' and the
	 * loop token L. Size pass: free value; element pass: fold one template
	 * instance per element and truncate to the result type. */
      if (op == "dsumw") {
	    string hdr = par.read_token();
	    string red = par.read_token();
	    string body = capture_balanced_form(par);
	    par.skip_ws(); par.expect(')');
	    unsigned local = 0, rwid = 32; bool rsig = false;
	    string::size_type colon = hdr.find(':');
	    string path = colon == string::npos ? string() : hdr.substr(0, colon);
	    string width_text = colon == string::npos ? string() : hdr.substr(colon + 1);
	    if (path.empty() || width_text.empty()) {
		  b.state_errors.push_back("malformed dynamic-array reduction header");
		  return b.mk_true();
	    }
	    parse_pws_header(path.substr(path.rfind('.') == string::npos
		  ? 0 : path.rfind('.') + 1) + ":" + width_text, local, rwid, rsig);
	    unsigned pidx = 0;
	    if (!resolve_constraint_property_path_(b, path, pidx))
		  return b.mk_true();
	    if (!b.dyn_sizes) {
		  bool seen = false;
		  for (const auto& d : b.dyn_foreach)
			if (d.pidx == pidx && d.leaf == 0 && !d.nested) {
			      seen = true;
			      break;
			}
		  if (!seen) {
			Z3Builder::DynForeach rec;
			rec.pidx = pidx; rec.leaf = 0; rec.nested = false;
			rec.ewid = rwid; rec.esigned = rsig; rec.body = string();
			b.dyn_foreach.push_back(rec);
		  }
		  Z3_ast free_value = Z3_mk_fresh_const(
			b.ctx, "dsumw", Z3_mk_bv_sort(b.ctx, rwid));
		  if (rsig) b.signed_vars.insert(free_value);
		  return free_value;
	    }
	    uint64_t count = 0;
	    auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
	    if (found != b.dyn_sizes->end()) count = found->second;
	    string chain;
	    for (uint64_t i = 0 ; i < count ; i += 1) {
		  string leaf = subst_loop_token(body, i);
		  chain = chain.empty() ? leaf : "(" + red + " " + chain + " " + leaf + ")";
	    }
	    if (chain.empty()) {
		  uint64_t identity = red == "mul" ? 1
			: red == "band" ? (rwid >= 64 ? ~(uint64_t)0
					       : (((uint64_t)1 << rwid) - 1)) : 0;
		  chain = "c:" + to_string((unsigned long long)identity) + ":"
			+ to_string(rwid);
	    }
	    string text = "(trunc:" + to_string(rwid) + (rsig ? ":s " : " ")
		  + chain + ")";
	    IRParser sub(text);
	    return build_z3_atom(sub, b);
      }

	/* A reduction over one row of a rand dynamic array of dynamic arrays.
	 * Its row is selected by the enclosing dynrows expansion. Row sizes are
	 * chosen in the row-size pass; the reduction is folded only in the final
	 * element pass when both the row and its solved size are available. */
      if (op == "dsum2" || op == "dsum2w") {
	    string hdr = par.read_token();
	    unsigned pidx = 0, leaf = 0, width = 0; bool sign = false;
	    if (!parse_nested_pws_header_(hdr, pidx, leaf, width, sign)
		|| !selected_queue_leaf_(b, pidx, leaf)) {
		  b.state_errors.push_back("malformed selected dynamic-array reduction header");
		  capture_balanced_form(par);
		  return b.mk_true();
	    }
	    string red = par.read_token();
	    string body;
	    if (op == "dsum2w") body = capture_balanced_form(par);
	    par.skip_ws(); par.expect(')');
	    if (!b.dyn_sizes || b.row_pass) {
		  Z3_ast free_value = Z3_mk_fresh_const(
			b.ctx, op == "dsum2w" ? "dsum2w" : "dsum2",
			Z3_mk_bv_sort(b.ctx, width));
		  if (sign) b.signed_vars.insert(free_value);
		  return free_value;
	    }
	    uint64_t count = 0;
	    auto found = b.dyn_sizes->find(make_pair(pidx, leaf));
	    if (found != b.dyn_sizes->end()) count = found->second;
	    string chain;
	    for (uint64_t i = 0; i < count; ++i) {
		  string item;
		  if (op == "dsum2w") item = subst_loop_token(body, i);
		  else item = "(delem " + hdr + " c:" + to_string(i) + ":32)";
		  chain = chain.empty() ? item
			: "(" + red + " " + chain + " " + item + ")";
	    }
	    if (chain.empty()) {
		  uint64_t identity = red == "mul" ? 1
			: red == "band" ? (width >= 64 ? ~(uint64_t)0
					       : (((uint64_t)1 << width) - 1)) : 0;
		  chain = "c:" + to_string((unsigned long long)identity) + ":"
			+ to_string(width);
	    }
	    string text = "(trunc:" + to_string(width) + (sign ? ":s " : " ")
		  + chain + ")";
	    IRParser sub(text);
	    return build_z3_atom(sub, b);
      }

	/* Dynamic-array foreach template (IEEE 1800-2017 18.5.8.2).
	 * Size pass: capture the body and contribute `true` (the size
	 * variables elsewhere in the IR still participate). Element
	 * pass: expand the body once per element with the loop token
	 * bound to each index and conjoin the instances. */
      /* (strforeach P body): IEEE 1800-2023 18.5.7.1 treats a string as
       * a dynamic array of bytes indexed 0..N-1. The string is state, so
       * expand over its current characters: L is the index (int) and C the
       * character (byte, signed 8 bits). */
      if (op == "strforeach") {
	    unsigned pidx = (unsigned)strtoul(par.read_token().c_str(), nullptr, 10);
	    string body = capture_balanced_form(par);
	    pidx = b.property_index(pidx);
	    vvp_cobject*owner = b.object(pidx);
	    if (!owner) {
		  b.state_errors.push_back("string foreach property has no owner");
		  return b.mk_true();
	    }
	    string text = owner->get_string(b.local_index(pidx), 0);
	    Z3_ast conj = b.mk_true();
	    for (size_t i = 0 ; i < text.size() ; i += 1) {
		  string inst_text = subst_loop_token(
			subst_loop_token(body, i), (unsigned char)text[i],
			8, true, 'C');
		  IRParser sub(inst_text);
		  Z3_ast inst = bv_to_bool(b.ctx, build_z3_atom(sub, b));
		  Z3_ast args[2] = { conj, inst };
		  conj = Z3_mk_and(b.ctx, 2, args);
	    }
	    return conj;
      }

      if (op == "dynforeach") {
	    string hdr = par.read_token();
	    bool struct_member = !hdr.empty() && hdr[0] == 'S';
	      // `foreach (q[i]) foreach (q[j])' over one array: the inner template
	      // appends @M so its iterator is the token M, not the outer L.
	    char loop_token = 'L';
	    string::size_type at_sign = hdr.find('@');
	    if (at_sign != string::npos && at_sign + 1 < hdr.size()) {
		  loop_token = hdr[at_sign + 1];
		  hdr.erase(at_sign);
	    }
	      // An integral-key associative array appends /KW[:s], its index type.
	    string key_hdr;
	    string::size_type slash = hdr.find('/');
	    if (slash != string::npos) {
		  key_hdr = hdr.substr(slash + 1);
		  hdr.erase(slash);
	    }
	    unsigned pidx = 0, ewid = 0, leaf = 0; bool esig = false;
	    if (struct_member) {
		  unsigned outer = 0, member = 0;
		  const char*text = hdr.c_str() + 1;
		  char*end = nullptr;
		  errno = 0;
		  unsigned long value = strtoul(text, &end, 10);
		  bool valid = end != text && errno != ERANGE && *end == ':'
			&& value <= UINT_MAX;
		  if (valid) { outer = (unsigned)value; text = end + 1; }
		  errno = 0;
		  value = valid ? strtoul(text, &end, 10) : 0;
		  valid = valid && end != text && errno != ERANGE && *end == ':'
			&& value <= UINT_MAX;
		  if (valid) { member = (unsigned)value; text = end + 1; }
		  errno = 0;
		  value = valid ? strtoul(text, &end, 10) : 0;
		  valid = valid && end != text && errno != ERANGE
			&& (*end == 0 || (*end == ':' && end[1] == 's' && end[2] == 0))
			&& value > 0 && value <= UINT_MAX;
		  if (valid) {
			ewid = (unsigned)value;
			esig = *end == ':';
		  }
		  if (!valid || !b.graph || !b.cobj) {
			b.state_errors.push_back("malformed unpacked-struct member foreach header");
			return b.mk_true();
		  }
		  vvp_object_t object;
		  string error;
		  if (!constraint_object_property_(b.cobj, outer, object, error, 0,
						   false)) {
			b.state_errors.push_back(error.empty()
			      ? "invalid unpacked-struct foreach owner" : error);
			return b.mk_true();
		  }
		  vvp_cobject*owner = object.peek<vvp_cobject>();
		  if (!owner || member >= owner->get_defn()->property_count()) {
			b.state_errors.push_back("invalid unpacked-struct foreach member");
			return b.mk_true();
		  }
		  pidx = b.graph->intern(owner, member);
	    }
	    bool nested = hdr.find(":#") != string::npos;
	    if (struct_member) {
		  // pidx is already the member's canonical graph identity.
	    } else if (nested) {
		  if (!parse_nested_pws_header_(hdr, pidx, leaf, ewid, esig)) {
			b.state_errors.push_back("malformed selected queue foreach header");
			return b.mk_true();
		  }
	    } else parse_pws_header(hdr, pidx, ewid, esig);
            if (nested) {
                  if (!key_hdr.empty() || !selected_queue_leaf_(b, pidx, leaf)) {
                        b.state_errors.push_back("unsupported selected queue foreach metadata");
                        return b.mk_true();
                  }
	    } else if (!struct_member) pidx = b.property_index(pidx);
	    string body = capture_balanced_form(par);
            if (nested && body.empty()) {
                  b.state_errors.push_back("malformed selected queue foreach body");
                  return b.mk_true();
            }
	    if (b.row_pass) return b.mk_true();
	    if (!b.dyn_sizes) {
		  bool seen = false;
		  for (const auto& d : b.dyn_foreach)
			if (d.pidx == pidx && d.leaf == leaf
			    && d.nested == nested && d.body == body)
			    { seen = true; break; }
		  if (!seen) {
			Z3Builder::DynForeach rec;
			rec.pidx = pidx; rec.leaf = leaf; rec.nested = nested;
			rec.ewid = ewid; rec.esigned = esig; rec.body = body;
			b.dyn_foreach.push_back(rec);
		  }
		  return b.mk_true();
	    }
	    if (!key_hdr.empty()) {
		    // IEEE 1800-2017/2023 12.7.3: bind L to every existing key.
		  unsigned key_width = (unsigned)strtoul(key_hdr.c_str(), nullptr, 10);
		  bool key_signed = key_hdr.find(":s") != string::npos;
		  vvp_object_t object;
		  b.object(pidx)->get_object(b.local_index(pidx), object, 0);
		  vvp_assoc_base*assoc = object.peek<vvp_assoc_base>();
		  if (!assoc || key_width == 0) {
			b.state_errors.push_back("associative foreach property is not a live integral-key associative array");
			return b.mk_true();
		  }
		  Z3_ast conj = b.mk_true();
		  vvp_vector4_t key;
		  for (bool ok = assoc->first_key(key, key_signed); ok;
		       ok = assoc->next_key(key, key_signed)) {
			if (!vec4_is_two_state_(key)) {
			      b.state_errors.push_back("X/Z associative foreach key");
			      return b.mk_true();
			}
			string inst_text = subst_loop_token_text(body,
			      vec4_ir_constant_(key, key_width, key_signed));
			IRParser sub(inst_text);
			Z3_ast inst = bv_to_bool(b.ctx, build_z3_atom(sub, b));
			Z3_ast args[2] = { conj, inst };
			conj = Z3_mk_and(b.ctx, 2, args);
		  }
		  return conj;
	    }
	    uint64_t count = 0;
	    {
		  auto it = b.dyn_sizes->find(make_pair(pidx, leaf));
		  if (it != b.dyn_sizes->end()) count = it->second;
	    }
	    if (z3_dyndbg())
		  fprintf(stderr, "[z3dyn] dynforeach expand prop=%u count=%llu "
			  "ewid=%u body=<%s>\n", pidx,
			  (unsigned long long)count, ewid, body.c_str());
	    Z3_ast conj = b.mk_true();
	    for (uint64_t i = 0 ; i < count ; i += 1) {
		  string inst_text = subst_loop_token(body, i, 32, true, loop_token);
		  if (z3_dyndbg())
			fprintf(stderr, "[z3dyn]   inst i=%llu text=<%s>\n",
				(unsigned long long)i, inst_text.c_str());
		  IRParser sub(inst_text);
		  Z3_ast inst = bv_to_bool(b.ctx, build_z3_atom(sub, b));
		  Z3_ast args[2] = { conj, inst };
		  conj = Z3_mk_and(b.ctx, 2, args);
	    }
	    return conj;
      }

      /* (dynrows P:W[:s] body): an iterative constraint over the ROWS of a
       * rand dynamic array of dynamic arrays (IEEE 1800-2017 18.5.8.1). The
       * outer size is solved first (size pass). The row loop token R then
       * expands over those rows; a row is leaf R+1, so the size of row R
       * (s:P:#R:..) and its elements ((dynforeach P:#R:..), (delem P:#R:..))
       * reuse the fixed-leaf machinery after "#R:" becomes "#<R+1>:". */
      if (op == "dynrows") {
	    string hdr = par.read_token();
	    unsigned pidx = 0, ewid = 0; bool esig = false;
	    parse_pws_header(hdr, pidx, ewid, esig);
	    pidx = b.property_index(pidx);
	    string body = capture_balanced_form(par);
	    if (!b.dyn_sizes) {
		  bool seen = false;
		  for (const auto& d : b.dyn_foreach)
			if (d.rows && d.pidx == pidx && d.body == body)
			    { seen = true; break; }
		  if (!seen) {
			Z3Builder::DynForeach rec;
			rec.pidx = pidx; rec.leaf = 0; rec.nested = false;
			rec.ewid = ewid; rec.esigned = esig; rec.body = body;
			rec.rows = true;
			b.dyn_foreach.push_back(rec);
		  }
		  return b.mk_true();
	    }
	    uint64_t count = 0;
	    {
		  auto it = b.dyn_sizes->find(make_pair(pidx, 0u));
		  if (it != b.dyn_sizes->end()) count = it->second;
	    }
	    Z3_ast conj = b.mk_true();
	    for (uint64_t row = 0 ; row < count ; row += 1) {
		  string inst_text = subst_loop_token(body, row, 32, true, 'R');
		  for (size_t at = inst_text.find("#R:");
		       at != string::npos; at = inst_text.find("#R:", at))
			inst_text.replace(at, 2, "#" + to_string(row + 1));
		  IRParser sub(inst_text);
		  Z3_ast inst = bv_to_bool(b.ctx, build_z3_atom(sub, b));
		  Z3_ast args[2] = { conj, inst };
		  conj = Z3_mk_and(b.ctx, 2, args);
	    }
	    return conj;
      }

	  /* A foreach over a two-dimensional dynamic array owned by a nested
	   * rand object carries that object's property path through both runtime
	   * expansion passes. */
	  if (op == "xdynrows") {
	    string hdr = par.read_token();
	    string body = capture_balanced_form(par);
	    bool signed_leaf = hdr.size() >= 2 && hdr.substr(hdr.size() - 2) == ":s";
	    if (signed_leaf) hdr.erase(hdr.size() - 2);
	    string::size_type colon = hdr.rfind(':');
	    if (colon == string::npos) {
		  b.state_errors.push_back("malformed nested dynamic rows header");
		  return b.mk_true();
	    }
	    string path = hdr.substr(0, colon);
	    unsigned width = (unsigned)strtoul(hdr.c_str() + colon + 1, nullptr, 10);
	    uint64_t row_count = 0;
	    unsigned pidx = UINT_MAX;
	    if (!resolve_constraint_property_path_(b, path, pidx)) {
		  b.state_errors.push_back("invalid nested dynamic rows property path");
		  return b.mk_true();
	    }
	    const class_type*owner_type = b.type(pidx);
	    if (!owner_type || b.local_index(pidx) >= owner_type->property_count()
		|| !owner_type->property_is_dyn2(b.local_index(pidx))) {
		  b.state_errors.push_back("invalid nested dynamic rows property");
		  return b.mk_true();
	    }
	    row_count = cobj_darray_size(b.object(pidx), b.local_index(pidx), 0);
	    if (b.dyn_sizes) {
		  auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
		  if (found != b.dyn_sizes->end()) row_count = found->second;
	    }
	    if (!b.dyn_sizes) {
		  bool seen = false;
		  for (const auto&d : b.dyn_foreach)
			if (d.rows && d.pidx == pidx && d.body == body) { seen = true; break; }
		  if (!seen) {
			Z3Builder::DynForeach rec;
			rec.pidx = pidx; rec.leaf = 0; rec.nested = false;
			rec.ewid = width; rec.esigned = signed_leaf;
			rec.body = body; rec.rows = true;
			b.dyn_foreach.push_back(rec);
		  }
		  return b.mk_true();
	    }
	    Z3_ast result = b.mk_true();
	    for (uint64_t row = 0; row < row_count; ++row) {
		  string instance = subst_loop_token(body, row, 32, true, 'R');
		  for (size_t at = instance.find("#R:"); at != string::npos;
		       at = instance.find("#R:", at))
			instance.replace(at, 2, "#" + to_string(row + 1));
		  IRParser sub(instance);
		  Z3_ast item = bv_to_bool(b.ctx, build_z3_atom(sub, b));
		  Z3_ast both[2] = { result, item };
		  result = Z3_mk_and(b.ctx, 2, both);
	    }
	    return result;
	  }
	  if (op == "xdynforeach") {
	    string hdr = par.read_token();
	    bool sign = hdr.size() >= 2 && hdr.substr(hdr.size() - 2) == ":s";
	    if (sign) hdr.erase(hdr.size() - 2);
	    string::size_type row_mark = hdr.rfind(":#");
	    if (row_mark == string::npos) {
		  b.state_errors.push_back("malformed nested dynamic foreach header");
		  return b.mk_true();
	    }
	    string path = hdr.substr(0, row_mark);
	    const char*row_text = hdr.c_str() + row_mark + 2;
	    char*end = nullptr;
	    unsigned long leaf = strtoul(row_text, &end, 10);
	    if (end == row_text || *end != ':') {
		  b.state_errors.push_back("malformed nested dynamic foreach row");
		  return b.mk_true();
	    }
	    unsigned width = (unsigned)strtoul(end + 1, nullptr, 10);
	    unsigned pidx = UINT_MAX;
	    if (!resolve_constraint_property_path_(b, path, pidx)) return b.mk_true();
	    string body = capture_balanced_form(par);
	    if (b.row_pass) return b.mk_true();
	    if (!b.dyn_sizes) {
		  Z3Builder::DynForeach rec;
		  rec.pidx = pidx; rec.leaf = (unsigned)leaf;
		  rec.nested = true; rec.ewid = width; rec.esigned = sign;
		  rec.body = body;
		  b.dyn_foreach.push_back(rec);
		  return b.mk_true();
	    }
	    uint64_t count = 0;
	    auto found = b.dyn_sizes->find(make_pair(pidx, (unsigned)leaf));
	    if (found != b.dyn_sizes->end()) count = found->second;
	      /* A one-dimensional array (leaf 0) whose size is not being
		 solved keeps its current size (18.5.8.1). */
	    else if (leaf == 0 && b.type(pidx)
		     && !b.type(pidx)->property_is_dyn2(b.local_index(pidx)))
		  count = cobj_darray_size(b.object(pidx), b.local_index(pidx));
	    Z3_ast result = b.mk_true();
	    for (uint64_t i = 0; i < count; ++i) {
		  string instance = subst_loop_token(body, i);
		  IRParser sub(instance);
		  Z3_ast item = bv_to_bool(b.ctx, build_z3_atom(sub, b));
		  Z3_ast both[2] = { result, item };
		  result = Z3_mk_and(b.ctx, 2, both);
	    }
	    return result;
	  }
	  /* (xdelem path W[:s] idx): an element of a one-dimensional dynamic
	   * array or queue owned by a nested rand object, at an index known
	   * once the enclosing (xdynforeach) has substituted its loop token. */
	  if (op == "xdelem") {
	    string path = par.read_token();
	    string width = par.read_token();
	    uint64_t elem = 0;
	    if (!eval_const_ir(par, elem) || !par.expect(')')) {
		  b.state_errors.push_back("nested dynamic-array foreach index is not constant");
		  return b.mk_true();
	    }
	    bool sign = width.size() >= 2 && width.substr(width.size() - 2) == ":s";
	    if (sign) width.erase(width.size() - 2);
	    return parse_nested_elem(b, "x:" + path + ":" + width + ":d:"
		  + to_string(elem) + (sign ? ":s" : ""));
	  }
	  if (op == "xelem") {
	    string path = par.read_token();
	    string width = par.read_token();
	    uint64_t row = 0, col = 0;
	    if (!eval_const_ir(par, row)) {
		  b.state_errors.push_back("nested dynamic-array foreach row is not constant");
		  return b.mk_true();
	    }
	    if (!eval_const_ir(par, col) || !par.expect(')')) {
		  b.state_errors.push_back("nested dynamic-array foreach index is not constant");
		  return b.mk_true();
	    }
	    return parse_nested_elem(b, "x:" + path + ":" + width
		  + ":dd:" + to_string(row) + ":" + to_string(col));
	  }

      /* Associative foreach over class-valued keys. The key set is state at
	 * randomize time; expand every actual key and let qkeymember read that
	 * key's current scalar state. */
      if (op == "assocforeach") {
	    string property_token = par.read_token();
	    char*end = nullptr;
	    unsigned long local = strtoul(property_token.c_str(), &end, 10);
	    string body = capture_balanced_form(par);
	    if (end == property_token.c_str() || *end) {
		  b.state_errors.push_back("malformed associative foreach constraint");
		  return b.mk_true();
	    }
	    unsigned pidx = b.property_index((unsigned)local);
	    vvp_object_t object;
	    b.object(pidx)->get_object(b.local_index(pidx), object, 0);
	    vvp_assoc_base*assoc = object.peek<vvp_assoc_base>();
	    if (!assoc) {
		  b.state_errors.push_back("associative foreach property is not a live associative array");
		  return b.mk_true();
	    }
	    Z3_ast conjunction = b.mk_true();
	    vvp_cobject*saved_key = b.assoc_foreach_key;
	    const string*saved_string_key = b.assoc_foreach_string_key;
	    size_t saved_pos = b.assoc_foreach_pos;
	    unsigned saved_prop = b.assoc_foreach_prop;
	    auto instance_term = [&](vvp_cobject*key_object, const string*string_key, size_t position) -> bool {
		  IRParser instance(body);
		  b.assoc_foreach_key = key_object;
		  b.assoc_foreach_string_key = string_key;
		  b.assoc_foreach_pos = position;
		  b.assoc_foreach_prop = pidx;
		  Z3_ast term = bv_to_bool(b.ctx, build_z3_atom(instance, b));
		  b.assoc_foreach_key = saved_key;
		  b.assoc_foreach_string_key = saved_string_key;
		  b.assoc_foreach_pos = saved_pos;
		  b.assoc_foreach_prop = saved_prop;
		  instance.skip_ws();
		  if (!instance.at_end()) {
			b.state_errors.push_back("malformed associative foreach body");
			return false;
		  }
		  Z3_ast args[2] = {conjunction, term};
		  conjunction = Z3_mk_and(b.ctx, 2, args);
		  return true;
	    };
	      // Entries are visited in key order; the position addresses the
	      // entry for qkeyelem, and a class key also serves qkeymember.
	    vvp_object_t key;
	    std::string string_key;
	    size_t position = 0;
	    if (assoc->first_key(key)) {
		  do {
			vvp_cobject*key_object = key.peek<vvp_cobject>();
			if (!key_object) {
			      b.state_errors.push_back("associative foreach key is not a class object");
			      return b.mk_true();
			}
			if (!instance_term(key_object, nullptr, position++)) return b.mk_true();
		  } while (assoc->next_key(key));
	    } else if (assoc->first_key(string_key)) {
		  do {
			if (!instance_term(nullptr, &string_key, position++)) return b.mk_true();
		  } while (assoc->next_key(string_key));
	    }
	    return conjunction;
      }

      if (op == "qkeycmp") {
	    string comparison = par.read_token();
	    string encoded = par.read_token();
	    par.skip_ws(); par.expect(')');
	    if (!b.assoc_foreach_string_key || (comparison != "e" && comparison != "n")
		|| encoded.empty() || encoded[0] != 'x' || encoded.size() % 2 != 1
		|| encoded.find_first_not_of("0123456789abcdef", 1) != string::npos) {
		  b.state_errors.push_back("invalid string associative foreach comparison");
		  return b.mk_false();
	    }
	    string literal;
	    for (size_t i = 1; i + 1 < encoded.size(); i += 2)
		  literal += (char)strtoul(encoded.substr(i, 2).c_str(), nullptr, 16);
	    bool equal = *b.assoc_foreach_string_key == literal;
	    return (comparison == "e" ? equal : !equal) ? b.mk_true() : b.mk_false();
      }

      if (op == "qkeymember") {
	    string header = par.read_token();
	    unsigned member = 0, width = 0; bool sign = false;
	    parse_pws_header(header, member, width, sign);
	    par.skip_ws(); par.expect(')');
	    vvp_cobject*key = b.assoc_foreach_key;
	    if (!key || member >= key->get_defn()->property_count()) {
		  b.state_errors.push_back("missing/invalid associative foreach class key member");
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    }
	    if (b.graph) {
		  unsigned idx = b.graph->intern(key, member);
		  return scalar_property_ref_(b, idx, width, sign);
	    }
	    vvp_vector4_t value;
	    key->get_vec4(member, value, 0);
	    if (value.size() != width) {
		  b.state_errors.push_back("associative foreach key member width mismatch");
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    }
	    Z3_ast result;
	    if (!vec4_to_bv_const_(b.ctx, value, width, result)) {
		  b.state_errors.push_back("X/Z associative foreach key member state");
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    }
	    b.set_sv(result, width);
	    if (sign) result = b.tag_signed_constant(result);
	    return result;
      }

	/* (qkeyelem P:W[:s]) -- the element of the entry visited by the
	 * enclosing class- or string-key associative foreach (12.7.3).
	 * (skelem P:W[:s] x<hex>) -- the element stored under a constant
	 * string key. Both address the entry position used by e: leaves. */
      if (op == "qkeyelem" || op == "skelem") {
	    string header = par.read_token();
	    unsigned pidx = 0, width = 32; bool sign = false;
	    parse_pws_header(header, pidx, width, sign);
	    pidx = b.property_index(pidx);
	    string key_hex;
	    if (op == "skelem") key_hex = par.read_token();
	    par.skip_ws(); par.expect(')');
	    size_t position = SIZE_MAX;
	    if (op == "qkeyelem") {
		  if (b.assoc_foreach_prop == pidx)
			position = b.assoc_foreach_pos;
	    } else if (b.cobj && key_hex.size() % 2 == 1 && key_hex[0] == 'x') {
		  string wanted;
		  for (size_t i = 1; i + 1 < key_hex.size(); i += 2)
			wanted += (char)strtoul(key_hex.substr(i, 2).c_str(), nullptr, 16);
		  vvp_object_t object;
		  b.object(pidx)->get_object(b.local_index(pidx), object, 0);
		  vvp_assoc_base*assoc = object.peek<vvp_assoc_base>();
		  std::string key;
		  size_t index = 0;
		  for (bool more = assoc && assoc->first_key(key); more;
		       more = assoc->next_key(key), ++index)
			if (key == wanted) {
			      position = index;
			      break;
			}
	    }
	    if (position == SIZE_MAX || position > UINT_MAX) {
		  b.state_errors.push_back(op == "qkeyelem"
			? "associative foreach element outside its foreach"
			: "associative array constraint string key does not exist "
			  "(IEEE 1800-2017/2023 7.8.6)");
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    }
	    if (b.collect_refs) {
		  Z3Builder::VarRef ref = {
			Z3Builder::VarRef::ELEM, pidx, (unsigned)position
		  };
		  b.collect_refs->insert(ref);
	    }
	    if (b.collect_refs_only)
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    Z3_ast var = b.get_elem_var(pidx, width, (unsigned)position);
	    if (sign) b.signed_vars.insert(var);
	    return var;
      }

	/* Element reference within an expanded dynforeach body:
	 * (delem P:W[:s] <const-index-ir>) -> element variable. */
      /* (qmelem <qprop>:<member>:<width>[:s] <const-index-ir>) */
      if (op == "qmelem") {
	    string hdr = par.read_token();
	    unsigned qprop = 0, member = 0, width = 32; bool sflag = false;
	    { const char*c = hdr.c_str();
	      qprop = (unsigned)atoi(c);
	      while (*c && *c != ':') ++c;
	      if (*c == ':') { member = (unsigned)atoi(c+1); ++c; }
	      while (*c && *c != ':') ++c;
	      if (*c == ':') { width = (unsigned)atoi(c+1); ++c; }
	      while (*c && *c != ':') ++c;
	      sflag = (*c == ':' && c[1] == 's'); }
	    if (width == 0) width = 32;
	    uint64_t idx64 = 0;
	    bool ok = eval_const_ir(par, idx64);
	    par.skip_ws(); par.expect(')');
            vvp_object_t element;
            string error;
            if (!ok) error = "object-member constraint index is not constant after foreach expansion";
            else constraint_object_element_(b.cobj, qprop, idx64, element, error);
            vvp_cobject*owner = element.peek<vvp_cobject>();
            if (error.empty() && (!owner || member >= owner->get_defn()->property_count()))
                  error = "null/invalid constraint object member";
            if (!error.empty()) {
                  b.state_errors.push_back(error);
                  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
            }
            if (b.graph) {
                  unsigned idx = b.graph->intern(owner, member);
                  return scalar_property_ref_(b, idx, width, sflag);
            }
	    if (b.collect_refs_only)
		  return Z3_mk_unsigned_int64(b.ctx, 0,
					      Z3_mk_bv_sort(b.ctx, width));
	    Z3_ast var = b.get_qelem_var(qprop, (unsigned)idx64, member, width);
	    if (sflag) b.signed_vars.insert(var);
	    return var;
      }

      /* Fixed unpacked-array selection. The compiler supplies each declared
       * dimension as LOW:WIDTH followed by its index expressions. Build the
       * selection from the existing e: leaves. An invalid index in a
       * constraint is an evaluation error regardless of element type;
       * retain symbolic validity for a random selector. */
      if (op == "fsel") {
	    string hdr = par.read_token();
	    unsigned pidx, width; bool sflag;
	    parse_pws_header(hdr, pidx, width, sflag);
	    bool real_leaf = hdr.size() >= 2
		  && hdr.compare(hdr.size() - 2, 2, ":r") == 0;
	    pidx = b.property_index(pidx);
	    string count_token = par.read_token();
	    if (count_token.compare(0, 2, "c:") != 0) {
		  b.state_errors.push_back("malformed fixed-array selection rank");
		  return b.mk_true();
	    }
	    char*end = nullptr;
	    unsigned long count = strtoul(count_token.c_str() + 2, &end, 10);
	    if (end == count_token.c_str() + 2 || *end || count == 0) {
		  b.state_errors.push_back("invalid fixed-array selection rank");
		  return b.mk_true();
	    }
	    string state_token = par.read_token();
	    if (state_token.compare(0, 2, "c:") != 0
		|| state_token.size() == 2) {
		  b.state_errors.push_back("invalid fixed-array selection state kind");
		  return b.mk_true();
	    }
	    unsigned long two_state = strtoul(state_token.c_str() + 2, &end, 10);
	    if (end == state_token.c_str() + 2 || *end || two_state > 1
		|| (real_leaf && !two_state)) {
		  b.state_errors.push_back("invalid fixed-array selection state kind");
		  return b.mk_true();
	    }
	    vector<int64_t> lows(count);
	    vector<unsigned long> spans(count);
	    unsigned long words = 1;
	    for (unsigned long dim = 0; dim < count; ++dim) {
		  string descriptor = par.read_token();
		  char*colon = nullptr;
		  long long parsed_low = strtoll(descriptor.c_str(), &colon, 10);
		  if (colon == descriptor.c_str() || *colon != ':') {
			b.state_errors.push_back("malformed fixed-array selection dimension");
			return b.mk_true();
		  }
		  lows[dim] = (int64_t)parsed_low;
		  spans[dim] = strtoul(colon + 1, &end, 10);
		  if (end == colon + 1 || *end || spans[dim] == 0
		      || words > UINT_MAX / spans[dim]) {
			b.state_errors.push_back("invalid fixed-array selection dimension");
			return b.mk_true();
		  }
		  words *= spans[dim];
	    }
	    vector<Z3_ast> indices;
	    set<Z3Builder::VarRef> index_refs;
	    set<Z3Builder::VarRef>*saved_refs = b.collect_refs;
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    b.collect_refs = &index_refs;
	    indices.reserve(count);
	    for (unsigned long dim = 0; dim < count; ++dim)
		  indices.push_back(build_z3_atom(par, b));
	    b.collect_refs = saved_refs;
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    if (saved_refs) saved_refs->insert(index_refs.begin(), index_refs.end());
	    par.skip_ws(); par.expect(')');
	    Z3_ast valid = Z3_mk_false(b.ctx);
	    vector<Z3_ast> matches(words);
	    unsigned result_width = real_leaf ? 64 : width;
	    Z3_ast selected = Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, result_width));
	    for (unsigned long word = words; word-- > 0;) {
		  unsigned long ordinal = word;
		  Z3_ast match = Z3_mk_true(b.ctx);
		  for (size_t dim = count; dim-- > 0;) {
			unsigned long digit = ordinal % spans[dim];
			ordinal /= spans[dim];
			if ((uint64_t)digit > (uint64_t)INT64_MAX
			    || lows[dim] > INT64_MAX - (int64_t)digit) {
			      b.state_errors.push_back(
			            "fixed-array declared index exceeds signed 64-bit representation");
			      return b.mk_true();
			}
			int64_t declared_value = lows[dim] + (int64_t)digit;
			Z3_ast equal = constraint_index_equal_(b, indices[dim],
			      declared_value);
			Z3_ast both[2] = {match, equal};
			match = Z3_mk_and(b.ctx, 2, both);
		  }
		  matches[word] = match;
		  if (b.collect_refs) {
			Z3Builder::VarRef ref = {Z3Builder::VarRef::ELEM, pidx, (unsigned)word};
			b.collect_refs->insert(ref);
		  }
		  if (!real_leaf) {
			Z3_ast leaf = b.collect_refs_only
			      ? Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width))
			      : b.get_elem_var(pidx, width, (unsigned)word);
			if (sflag) b.signed_vars.insert(leaf);
			selected = Z3_mk_ite(b.ctx, match, leaf, selected);
		  }
		  Z3_ast either[2] = {valid, match};
		  valid = Z3_mk_or(b.ctx, 2, either);
	    }
	    {
		  Z3_lbool validity = b.collect_refs_only
			? Z3_L_UNDEF : state_guard_truth_(b, valid, index_refs);
		  if (validity == Z3_L_UNDEF) {
		    if (!b.collect_refs_only && b.collect_preferences) {
			Z3Builder::StateCheck check = {
			      Z3_mk_not(b.ctx, valid),
			      two_state ? "invalid fixed-array index in constraint"
			                : "invalid 4-state fixed-array index in constraint"
			};
			b.state_checks.push_back(check);
			vector<Z3_ast> unknown_matches;
			for (unsigned long word = 0; word < words; ++word) {
			      if (two_state) break;
			      if (rand_elem_active_(b, b.prop_active, pidx,
			                            (unsigned)word)) continue;
			      vvp_vector4_t value;
			      b.object(pidx)->get_vec4(
			            b.local_index(pidx), value, (unsigned)word);
			      if (!vec4_is_two_state_(value))
			            unknown_matches.push_back(matches[word]);
			}
			if (!unknown_matches.empty()) {
			      Z3_ast selected_unknown = unknown_matches.size() == 1
			            ? unknown_matches[0]
			            : Z3_mk_or(b.ctx, (unsigned)unknown_matches.size(),
			                       unknown_matches.data());
			      Z3Builder::StateCheck unknown_check = {
			            selected_unknown,
			            "X/Z fixed-array state element in constraint"
			      };
			      b.state_checks.push_back(unknown_check);
			}
		    }
		  }
		  else if (validity == Z3_L_FALSE) {
			b.state_errors.push_back(
			      two_state ? "invalid fixed-array index in constraint"
			                : "invalid 4-state fixed-array index in constraint");
			if (real_leaf) return b.tag_real_constant(0.0);
		  }
		  else for (unsigned long word = 0; word < words; ++word) {
			if (two_state && !real_leaf) break;
			if (state_guard_truth_(b, matches[word], index_refs)
			    != Z3_L_TRUE) continue;
			if (real_leaf)
			      return fixed_real_leaf_(b, pidx, (unsigned)word, width);
			if (!rand_elem_active_(b, b.prop_active, pidx, (unsigned)word)) {
			      vvp_vector4_t value;
			      b.object(pidx)->get_vec4(
				    b.local_index(pidx), value, (unsigned)word);
			      if (!vec4_is_two_state_(value))
				    b.state_errors.push_back(
					  "X/Z fixed-array state element in constraint");
			}
			break;
		  }
	    }
	    if (real_leaf) {
		  if (b.collect_refs_only) return b.tag_real_constant(0.0);
		  for (unsigned long word = words; word-- > 0;) {
			Z3_ast leaf = fixed_real_leaf_(b, pidx, (unsigned)word, width);
			selected = Z3_mk_ite(b.ctx, matches[word], leaf, selected);
		  }
		  b.mark_real(selected);
	    }
	    b.set_sv(selected, result_width);
	    if (sflag) b.signed_vars.insert(selected);
	    return selected;
      }

	/* Scope randomization of a fixed unpacked array flattens each declared
	 * element into an ordinary scope argument. Select the matching argument
	 * while retaining the source index expression (which may itself depend on
	 * another random argument). */
      if (op == "ascope") {
	    string hdr = par.read_token();
	    unsigned start = 0, width = 32; bool sign = false;
	    { const char*c = hdr.c_str(); char*end = nullptr;
	      start = (unsigned)strtoul(c, &end, 10);
	      if (end == c || *end++ != ':') {
		    b.state_errors.push_back("malformed scope fixed-array header");
		    return b.mk_true();
	      }
	      width = (unsigned)strtoul(end, &end, 10);
	      sign = *end == ':' && end[1] == 's';
	    }
	    string range = par.read_token();
	    char*colon = nullptr;
	    long long low = strtoll(range.c_str(), &colon, 10);
	    char*end = nullptr;
	    unsigned long count = colon && *colon == ':'
		  ? strtoul(colon + 1, &end, 10) : 0;
	    if (!width || count == 0 || !colon || *colon != ':'
		|| end == colon + 1 || *end || count > UINT_MAX
		|| start > UINT_MAX - count) {
		  b.state_errors.push_back("invalid scope fixed-array dimensions");
		  return b.mk_true();
	    }
	    set<Z3Builder::VarRef> index_refs;
	    set<Z3Builder::VarRef>*saved_refs = b.collect_refs;
	    b.collect_refs = &index_refs;
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast index = build_z3_atom(par, b);
	    b.collect_refs = saved_refs;
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    if (saved_refs) saved_refs->insert(index_refs.begin(), index_refs.end());
	    par.skip_ws(); par.expect(')');
	    Z3_ast selected = Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
	    for (unsigned long ordinal = count; ordinal-- > 0;) {
		  if (ordinal > (unsigned long)INT64_MAX
		      || low > INT64_MAX - (long long)ordinal) {
			b.state_errors.push_back(
			      "scope fixed-array index exceeds signed 64-bit representation");
			return selected;
		  }
		  unsigned arg = start + (unsigned)ordinal;
		  if (b.collect_refs) {
			Z3Builder::VarRef ref = {
			      Z3Builder::VarRef::PROP, arg, 0
			};
			b.collect_refs->insert(ref);
		  }
		  Z3_ast value = b.collect_refs_only
			? Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, width))
			: b.get_prop_var(arg, width);
		  Z3_ast equal = constraint_index_equal_(b, index,
			  low + (long long)ordinal);
		  selected = Z3_mk_ite(b.ctx, equal, value, selected);
		  if (sign) b.signed_vars.insert(value);
	    }
	    b.set_sv(selected, width);
	    if (sign) b.signed_vars.insert(selected);
	    return selected;
      }

      /* A selected field of an unpacked parameter array. The leaves are
       * compile-time constants, but the index remains a solver expression.
       * An x leaf is an error only when selected (18.3); Table 7-1 gives an
       * invalid index zero for a 2-state field and X for a 4-state field. */
      if (op == "psel") {
            auto malformed = [&](const char*message) {
                  b.state_errors.push_back(message);
                  capture_balanced_form(par);
                  return b.mk_true();
            };
            string header = par.read_token();
            char*end = nullptr;
            errno = 0;
            unsigned long parsed_width = strtoul(header.c_str(), &end, 10);
            bool is_signed = *end == ':' && end[1] == 's' && end[2] == 0;
            if (end == header.c_str() || errno == ERANGE
                || parsed_width == 0 || parsed_width > UINT_MAX
                || (*end && !is_signed))
                  return malformed("invalid parameter-array selection width");
            unsigned width = (unsigned)parsed_width;
            string state = par.read_token();
            if (state != "c:0" && state != "c:1")
                  return malformed("invalid parameter-array selection state kind");
            bool two_state = state == "c:1";
            string dimension = par.read_token();
            errno = 0;
            long long low = strtoll(dimension.c_str(), &end, 10);
            if (end == dimension.c_str() || errno == ERANGE || *end != ':')
                  return malformed("malformed parameter-array selection dimension");
            const char*span_text = end + 1;
            errno = 0;
            unsigned long span = strtoul(span_text, &end, 10);
            if (end == span_text || *span_text == '-' || errno == ERANGE
                || *end || span == 0 || span > UINT_MAX
                || low > INT64_MAX - (int64_t)(span - 1))
                  return malformed("invalid parameter-array selection dimension");

            unsigned outer_context = b.integral_context_width;
            int outer_sign = b.integral_context_sign;
            b.integral_context_width = 0;
            b.integral_context_sign = -1;
            IRParser index_shape = par;
            constraint_integral_type_t index_type;
            bool known_index_shape = infer_constraint_integral_type_(
                  index_shape, index_type);
            if (!known_index_shape) {
                  IRParser unknown_index = par;
                  if (unknown_index.read_token().compare(0, 5, "xbad:") != 0) {
                        b.integral_context_width = outer_context;
                        b.integral_context_sign = outer_sign;
                        return malformed("unsupported parameter-array selection index");
                  }
            }
            const char*index_start = par.p;
            Z3_ast index = build_z3_atom(par, b);
            b.integral_context_width = outer_context;
            b.integral_context_sign = outer_sign;
            if (par.p == index_start
                || (known_index_shape && par.p != index_shape.p))
                  return malformed("missing parameter-array selection index");
            unsigned index_width = b.sv_of(index);
            if (index_width == UINT_MAX)
                  return malformed("parameter-array selection index is too wide");
            unsigned common = max(index_width, 64u) + 1;
            Z3_ast selected = Z3_mk_unsigned_int64(
                  b.ctx, 0, Z3_mk_bv_sort(b.ctx, width));
            Z3_ast valid = Z3_mk_false(b.ctx);
            for (unsigned long slot = 0; slot < span; ++slot) {
                  par.skip_ws();
                  // A leaf wider than 64 bits is the (concat c:.. c:..) chain of
                  // 64-bit chunks; build it as an ordinary constant expression.
                  Z3_ast wide_word = nullptr;
                  string leaf;
                  if (*par.p == '(') {
                        const char*leaf_start = par.p;
                        wide_word = build_z3_atom(par, b);
                        if (par.p == leaf_start || !wide_word
                            || b.bv_width_(wide_word) != width)
                              return malformed("malformed wide parameter-array selection leaf");
                  } else {
                        leaf = par.read_token();
                  }
                  bool unknown = leaf == "x";
                  if (leaf.compare(0, 5, "xbad:") == 0) {
		const char*text = leaf.c_str() + 5;
		char*unknown_end = nullptr;
		unsigned long unknown_width = strtoul(text, &unknown_end, 10);
		bool unknown_signed = unknown_end && *unknown_end == ':'
		      && unknown_end[1] == 's' && unknown_end[2] == 0;
		if (unknown_end == text || unknown_width != width
		    || (*unknown_end && !unknown_signed))
		      return malformed("invalid unknown parameter-array selection leaf");
		unknown = true;
                  }
                  uint64_t value = 0;
                  if (wide_word) {
                        // fall through with the built word below
                  } else if (!unknown) {
                        if (leaf.compare(0, 2, "c:") != 0)
                              return malformed("malformed parameter-array selection leaf");
                        const char*text = leaf.c_str() + 2;
                        if (*text == '-')
                              return malformed("malformed parameter-array selection leaf");
                        errno = 0;
                        value = strtoull(text, &end, 10);
                        if (end == text || errno == ERANGE || *end != ':')
                              return malformed("malformed parameter-array selection leaf");
                        const char*width_text = end + 1;
                        errno = 0;
                        unsigned long leaf_width = strtoul(width_text, &end, 10);
                        if (end == width_text || errno == ERANGE || *end
                            || leaf_width != width
                            || (width < 64 && (value >> width) != 0))
                              return malformed("invalid parameter-array selection leaf width/value");
                  } else if (two_state) {
                        return malformed("X/Z leaf in 2-state parameter-array selection");
                  }

                  int64_t declared_index = low + (int64_t)slot;
                  Z3_ast declared = b.tag_signed_constant(Z3_mk_unsigned_int64(
                        b.ctx, (uint64_t)declared_index,
                        Z3_mk_bv_sort(b.ctx, 64)));
                  Z3_ast match = Z3_mk_eq(b.ctx,
                        b.coerce(index, common), b.coerce(declared, common));
                  if (unknown) {
                        if (!b.collect_refs_only && b.collect_preferences)
                              b.state_checks.push_back({match,
                                    "X/Z parameter-array element in constraint"});
                  } else {
                        Z3_ast word = wide_word ? wide_word
                              : Z3_mk_unsigned_int64(
                                    b.ctx, value, Z3_mk_bv_sort(b.ctx, width));
                        selected = Z3_mk_ite(b.ctx, match, word, selected);
                  }
                  Z3_ast either[2] = {valid, match};
                  valid = Z3_mk_or(b.ctx, 2, either);
            }
            if (!par.expect(')'))
                  return malformed("malformed parameter-array selection leaf count");
            if (!two_state && !b.collect_refs_only && b.collect_preferences)
                  b.state_checks.push_back({Z3_mk_not(b.ctx, valid),
                        "invalid 4-state parameter-array index in constraint"});
            b.set_sv(selected, width);
            if (is_signed) b.signed_vars.insert(selected);
            return selected;
      }

      if (op == "delem") {
	    string hdr = par.read_token();
	    unsigned pidx = 0, ewid = 32; bool esig = false;
	    bool real_leaf = hdr.size() >= 2
		  && hdr.compare(hdr.size() - 2, 2, ":r") == 0;
	    if (hdr.find(":#") != string::npos) {
		  unsigned leaf = 0;
		  if (!parse_nested_pws_header_(hdr, pidx, leaf, ewid, esig)) {
			b.state_errors.push_back("malformed selected queue element header");
			return Z3_mk_unsigned_int64(b.ctx, 0,
						   Z3_mk_bv_sort(b.ctx, 32));
		  }
		  if (!selected_queue_leaf_(b, pidx, leaf)) {
			b.state_errors.push_back("unsupported selected queue element metadata");
			return Z3_mk_unsigned_int64(b.ctx, 0,
						   Z3_mk_bv_sort(b.ctx, ewid));
		  }
		  unsigned local = b.local_index(pidx);
		  uint64_t index = 0;
		  bool ok = eval_const_ir(par, index);
		  par.skip_ws();
		  ok = par.expect(')') && ok;
		  if (!ok || index > UINT_MAX) {
			b.state_errors.push_back("selected queue element index is not a supported constant");
			return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
		  }
		  Z3Builder::VarRef ref = {Z3Builder::VarRef::NESTED_ELEM,
					 pidx, leaf, (unsigned)index};
		  if (b.collect_refs) b.collect_refs->insert(ref);
		  if (b.collect_refs_only)
			return Z3_mk_unsigned_int64(b.ctx, 0,
						   Z3_mk_bv_sort(b.ctx, ewid));
		  bool active = rand_nested_elem_active_(b, b.prop_active,
						  pidx, leaf, (unsigned)index);
		  if ((b.dyn_sizes && !b.row_pass) || !active) {
			uint64_t count = cobj_darray_size(b.object(pidx), local, leaf);
			if (b.dyn_sizes) {
			  auto found = b.dyn_sizes->find(make_pair(pidx, leaf));
			  if (found != b.dyn_sizes->end()) count = found->second;
			}
			if (index >= count) {
			  ostringstream msg;
			  msg << "selected queue element " << index
			      << " is outside property " << pidx << " leaf "
			      << leaf << " size " << count;
			  b.absent_elems.push_back({Z3_mk_fresh_const(b.ctx, "absent",
				      Z3_mk_bv_sort(b.ctx, ewid)), msg.str(),
				      b.constraint_guards});
			  return b.absent_elems.back().var;
			}
		  }
		  Z3_ast var = b.get_elem_var(pidx, ewid, (unsigned)index,
						leaf, true);
		  if (!active && b.collect_preferences) {
			vvp_vector4_t state;
			if (!cobj_elem_vec4_(b.object(pidx), local,
			      (unsigned)index, state, leaf)
			    || state.size() != ewid
			    || !vec4_is_two_state_(state))
			  b.state_checks.push_back({Z3_mk_true(b.ctx),
			      "unknown selected queue state element in constraint"});
		  }
		  if (esig) b.signed_vars.insert(var);
		  return var;
	    }
	    string::size_type colon = hdr.find(':');
	    string path = colon == string::npos ? string() : hdr.substr(0, colon);
	    string width_text = colon == string::npos ? string() : hdr.substr(colon + 1);
	    if (path.empty() || width_text.empty()) {
		  b.state_errors.push_back("malformed dynamic-array element header");
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    }
	    parse_pws_header(path.substr(path.rfind('.') == string::npos
		  ? 0 : path.rfind('.') + 1) + ":" + width_text,
		  pidx, ewid, esig);
	    if (!resolve_constraint_property_path_(b, path, pidx))
		  return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    vvp_assoc_base*assoc = nullptr;
	    if (b.cobj) {
		  vvp_object_t object;
		  b.object(pidx)->get_object(b.local_index(pidx), object, 0);
		  assoc = object.peek<vvp_assoc_base>();
	    }
	    uint64_t idx64 = 0;
	    bool ok;
	    if (assoc) {
		    // The index is a key (12.7.3): evaluate it exactly, cast it to
		    // the key width, and address that key's entry position.
		  Z3Builder scratch(b.ctx, b.defn, b.cobj);
		  Z3_ast index = build_z3_atom(par, scratch);
		  par.skip_ws(); par.expect(')');
		  ok = false;
		  vvp_vector4_t key;
		  size_t position = 0;
		  for (bool more = assoc->first_key(key); more && index;
		       more = assoc->next_key(key), ++position) {
			unsigned kw = key.size();
			unsigned iw = bv_width(b.ctx, index);
			Z3_ast cast = index;
			if (iw > kw) cast = Z3_mk_extract(b.ctx, kw - 1, 0, index);
			else if (iw < kw)
			      cast = scratch.is_signed(index)
				    ? Z3_mk_sign_ext(b.ctx, kw - iw, index)
				    : Z3_mk_zero_ext(b.ctx, kw - iw, index);
			Z3_ast key_value;
			if (!vec4_to_bv_const_(b.ctx, key, kw, key_value)) continue;
			Z3_ast same = Z3_simplify(b.ctx, Z3_mk_eq(b.ctx,
			      scratch.resolve_constant_aliases(cast), key_value));
			if (Z3_get_bool_value(b.ctx, same) == Z3_L_TRUE) {
			      idx64 = position;
			      ok = true;
			      break;
			}
		  }
		  if (!ok) {
			b.state_errors.push_back("associative array constraint "
			      "key does not exist or is not constant (IEEE 1800-2017/2023 7.8.6)");
			return Z3_mk_unsigned_int64(b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
		  }
	    } else {
		  ok = eval_const_ir(par, idx64);
		  if (!ok) {
			const char*index_start = par.p;
			bool overflow = false, negative = false;
			bool state_value = false, has_refs = false;
			ok = eval_runtime_integral_ir(par, b, idx64, overflow,
				      &negative, &state_value, nullptr, &has_refs)
			      && state_value && has_refs && !overflow;
			if (!ok) par.p = index_start;
		  }
		  par.skip_ws(); par.expect(')');
	    }
	    if (real_leaf) {
		  if (ewid != 64) {
			b.state_errors.push_back(
			      "invalid real dynamic array element width in constraint");
			return b.tag_real_constant(0.0);
		  }
		  if (b.collect_refs_only) return b.tag_real_constant(0.0);
		  vvp_cobject*owner = b.object(pidx);
		  const class_type*type = owner ? owner->get_defn() : nullptr;
		  unsigned pid = owner ? b.local_index(pidx) : UINT_MAX;
		  const string base = type && pid < type->property_count()
			? type->property_base_type(pid) : string();
		  if (!owner || !type || pid >= type->property_count()
		      || !type->property_dimensions(pid).empty()
		      || !z3_real_container_type_(base)) {
			b.state_errors.push_back(
			      "invalid real dynamic array or queue state property in constraint");
			return b.tag_real_constant(0.0);
		  }
		  bool prop_active = rand_active_(b, b.prop_active, pidx);
		  if (!ok) {
			b.state_errors.push_back("real dynamic array constraint "
			      "element index is not constant after expansion");
			return b.tag_real_constant(0.0);
		  }
		  if (b.collect_refs)
			b.collect_refs->insert(Z3Builder::VarRef(
			      Z3Builder::VarRef::ELEM, pidx, (unsigned)idx64));
		  if (prop_active && !b.dyn_sizes && b.graph
		      && b.graph->size_active(pidx)) {
			Z3_ast var = z3_real_elem_var_(b, pidx, (unsigned)idx64, true);
			b.dynamic_elem_reads.push_back({var, b.constraint_guards});
			return var;
		  }
		  vvp_object_t collection;
		  owner->get_object(pid, collection, 0);
		  vvp_darray*da = collection.peek<vvp_darray>();
		  uint64_t count = da ? da->get_size() : 0;
		  if (prop_active && b.dyn_sizes) {
			auto found = b.dyn_sizes->find(make_pair(pidx, 0u));
			if (found != b.dyn_sizes->end()) count = found->second;
		  }
		  if (idx64 > UINT_MAX || idx64 >= count || !da) {
			ostringstream msg;
			msg << "real dynamic array constraint element index "
			    << idx64 << " is outside property " << pidx
			    << " size " << count;
			Z3_ast absent = Z3_mk_fresh_const(b.ctx, "absent",
			      Z3_mk_bv_sort(b.ctx, 64));
			b.mark_real(absent);
			b.absent_elems.push_back({absent, msg.str(),
			      b.constraint_guards});
			return absent;
		  }
		  double value = 0.0;
		  cobj_real_elem_get_(owner, pid, (unsigned)idx64, value);
		  bool elem_active = prop_active
			&& rand_elem_active_(b, b.prop_active, pidx,
					     (unsigned)idx64);
		  if (!elem_active)
			return b.tag_real_constant(value);
		  return z3_real_elem_var_(b, pidx, (unsigned)idx64, true);
	    }
	    /* Element identities are represented by an unsigned leaf index.  Do
	     * not truncate a wider constant into a different live element.  Keep
	     * the full value in the parse error so every caller rejects the form
	     * before planning or sampling. */
	    if (ok && idx64 > UINT_MAX) {
		  ostringstream msg;
		  msg << "dynamic array constraint element index " << idx64
		      << " exceeds the supported index representation";
		  b.state_errors.push_back(msg.str());
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    }
	    /* Planning precedes the size solve. An active dynamic element may be
	     * created by that solve, so retain its typed dependency without
	     * comparing it with the old container bound. The normal/second pass
	     * below validates the solved bound before enforcing the element. */
	    if (ok && b.collect_refs_only && b.graph
	        && b.graph->size_active(pidx)) {
		  if (b.collect_refs) {
			Z3Builder::VarRef ref = {
			      Z3Builder::VarRef::ELEM, pidx, (unsigned)idx64
			};
			b.collect_refs->insert(ref);
		  }
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    }
	    if (ok && !b.dyn_sizes && b.graph
	        && b.graph->size_active(pidx)) {
		  if (b.collect_refs) {
			Z3Builder::VarRef ref = {
			      Z3Builder::VarRef::ELEM, pidx, (unsigned)idx64
			};
			b.collect_refs->insert(ref);
		  }
		  Z3_ast var = b.get_elem_var(pidx, ewid, (unsigned)idx64);
		  b.dynamic_elem_reads.push_back({var, b.constraint_guards});
		  if (esig) b.signed_vars.insert(var);
		  return var;
	    }
	    /* A scope-randomized queue has no class receiver. Its exact bound is
	     * established before the element pass; retain this symbolic leaf in
	     * the preliminary size proof without reading class storage. */
	    if (ok && !b.dyn_sizes && !b.cobj) {
		  Z3_ast var = b.get_elem_var(pidx, ewid, (unsigned)idx64);
		  if (esig) b.signed_vars.insert(var);
		  return var;
	    }
	    uint64_t count = 0;
	    bool have_count = false;
	    if (b.dyn_sizes) {
		  auto it = b.dyn_sizes->find(make_pair(pidx, 0u));
		  if (it != b.dyn_sizes->end()) {
			count = it->second;
			have_count = true;
		  }
	    }
	    /* Inactive dynamic arrays are absent from the solved-size map.  Their
	     * elements are state, so bound direct element references with the
	     * current object size and let the normal state pinning constrain the
	     * element value. */
	    if (!have_count) {
		  count = cobj_darray_size(b.object(pidx), b.local_index(pidx));
		  have_count = true;
	    }
	    if (!ok || idx64 >= count) {
		  ostringstream msg;
		  msg << "dynamic array constraint element index ";
		  if (!ok)
			msg << "is not constant after expansion";
		  else
			msg << idx64 << " is outside property " << pidx
			    << " size " << count;
		  if (ok && !b.collect_refs_only) {
			Z3Builder::AbsentElem absent = {
			      Z3_mk_fresh_const(b.ctx, "absent",
				    Z3_mk_bv_sort(b.ctx, ewid)),
			      msg.str(), b.constraint_guards
			};
			b.absent_elems.push_back(absent);
			return absent.var;
		  }
		  b.state_errors.push_back(msg.str());
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    }
	    if (b.collect_refs) {
		  Z3Builder::VarRef ref = {
			Z3Builder::VarRef::ELEM, pidx, (unsigned)idx64
		  };
		  b.collect_refs->insert(ref);
	    }
	    if (b.collect_refs_only)
		  return Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_mk_bv_sort(b.ctx, ewid));
	    Z3_ast var = b.get_elem_var(pidx, ewid, (unsigned)idx64);
	    if (esig) b.signed_vars.insert(var);
	    return var;
      }

	/* Variable-ordering directive: (order (vars p:../m:../e:../s:..)
	 * (vars p:../m:../e:../s:..)). Registers properties, struct members,
	 * selected elements, or dynamic-container sizes (so they become solver
	 * variables even if otherwise unconstrained) and records every
	 * before-var x after-var pair. Contributes `true` — ordering
	 * affects distribution, not satisfiability (18.5.10). */
      if (op == "order") {
            vector<Z3Builder::OrderRef> groups[2];
            for (unsigned group = 0; group < 2; ++group) {
                  if (!par.expect('(') || par.read_token() != "vars") {
                        if (b.graph) b.graph->valid = false;
                        break;
                  }
                  while (par.peek() && par.peek() != ')') {
                        set<Z3Builder::VarRef> refs;
                        auto*saved = b.collect_refs;
                        b.collect_refs = &refs;
                        const char*start = par.p;
                        (void)build_z3_atom(par, b);
                        b.collect_refs = saved;
                        if (par.p == start) {
                              if (b.graph) b.graph->valid = false;
                              break;
                        }
                        if (refs.empty() && b.graph) b.graph->valid = false;
                        for (const auto&ref : refs) {
                              Z3Builder::OrderRef ordered;
                              ordered.kind = static_cast<Z3Builder::OrderRef::Kind>(ref.kind);
                              ordered.idx = ref.idx;
                              ordered.elem = ref.leaf;
			      ordered.subelem = ref.subleaf;
                              groups[group].push_back(ordered);
                        }
                  }
                  par.expect(')');
            }
            par.expect(')');
            for (const auto&a : groups[0])
                  for (const auto&c : groups[1])
		if (!(a == c)) b.order_pairs.push_back({a, c});
            return b.mk_true();
      }

      /* Packed selection forms used by scope-randomization constraints.
       * The select index may itself be randomized. Fixed part-select bounds
       * have already had caller value slots substituted with constants. */
      if (op == "bit" || op == "bit4") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast base = build_z3_atom(par, b);
	    Z3_ast idx = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned bw = bv_width(b.ctx, base);
	      // A packed bit select outside the vector's declared domain does
	      // not wrap modulo the vector width.  In the two-state constraint
	      // model its unknown/out-of-range result is 0.  Previously the
	      // shift operand was truncated to `bw` bits, so a constraint such
	      // as `valid_mask[index] == 1` accepted arbitrary 32-bit indices
	      // whose low nibble happened to name a set bit.
	    bool idx_signed = b.is_signed(idx);
	    unsigned iw = bv_width(b.ctx, idx);
	    unsigned limit_w = 1;
	    uint64_t limit_cap = 2;
	    while (limit_cap <= bw && limit_w < 64) {
		  ++limit_w;
		  limit_cap <<= 1;
	    }
	    // A signed upper bound must remain positive at the comparison width.
	    // For a 2-bit base and signed 2-bit index, `2'b10' is otherwise -2,
	    // incorrectly rejecting valid index 1.
	    unsigned cmpw = std::max(iw, limit_w + (idx_signed ? 1U : 0U));
	    Z3_ast cmp_idx = b.coerce(idx, cmpw);
	    Z3_sort cmps = Z3_mk_bv_sort(b.ctx, cmpw);
	    Z3_ast limit = Z3_mk_unsigned_int64(b.ctx, bw, cmps);
	    Z3_ast valid = Z3_mk_bvult(b.ctx, cmp_idx, limit);
	    if (idx_signed) {
		  Z3_ast signed_bounds[2] = {
			Z3_mk_bvsge(b.ctx, cmp_idx,
			      Z3_mk_unsigned_int64(b.ctx, 0, cmps)),
			Z3_mk_bvslt(b.ctx, cmp_idx, limit)
		  };
		  valid = Z3_mk_and(b.ctx, 2, signed_bounds);
	    }
	    Z3_ast shift_idx = b.coerce(idx, bw);
	    Z3_ast shifted = Z3_mk_bvlshr(b.ctx, base, shift_idx);
	    Z3_ast selected = Z3_mk_extract(b.ctx, 0, 0, shifted);
	    Z3_ast zero = Z3_mk_unsigned_int64(b.ctx, 0,
				       Z3_mk_bv_sort(b.ctx, 1));
	    if (op == "bit4" && b.collect_preferences && !b.collect_refs_only)
		  b.state_checks.push_back({Z3_mk_not(b.ctx, valid),
			"invalid 4-state packed bit index in constraint"});
	    return Z3_mk_ite(b.ctx, valid, selected, zero);
      }

      if (op == "part") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast base = build_z3_atom(par, b);
	    uint64_t hi = 0, lo = 0;
	    bool ok = eval_const_ir(par, hi) && eval_const_ir(par, lo);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned bw = bv_width(b.ctx, base);
	    if (!ok || hi < lo || hi >= bw) {
		  b.state_errors.push_back(
		      "invalid or out-of-bounds packed constraint part-select");
		  return mk_free_bv(b, 1);
	    }
	    return Z3_mk_extract(b.ctx, (unsigned)hi, (unsigned)lo, base);
      }

      if (op == "idxpart") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast base = build_z3_atom(par, b);
	    Z3_ast index = build_z3_atom(par, b);
	    uint64_t count = 0, direction = 0, msb_bits = 0, lsb_bits = 0;
	    uint64_t element_width = 0;
	    bool ok = eval_const_ir(par, count) && eval_const_ir(par, direction)
		  && eval_const_ir(par, msb_bits) && eval_const_ir(par, lsb_bits)
		  && eval_const_ir(par, element_width);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned bw = bv_width(b.ctx, base);
	    if (!ok || !count || !element_width || direction > 1
		|| count > bw / element_width) {
		  b.state_errors.push_back("invalid packed indexed constraint part-select");
		  return mk_free_bv(b, 1);
	    }
	    int64_t msb = (int64_t)msb_bits, lsb = (int64_t)lsb_bits;
	    int64_t lower = std::min(msb, lsb), upper = std::max(msb, lsb);
	    bool descending_range = msb >= lsb;
	    int64_t delta = (int64_t)count - 1;
	    int64_t first_valid = lower, last_valid = upper;
	    if (direction) {
		  if (upper - delta < lower) last_valid = lower - 1;
		  else last_valid = upper - delta;
	    } else {
		  if (lower + delta > upper) first_valid = upper + 1;
		  else first_valid = lower + delta;
	    }
	    Z3_ast valid = b.mk_true();
	    unsigned iw = bv_width(b.ctx, index);
	    unsigned cmpw = std::max(iw, 65U);
	    Z3_ast cmp_index = b.is_signed(index)
		  ? Z3_mk_sign_ext(b.ctx, cmpw - iw, index)
		  : Z3_mk_zero_ext(b.ctx, cmpw - iw, index);
	    auto integer_constant = [&](int64_t value, unsigned width) {
		  Z3_sort sort = Z3_mk_bv_sort(b.ctx, width);
		  if (value < 0 && width > 64) {
			Z3_ast low = Z3_mk_unsigned_int64(
			      b.ctx, (uint64_t)value, Z3_mk_bv_sort(b.ctx, 64));
			return Z3_mk_sign_ext(b.ctx, width - 64, low);
		  }
		  return Z3_mk_unsigned_int64(b.ctx, (uint64_t)value, sort);
	    };
	    auto signed_constant = [&](int64_t value) {
		  return integer_constant(value, cmpw);
	    };
	    if (first_valid > last_valid) valid = Z3_mk_false(b.ctx);
	    else if (b.is_signed(index)) {
		  Z3_ast bounds[2] = {
			Z3_mk_bvsge(b.ctx, cmp_index, signed_constant(first_valid)),
			Z3_mk_bvsle(b.ctx, cmp_index, signed_constant(last_valid))
		  };
		  valid = Z3_mk_and(b.ctx, 2, bounds);
	    } else if (last_valid < 0) valid = Z3_mk_false(b.ctx);
	    else {
		  uint64_t lo = first_valid < 0 ? 0 : (uint64_t)first_valid;
		  Z3_ast bounds[2] = {
			Z3_mk_bvuge(b.ctx, cmp_index, signed_constant((int64_t)lo)),
			Z3_mk_bvule(b.ctx, cmp_index, signed_constant(last_valid))
		  };
		  valid = Z3_mk_and(b.ctx, 2, bounds);
	    }
	    if (b.collect_preferences && !b.collect_refs_only)
		  b.state_checks.push_back({Z3_mk_not(b.ctx, valid),
			"out-of-range packed indexed part-select in constraint"});
	    unsigned offset_width = std::max(iw, 65U);
	    Z3_ast idx_wide = b.is_signed(index)
		  ? Z3_mk_sign_ext(b.ctx, offset_width - iw, index)
		  : Z3_mk_zero_ext(b.ctx, offset_width - iw, index);
	    Z3_ast lsb_value = integer_constant(lsb, offset_width);
	    Z3_ast offset = descending_range
		  ? Z3_mk_bvsub(b.ctx, idx_wide, lsb_value)
		  : Z3_mk_bvsub(b.ctx, lsb_value, idx_wide);
	    bool subtract_delta = (direction != 0) != descending_range;
	    if (subtract_delta && delta)
		  offset = Z3_mk_bvsub(b.ctx, offset,
			integer_constant(delta, offset_width));
	    if (element_width != 1)
		  offset = Z3_mk_bvmul(b.ctx, offset,
			integer_constant((int64_t)element_width, offset_width));
    Z3_ast shift_amount = offset_width > bw
	  ? Z3_mk_extract(b.ctx, bw - 1, 0, offset) : offset;
    Z3_ast shifted = Z3_mk_bvlshr(b.ctx, base, shift_amount);
	    unsigned selected_width = (unsigned)(count * element_width);
	    Z3_ast selected = Z3_mk_extract(
		  b.ctx, selected_width - 1, 0, shifted);
	    Z3_ast zero = Z3_mk_unsigned_int64(
		  b.ctx, 0, Z3_mk_bv_sort(b.ctx, selected_width));
	    return Z3_mk_ite(b.ctx, valid, selected, zero);
      }

      if (op == "concat") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    vector<Z3_ast> parts;
	    par.skip_ws();
	    while (par.peek() != ')' && !par.at_end()) {
		  parts.push_back(build_z3_atom(par, b));
		  par.skip_ws();
	    }
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.expect(')');
	    if (parts.empty())
		  return Z3_mk_unsigned_int64(b.ctx, 0,
					      Z3_mk_bv_sort(b.ctx, 1));
	    Z3_ast out = parts[0];
	    for (size_t i = 1 ; i < parts.size() ; i += 1)
		  out = Z3_mk_concat(b.ctx, out, parts[i]);
	    return out;
      }

      /* Integral type/size/sign cast. WIDTH 0 and SIGN 2 preserve the
	 * operand's self-determined width and signedness, respectively. Build the
	 * operand under its propagated type before final narrowing. Extension follows the
	 * operand's signedness; the requested signedness applies to the resulting
	 * occurrence and to its later consumers. */
      if (op == "cast" || op == "tolerance-range") {
	    uint64_t width_value = 0, sign_value = 0;
	    bool width_ok = eval_const_ir(par, width_value);
	    bool sign_ok = eval_const_ir(par, sign_value);
	    unsigned saved_context = b.integral_context_width;
	    int saved_context_sign = b.integral_context_sign;
	    bool saved_typed_mode = b.integral_typed_mode;
	    constraint_integral_type_t inner_type;
	    IRParser type_parser = par;
	    bool type_ok = infer_constraint_integral_type_(type_parser, inner_type);
	    b.integral_typed_mode = type_ok;
	    b.integral_context_width = width_ok && width_value <= UINT_MAX
		  ? (width_value ? (unsigned)width_value
		                 : type_ok ? inner_type.width : 0) : 0;
	    b.integral_context_sign = -1;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = saved_context;
	    b.integral_context_sign = saved_context_sign;
	    b.integral_typed_mode = saved_typed_mode;
	    par.skip_ws(); par.expect(')');
	    arg = bool_to_bv1(b.ctx, arg);
	    if (!width_ok || !sign_ok || !type_ok
		|| width_value > UINT_MAX || sign_value > 2) {
		  b.state_errors.push_back(
			"unsupported integral expression in constraint cast");
		  return mk_free_bv(b, 1);
	    }
	    unsigned width = width_value ? (unsigned)width_value : b.sv_of(arg);
	    if (!width) return mk_free_bv(b, 1);
	    bool is_signed = sign_value == 2 ? b.is_signed(arg)
		  : sign_value == 1;
	    Z3_ast value = b.coerce(arg, width);
	    return b.tag_integral_cast(value, width, is_signed);
      }

      if (op == "trunc-real") {
	    uint64_t width_value = 0, sign_value = 0;
	    bool width_ok = constraint_ir_uint_token_(
		  par.read_token(), width_value);
	    bool sign_ok = constraint_ir_uint_token_(
		  par.read_token(), sign_value);
	    unsigned saved_context = b.integral_context_width;
	    int saved_context_sign = b.integral_context_sign;
	    bool saved_typed_mode = b.integral_typed_mode;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    b.integral_typed_mode = false;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = saved_context;
	    b.integral_context_sign = saved_context_sign;
	    b.integral_typed_mode = saved_typed_mode;
	    par.skip_ws(); par.expect(')');
	    arg = bool_to_bv1(b.ctx, arg);
	    bool real_arg = b.is_real(arg);
	    if (!width_ok || !sign_ok || !width_value
		|| width_value > UINT_MAX || sign_value > 1
		|| (!real_arg && Z3_get_sort_kind(b.ctx, Z3_get_sort(b.ctx, arg))
		    != Z3_BV_SORT)) {
		  b.state_errors.push_back(
			"unsupported real-to-integral tolerance conversion");
		  return mk_free_bv(b, 1);
	    }
	    Z3_ast value = real_arg
		  ? Z3_mk_fpa_to_sbv(b.ctx, Z3_mk_fpa_rtz(b.ctx),
				     z3_to_real_(b, arg), (unsigned)width_value)
		  : b.coerce(arg, (unsigned)width_value);
	    return b.tag_integral_cast(value, (unsigned)width_value,
				       sign_value == 1);
      }

      if (op == "realcast" || op == "tolerance-range-real") {
	    unsigned saved_context = b.integral_context_width;
	    int saved_context_sign = b.integral_context_sign;
	    bool saved_typed_mode = b.integral_typed_mode;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    b.integral_typed_mode = false;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = saved_context;
	    b.integral_context_sign = saved_context_sign;
	    b.integral_typed_mode = saved_typed_mode;
	    par.skip_ws(); par.expect(')');
	    return b.is_real(arg) ? arg : z3_from_real_(b, z3_to_real_(b, arg));
      }

      /* A method/operator with an explicitly self-determined result width
	 * (notably an array reduction) must truncate before a surrounding
	 * comparison supplies a wider context. Ordinary arithmetic deliberately
	 * delays that truncation; this node marks the semantic boundary. */
      if (op.compare(0, 6, "trunc:") == 0) {
	    const char*spec = op.c_str() + 6;
	    char*end = 0;
	    unsigned width = (unsigned)strtoul(spec, &end, 10);
	    bool is_signed = end && *end == ':' && end[1] == 's';
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    if (width == 0) return mk_free_bv(b, 1);
	      /* A relational/logical with expression is an integral 1-bit
	       * SystemVerilog value but is represented internally by a Z3 Bool.
	       * Re-enter the bitvector domain at this explicit width boundary. */
	    arg = bool_to_bv1(b.ctx, arg);
	    Z3_ast out = b.coerce(arg, width);
	    return b.typed_result(out, width, is_signed);
      }

      if (op == "countones") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned aw = bv_width(b.ctx, arg);
	    Z3_sort out_sort = Z3_mk_bv_sort(b.ctx, 32);
	    Z3_ast sum = Z3_mk_unsigned_int64(b.ctx, 0, out_sort);
	    for (unsigned i = 0 ; i < aw ; i += 1) {
		  Z3_ast bit = Z3_mk_extract(b.ctx, i, i, arg);
		  Z3_ast wide = Z3_mk_zero_ext(b.ctx, 31, bit);
		  sum = Z3_mk_bvadd(b.ctx, sum, wide);
	    }
	    return b.typed_result(sum, 32, true);
      }

      if (op == "onehot" || op == "onehot0") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned aw = bv_width(b.ctx, arg);
	    Z3_ast zero = Z3_mk_unsigned_int64(b.ctx, 0,
					     Z3_mk_bv_sort(b.ctx, aw));
	    Z3_ast one = Z3_mk_unsigned_int64(b.ctx, 1,
					    Z3_mk_bv_sort(b.ctx, aw));
	    Z3_ast minus_one = Z3_mk_bvsub(b.ctx, arg, one);
	    Z3_ast masked = Z3_mk_bvand(b.ctx, arg, minus_one);
	    Z3_ast at_most_one = Z3_mk_eq(b.ctx, masked, zero);
	    if (op == "onehot0") return at_most_one;
	    Z3_ast nonzero = Z3_mk_not(b.ctx, Z3_mk_eq(b.ctx, arg, zero));
	    Z3_ast both[2] = { at_most_one, nonzero };
	    return Z3_mk_and(b.ctx, 2, both);
      }

      if (op == "ite") {
	    size_t before = b.state_errors.size();
	    size_t side_before = b.side_constraints.size();
	    Z3_lbool condition, yes_guard, no_guard;
	    unsigned saved_width = b.integral_context_width;
	    int saved_sign = b.integral_context_sign;
	    unsigned expression_context = saved_width;
	    bool result_signed = false;
	    bool typed = b.integral_typed_mode;
	    IRParser types = par;
	    constraint_integral_type_t condition_type, yes_type, no_type;
	    bool inferred_type = infer_constraint_integral_type_(types, condition_type)
		&& infer_constraint_integral_type_(types, yes_type)
		&& infer_constraint_integral_type_(types, no_type);
	    if (!inferred_type) {
		  if (typed) b.state_errors.push_back(
			"unsupported typed conditional in constraint cast");
	    } else {
		  expression_context = max(saved_width,
			max(yes_type.width, no_type.width));
		  result_signed = saved_sign >= 0 ? saved_sign != 0
			: yes_type.sign && no_type.sign;
	    }
	    b.integral_context_width = 0; // condition is self-determined
	    b.integral_context_sign = -1;
	    Z3_ast cond = constraint_value_to_bool_(
		  b, build_z3_atom(par, b, &condition));
	    b.integral_context_width = expression_context;
	    b.integral_context_sign = result_signed ? 1 : 0;
	    size_t after_cond = b.state_errors.size();
	    size_t side_after_cond = b.side_constraints.size();
	    size_t checks_after_cond = b.state_checks.size();
	    b.constraint_guards.push_back(cond);
	    Z3_ast yes = build_z3_atom(par, b, &yes_guard);
	    b.constraint_guards.pop_back();
	    size_t after_yes = b.state_errors.size();
	    size_t side_after_yes = b.side_constraints.size();
	    size_t checks_after_yes = b.state_checks.size();
	    b.constraint_guards.push_back(Z3_mk_not(b.ctx, cond));
	    Z3_ast no = build_z3_atom(par, b, &no_guard);
	    b.constraint_guards.pop_back();
	    leave_typed_context_(b, saved_width, saved_sign);
	    size_t side_after_no = b.side_constraints.size();
	    size_t checks_after_no = b.state_checks.size();
	    constraint_guard_state_checks_(b, checks_after_cond,
	                                  checks_after_yes, cond);
	    constraint_guard_state_checks_(b, checks_after_yes,
	                                  checks_after_no, Z3_mk_not(b.ctx, cond));
	    Z3_ast cond_valid = constraint_side_conjunction_(
		  b, side_before, side_after_cond);
	    Z3_ast yes_valid = constraint_side_conjunction_(
		  b, side_after_cond, side_after_yes);
	    Z3_ast no_valid = constraint_side_conjunction_(
		  b, side_after_yes, side_after_no);
	    b.side_constraints.resize(side_before);
	    Z3_ast selected_valid[3] = {
		  cond_valid, Z3_mk_implies(b.ctx, cond, yes_valid),
		  Z3_mk_implies(b.ctx, Z3_mk_not(b.ctx, cond), no_valid)
	    };
	    b.side_constraints.push_back(Z3_mk_and(b.ctx, 3, selected_valid));
	    if (before == after_cond) {
                  if (condition == Z3_L_TRUE) b.state_errors.resize(after_yes);
                  else if (condition == Z3_L_FALSE)
                        b.state_errors.erase(b.state_errors.begin() + after_cond,
                                             b.state_errors.begin() + after_yes);
            }
	    if (guard && condition != Z3_L_UNDEF)
		  *guard = condition == Z3_L_TRUE ? yes_guard : no_guard;
	    par.skip_ws(); par.expect(')');
	    if (b.is_real(yes) || b.is_real(no))
		  return z3_from_real_(b, Z3_mk_ite(b.ctx, cond,
				z3_to_real_(b, yes), z3_to_real_(b, no)));
	    Z3_sort_kind yes_kind = Z3_get_sort_kind(
		  b.ctx, Z3_get_sort(b.ctx, yes));
	    Z3_sort_kind no_kind = Z3_get_sort_kind(
		  b.ctx, Z3_get_sort(b.ctx, no));
	    if (yes_kind == Z3_BOOL_SORT && no_kind == Z3_BOOL_SORT)
		  return Z3_mk_ite(b.ctx, cond, yes, no);
	    yes = bool_to_bv1(b.ctx, yes);
	    no = bool_to_bv1(b.ctx, no);
	    if (!typed && !inferred_type)
		  result_signed = saved_sign >= 0 ? saved_sign != 0
			: b.is_signed(yes) && b.is_signed(no);
	    unsigned sw = b.sv_of(yes);
	    if (b.sv_of(no) > sw) sw = b.sv_of(no);
	    if (expression_context > sw) sw = expression_context;
            // Both arms determine the common type, including the unchosen
            // arm (IEEE 1800-2017/2023 11.6.1, 11.8.1, 11.8.2).
	    yes = b.coerce_in_context(yes, sw, result_signed);
	    no = b.coerce_in_context(no, sw, result_signed);
	    Z3_ast out = Z3_mk_ite(b.ctx, cond, yes, no);
	    return b.typed_result(out, sw, result_signed);
      }

      if (op == "and" || op == "or") {
	    size_t before = b.state_errors.size();
	    size_t side_before = b.side_constraints.size();
	    size_t checks_before = b.state_checks.size();
	    Z3_lbool left_guard, right_guard;
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast left  = constraint_value_to_bool_(
		  b, build_z3_atom(par, b, &left_guard, sift));
	    size_t after_left = b.state_errors.size();
	    size_t side_after_left = b.side_constraints.size();
	    size_t checks_after_left = b.state_checks.size();
	    Z3_ast right = constraint_value_to_bool_(
		  b, build_z3_atom(par, b, &right_guard, sift));
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    size_t side_after_right = b.side_constraints.size();
	    size_t checks_after_right = b.state_checks.size();
	    Z3_ast left_error = constraint_state_error_disjunction_(
	          b, checks_before, checks_after_left);
	    Z3_ast left_decides = op == "and"
		  ? Z3_mk_not(b.ctx, left) : left;
	    Z3_ast right_decides = op == "and"
		  ? Z3_mk_not(b.ctx, right) : right;
	    Z3_ast right_sift_args[2] = {
		  Z3_mk_not(b.ctx, left_error), left_decides
	    };
	    if (sift) {
		  // A guard's FALSE/TRUE state operand suppresses an error on
		  // either side; a random or erroneous operand cannot decide it.
		  Z3_lbool deciding = op == "and" ? Z3_L_FALSE : Z3_L_TRUE;
		  if (right_guard == deciding)
		        constraint_guard_state_checks_(b, checks_before,
		              checks_after_left, Z3_mk_false(b.ctx));
		  if (left_guard == deciding)
		        constraint_guard_state_checks_(b, checks_after_left,
		              checks_after_right, Z3_mk_false(b.ctx));
	    } else {
		  constraint_guard_state_checks_(b, checks_after_left, checks_after_right,
		        Z3_mk_not(b.ctx, Z3_mk_and(b.ctx, 2, right_sift_args)), false);
	    }
	    Z3_ast left_valid = constraint_side_conjunction_(
		  b, side_before, side_after_left);
	    Z3_ast right_valid = constraint_side_conjunction_(
		  b, side_after_left, side_after_right);
	    b.side_constraints.resize(side_before);
	    Z3_ast left_or_right_valid[2] = { left_decides, right_valid };
	    Z3_ast left_path[2] = {
		  left_valid, Z3_mk_or(b.ctx, 2, left_or_right_valid)
	    };
	    Z3_ast right_path[2] = { right_valid, right_decides };
	    Z3_ast either_path[2] = {
		  Z3_mk_and(b.ctx, 2, left_path),
		  Z3_mk_and(b.ctx, 2, right_path)
	    };
	    b.side_constraints.push_back(Z3_mk_or(b.ctx, 2, either_path));
            Z3_lbool deciding = op == "and" ? Z3_L_FALSE : Z3_L_TRUE;
            if ((before == after_left
                 && left_guard == deciding)
                || (after_left == b.state_errors.size()
                    && right_guard == deciding)) {
                  b.state_errors.resize(before);
                  if (guard) *guard = deciding;
            } else if (guard && left_guard != Z3_L_UNDEF && right_guard != Z3_L_UNDEF)
                  *guard = left_guard;
	    par.skip_ws(); par.expect(')');
	    if (op == "and") {
		  Z3_ast args[2] = {left, right};
		  return Z3_mk_and(b.ctx, 2, args);
	    } else {
		  Z3_ast args[2] = {left, right};
		  return Z3_mk_or(b.ctx, 2, args);
	    }
      }

      /* Constraint implication A -> B (IEEE 1800-2017 18.5.6) and
       * equivalence A <-> B. Both operands take their boolean views. */
      if (op == "impl" || op == "iff") {
	    size_t before = b.state_errors.size();
	    size_t side_before = b.side_constraints.size();
	    Z3_lbool left_guard;
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast left  = constraint_value_to_bool_(
		  b, build_z3_atom(par, b, &left_guard, op == "impl"));
	    size_t after_left = b.state_errors.size();
	    size_t side_after_left = b.side_constraints.size();
	    size_t checks_after_left = b.state_checks.size();
            if (op == "impl" && before == after_left && left_guard == Z3_L_FALSE) {
                  // Eliminate the guarded constraint before registering any
                  // soft/disable-soft/order/foreach side effects.
		  if (par.peek() == '(') { par.consume(); capture_balanced_form(par); }
		  else par.read_token();
		  par.expect(')');
		  b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
                  if (guard) *guard = Z3_L_TRUE;
                  return b.mk_true();
            }
	    if (op == "impl") {
		  b.soft_guards.push_back(left);
		  b.constraint_guards.push_back(left);
	    }
	    Z3_ast right = constraint_value_to_bool_(b, build_z3_atom(par, b));
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    if (op == "impl") {
		  b.soft_guards.pop_back();
		  b.constraint_guards.pop_back();
	    }
	    size_t side_after_right = b.side_constraints.size();
	    size_t checks_after_right = b.state_checks.size();
	    if (op == "impl")
	          constraint_guard_state_checks_(b, checks_after_left,
	                                        checks_after_right, left);
	    Z3_ast left_valid = constraint_side_conjunction_(
		  b, side_before, side_after_left);
	    Z3_ast right_valid = constraint_side_conjunction_(
		  b, side_after_left, side_after_right);
	    b.side_constraints.resize(side_before);
	    Z3_ast validity = op == "impl"
		  ? Z3_mk_implies(b.ctx, left, right_valid)
		  : right_valid;
	    Z3_ast both_valid[2] = { left_valid, validity };
	    b.side_constraints.push_back(Z3_mk_and(b.ctx, 2, both_valid));
	    par.skip_ws(); par.expect(')');
	    if (op == "impl")
		  return Z3_mk_implies(b.ctx, left, right);
	    return Z3_mk_iff(b.ctx, left, right);
      }

      /* Bitvector arithmetic (IEEE 1800-2017 11.6.1, Table 11-21).
       *
       * The SELF-DETERMINED width of `i op j' is max(L(i), L(j)), and
       * that is what the result is eventually truncated to -- but only
       * once the CONTEXT width is known, which happens at the
       * comparison this feeds. So build at full precision here (an
       * 8-bit add in a 9-bit vector, a product in lw+rw bits) and
       * record the self-determined width for the comparison to use.
       * Evaluating at the operand width instead, which is what this
       * did, wrapped `a + b == 300' mod 256 and reported UNSAT. */
      if (op == "pow") {
	    unsigned saved_width = b.integral_context_width;
	    int saved_sign = b.integral_context_sign;
	    unsigned typed_width = 0;
	    bool typed_sign = false;
	    bool typed = b.integral_typed_mode;
	    if (typed && !enter_typed_binary_context_(
		  par, b, true, saved_width, saved_sign,
		  typed_width, typed_sign))
		  b.state_errors.push_back(
			"unsupported typed power in constraint cast");
	    Z3_ast left = build_z3_atom(par, b);
	    unsigned expression_context = typed ? typed_width
		  : b.integral_context_width;
	    int expression_sign = b.integral_context_sign;
	    b.integral_context_width = 0; // exponent is self-determined
	    b.integral_context_sign = -1;
	    Z3_ast right = build_z3_atom(par, b);
	    if (typed) leave_typed_context_(b, saved_width, saved_sign);
	    else {
		  b.integral_context_width = expression_context;
		  b.integral_context_sign = expression_sign;
	    }
	    par.skip_ws(); par.expect(')');
	    bool result_signed = typed ? typed_sign
		  : b.integral_context_sign >= 0
			? b.integral_context_sign != 0 : b.is_signed(left);

	    unsigned sw = b.sv_of(left);
	    if (expression_context > sw) sw = expression_context;
	    if (sw == 0) sw = 32;
	    left = b.coerce_in_context(left, sw, result_signed);
	    Z3_sort sort = Z3_mk_bv_sort(b.ctx, sw);
	    Z3_ast result = Z3_mk_unsigned_int64(b.ctx, 1, sort);

	      /* Most constraint exponents are state constants (array widths,
	         register widths). Use exponentiation by squaring when the AST
	         is ground; retain a bit-select ITE form for a solver exponent. */
	    uint64_t exponent = 0;
	    Z3_ast simplified = Z3_simplify(
		  b.ctx, b.resolve_constant_aliases(right));
	    if (z3_ground_uint64(b.ctx, simplified, exponent)) {
		  Z3_ast base = left;
		  while (exponent) {
			if (exponent & 1)
			      result = Z3_mk_bvmul(b.ctx, result, base);
			exponent >>= 1;
			if (exponent)
			      base = Z3_mk_bvmul(b.ctx, base, base);
		  }
	    } else {
		  unsigned rw = bv_width(b.ctx, right);
		  Z3_ast base = left;
		  for (unsigned bit = 0 ; bit < rw ; bit += 1) {
			Z3_ast use = Z3_mk_extract(b.ctx, bit, bit, right);
			Z3_ast one = Z3_mk_unsigned_int64(
			      b.ctx, 1, Z3_mk_bv_sort(b.ctx, 1));
			Z3_ast product = Z3_mk_bvmul(b.ctx, result, base);
			result = Z3_mk_ite(b.ctx, Z3_mk_eq(b.ctx, use, one),
					   product, result);
			base = Z3_mk_bvmul(b.ctx, base, base);
		  }
	    }
	    return b.typed_result(result, sw, result_signed);
      }

      if (op == "add" || op == "sub" || op == "mul"
	  || op == "div" || op == "mod") {
	    unsigned saved_width = b.integral_context_width;
	    int saved_sign = b.integral_context_sign;
	    unsigned typed_width = 0;
	    bool typed_sign = false;
	    bool typed = b.integral_typed_mode;
	    if (typed && !enter_typed_binary_context_(
		  par, b, false, saved_width, saved_sign,
		  typed_width, typed_sign))
		  b.state_errors.push_back(
			"unsupported typed arithmetic in constraint cast");
	    Z3_ast left  = build_z3_atom(par, b);
	    Z3_ast right = build_z3_atom(par, b);
	    if (typed) leave_typed_context_(b, saved_width, saved_sign);
	    par.skip_ws(); par.expect(')');
	    if (b.is_real(left) || b.is_real(right)) {
		  if (op == "mod") {
			b.state_errors.push_back(
			      "real modulo is not supported by the constraint solver");
			return mk_free_bv(b, 1);
		  }
		  Z3_ast lhs = z3_to_real_(b, left);
		  Z3_ast rhs = z3_to_real_(b, right);
		  Z3_ast rounded = Z3_mk_fpa_rne(b.ctx);
		  Z3_ast result = op == "add" ? Z3_mk_fpa_add(b.ctx, rounded, lhs, rhs)
			: op == "sub" ? Z3_mk_fpa_sub(b.ctx, rounded, lhs, rhs)
			: op == "mul" ? Z3_mk_fpa_mul(b.ctx, rounded, lhs, rhs)
			: Z3_mk_fpa_div(b.ctx, rounded, lhs, rhs);
		  Z3_ast converted = z3_from_real_(b, result);
		  auto find_affine = [&](Z3_ast expr,
				Z3Builder::RealAffineExpr&out)->bool {
			if (b.real_property(expr) != UINT_MAX) {
			      out = {expr, 1.0, 0.0};
			      return true;
			}
			auto it = b.real_affine.find(Z3_get_ast_id(b.ctx, expr));
			if (it == b.real_affine.end()) return false;
			out = it->second;
			return true;
		  };
		  double left_const = 0.0, right_const = 0.0;
		  bool left_is_const = z3_real_constant_fold_(
			b, left, left_const);
		  bool right_is_const = z3_real_constant_fold_(
			b, right, right_const);
		  Z3Builder::RealAffineExpr source, affine;
		  bool have_affine = false;
		  if (op == "mul") {
			if (left_is_const && !right_is_const
			    && find_affine(right, source)) {
			      affine = {source.variable,
					source.scale * left_const,
					source.offset * left_const};
			      have_affine = true;
			} else if (!left_is_const && right_is_const
			    && find_affine(left, source)) {
			      affine = {source.variable,
					source.scale * right_const,
					source.offset * right_const};
			      have_affine = true;
			}
			Z3_ast scalar = nullptr;
			double multiplier = 0.0;
			if (left_is_const && b.real_property(right) != UINT_MAX) {
			      scalar = right;
			      multiplier = left_const;
			} else if (right_is_const
			    && b.real_property(left) != UINT_MAX) {
			      scalar = left;
			      multiplier = right_const;
			}
			if (scalar && isfinite(multiplier) && multiplier != 0.0
			    && Z3_get_sort_kind(b.ctx, Z3_get_sort(b.ctx, scalar))
				  == Z3_BV_SORT
			    && Z3_get_bv_sort_size(b.ctx,
				  Z3_get_sort(b.ctx, scalar)) == 64)
			      b.real_product_exprs[Z3_get_ast_id(b.ctx, converted)] =
				    Z3Builder::RealProductExpr{scalar, multiplier};
		  }
		  if (have_affine && isfinite(affine.scale)
		      && isfinite(affine.offset))
		    b.real_affine[Z3_get_ast_id(b.ctx, converted)] = affine;
		  return converted;
	    }
	    // IEEE 1800-2017 11.8.1: a binary arithmetic result is signed
	    // only when both operands are signed. This common context also
	    // controls how both operands extend before the operation.
	    bool result_signed = typed ? typed_sign
		  : b.integral_context_sign >= 0
			? b.integral_context_sign != 0
			: b.is_signed(left) && b.is_signed(right);

	    unsigned sv = b.sv_of(left);
	    if (b.sv_of(right) > sv) sv = b.sv_of(right);
	    if (typed) sv = typed_width;
	    else if (b.integral_context_width > sv) sv = b.integral_context_width;

	    unsigned lw = bv_width(b.ctx, left);
	    unsigned rw = bv_width(b.ctx, right);
	    unsigned work = lw > rw ? lw : rw;
	      /* Headroom so the operation itself cannot lose bits: one
		 carry for add/sub, the full lw+rw for a product. */
	    if (!typed && (op == "add" || op == "sub")) work += 1;
	    else if (!typed && op == "mul") work = lw + rw;
	    else if (typed) work = typed_width;
	    if (work < sv) work = sv;

	    left  = b.coerce_in_context(left,  work, result_signed);
	    right = b.coerce_in_context(right, work, result_signed);

	    Z3_ast r;
	    if (op == "add")      r = Z3_mk_bvadd(b.ctx, left, right);
	    else if (op == "sub") r = Z3_mk_bvsub(b.ctx, left, right);
	    else if (op == "mul") r = Z3_mk_bvmul(b.ctx, left, right);
	    else {
		  Z3_ast zero = Z3_mk_unsigned_int64(
			b.ctx, 0, Z3_get_sort(b.ctx, right));
		  Z3_ast zero_divisor = Z3_mk_eq(b.ctx, right, zero);
		  Z3_ast folded_zero_divisor = Z3_simplify(
			b.ctx, b.resolve_constant_aliases(zero_divisor));
		  bool may_be_zero = Z3_get_bool_value(
			b.ctx, folded_zero_divisor) != Z3_L_FALSE;
		  if (may_be_zero && !b.collect_refs_only && b.collect_preferences) {
			Z3Builder::StateCheck check = {
			      zero_divisor,
			      op == "div"
				? "division by zero in constraint"
				: "remainder by zero in constraint"
			};
			b.state_checks.push_back(check);
		  }

		  Z3_ast value;
		  if (op == "div") value = result_signed
			? Z3_mk_bvsdiv(b.ctx, left, right)
			: Z3_mk_bvudiv(b.ctx, left, right);
		  else value = result_signed
			? Z3_mk_bvsrem(b.ctx, left, right)
			: Z3_mk_bvurem(b.ctx, left, right);

		  /* Z3 gives division/remainder by zero a total bit-vector value,
		   * while SystemVerilog produces X (11.3.4), which is illegal in a
		   * constraint (18.3). Keep the erroneous branch satisfiable solely
		   * for the relaxed diagnostic solve. Every accepted solve excludes
		   * active zero divisors; inactive branches cannot supply a value. */
		  if (may_be_zero) {
			Z3_ast placeholder = Z3_mk_fresh_const(
			      b.ctx, op == "div" ? "sv_divzero" : "sv_modzero",
			      Z3_get_sort(b.ctx, value));
			r = Z3_mk_ite(b.ctx, zero_divisor, placeholder, value);
		  } else r = value;
	    }
	    return b.typed_result(r, sv, result_signed);
      }

      if (op == "neg") {
	    constraint_integral_type_t inferred;
	    IRParser type_parser = par;
	    bool typed = b.integral_typed_mode;
	    bool type_ok = !typed || infer_constraint_integral_type_(type_parser, inferred);
	    if (!type_ok)
		  b.state_errors.push_back(
			"unsupported typed unary expression in constraint cast");
	    Z3_ast arg = build_z3_atom(par, b);
	    par.skip_ws(); par.expect(')');
	    if (b.is_real(arg)) {
		  double constant;
		  Z3_ast result = z3_from_real_(b, Z3_mk_fpa_neg(b.ctx,
							    z3_to_real_(b, arg)));
		  if (b.real_constant(arg, constant))
			b.real_constants[Z3_get_ast_id(b.ctx, result)] = -constant;
		  return result;
	    }
	    unsigned width = b.sv_of(arg);
	    if (b.integral_context_width > width)
		  width = b.integral_context_width;
	    bool result_signed = b.integral_context_sign >= 0
		  ? b.integral_context_sign != 0
		  : typed && type_ok ? inferred.sign : b.is_signed(arg);
	    arg = b.coerce_in_context(arg, width, result_signed);
	    Z3_ast out = Z3_mk_bvneg(b.ctx, arg);
	    return b.typed_result(out, width, result_signed);
      }

      if (op == "band" || op == "bor" || op == "bxor") {
	    unsigned saved_width = b.integral_context_width;
	    int saved_sign = b.integral_context_sign;
	    unsigned typed_width = 0;
	    bool typed_sign = false;
	    bool typed = b.integral_typed_mode;
	    if (typed && !enter_typed_binary_context_(
		  par, b, false, saved_width, saved_sign,
		  typed_width, typed_sign))
		  b.state_errors.push_back(
			"unsupported typed bitwise expression in constraint cast");
	    Z3_ast left = build_z3_atom(par, b);
	    Z3_ast right = build_z3_atom(par, b);
	    if (typed) leave_typed_context_(b, saved_width, saved_sign);
	    par.skip_ws(); par.expect(')');
	    /* A nested comparison or logical expression is an integral one-bit
	     * operand in SystemVerilog, even though Z3 represents it as Bool. */
	    left = bool_to_bv1(b.ctx, left);
	    right = bool_to_bv1(b.ctx, right);
	    unsigned sw = b.sv_of(left);
	    if (b.sv_of(right) > sw) sw = b.sv_of(right);
	    if (typed) sw = typed_width;
	    else if (b.integral_context_width > sw) sw = b.integral_context_width;
	    bool result_signed = typed ? typed_sign
		  : b.integral_context_sign >= 0
			? b.integral_context_sign != 0
			: b.is_signed(left) && b.is_signed(right);
	    left = b.coerce_in_context(left, sw, result_signed);
	    right = b.coerce_in_context(right, sw, result_signed);
	    Z3_ast out = op == "band" ? Z3_mk_bvand(b.ctx, left, right)
		  : op == "bor" ? Z3_mk_bvor(b.ctx, left, right)
		  : Z3_mk_bvxor(b.ctx, left, right);
	    return b.typed_result(out, sw, result_signed);
      }

      if (op == "shl" || op == "lshr" || op == "ashr") {
	    unsigned saved_width = b.integral_context_width;
	    int saved_sign = b.integral_context_sign;
	    unsigned typed_width = 0;
	    bool typed_sign = false;
	    bool typed = b.integral_typed_mode;
	    if (typed && !enter_typed_binary_context_(
		  par, b, true, saved_width, saved_sign,
		  typed_width, typed_sign))
		  b.state_errors.push_back(
			"unsupported typed shift in constraint cast");
	    Z3_ast left = build_z3_atom(par, b);
	    unsigned expression_context = typed ? typed_width
		  : b.integral_context_width;
	    int expression_sign = b.integral_context_sign;
	    b.integral_context_width = 0; // shift count is self-determined
	    b.integral_context_sign = -1;
	    Z3_ast right = build_z3_atom(par, b);
	    if (typed) leave_typed_context_(b, saved_width, saved_sign);
	    else {
		  b.integral_context_width = expression_context;
		  b.integral_context_sign = expression_sign;
	    }
	    par.skip_ws(); par.expect(')');
	    unsigned lw = b.sv_of(left);
	    if (expression_context > lw) lw = expression_context;
	    bool result_signed = typed ? typed_sign
		  : b.integral_context_sign >= 0
			? b.integral_context_sign != 0 : b.is_signed(left);
	    left = b.coerce_in_context(left, lw, result_signed);
	    right = b.coerce(right, lw);
	    Z3_ast out = op == "shl" ? Z3_mk_bvshl(b.ctx, left, right)
		  : op == "lshr" || !result_signed
		    ? Z3_mk_bvlshr(b.ctx, left, right)
		    : Z3_mk_bvashr(b.ctx, left, right);
	    return b.typed_result(out, lw, result_signed);
      }

      if (op == "bnot") {
	    constraint_integral_type_t inferred;
	    IRParser type_parser = par;
	    bool typed = b.integral_typed_mode;
	    bool type_ok = !typed || infer_constraint_integral_type_(type_parser, inferred);
	    if (!type_ok)
		  b.state_errors.push_back(
			"unsupported typed unary expression in constraint cast");
	    Z3_ast arg = build_z3_atom(par, b);
	    par.skip_ws(); par.expect(')');
	    unsigned width = b.sv_of(arg);
	    if (b.integral_context_width > width)
		  width = b.integral_context_width;
	    bool result_signed = b.integral_context_sign >= 0
		  ? b.integral_context_sign != 0
		  : typed && type_ok ? inferred.sign : b.is_signed(arg);
	    arg = b.coerce_in_context(arg, width, result_signed);
	    Z3_ast out = Z3_mk_bvnot(b.ctx, arg);
	    return b.typed_result(out, width, result_signed);
      }

      if (op == "redand" || op == "redor" || op == "redxor") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast arg = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    unsigned aw = bv_width(b.ctx, arg);
	    Z3_ast bit = Z3_mk_extract(b.ctx, 0, 0, arg);
	    for (unsigned i = 1 ; i < aw ; i += 1) {
		  Z3_ast next = Z3_mk_extract(b.ctx, i, i, arg);
		  bit = op == "redand" ? Z3_mk_bvand(b.ctx, bit, next)
			: op == "redor" ? Z3_mk_bvor(b.ctx, bit, next)
			: Z3_mk_bvxor(b.ctx, bit, next);
	    }
	    return bit;
      }

      /* A class constraint item the compiler could not represent. It is
       * never satisfied silently: every solve that includes it fails with a
       * diagnostic naming its source (percent-encoded file:line). */
      if (op == "unsupported") {
	    par.skip_ws();
	    string site = par.read_token();
	    string decoded;
	    for (size_t i = 0; i < site.size(); ++i) {
		  if (site[i] == '%' && i + 2 < site.size()) {
			decoded += (char)strtol(site.substr(i + 1, 2).c_str(),
						nullptr, 16);
			i += 2;
		  } else decoded += site[i];
	    }
	    par.skip_ws(); par.expect(')');
	    if (b.collect_preferences && !b.collect_refs_only) {
		  Z3Builder::StateCheck check = {
			b.mk_true(),
			"the constraint item at " + decoded + " is not supported "
			"by the constraint solver; randomize() fails rather than "
			"ignore it"
		  };
		  b.state_checks.push_back(check);
	    }
	    return Z3_mk_unsigned_int64(b.ctx, 1, Z3_mk_bv_sort(b.ctx, 1));
      }

      if (op == "not") {
	    /* SV `!x` returns a 1-bit value (1 if x==0 else 0).  Our IR
	     * generator uses `(not x)` for this; downstream consumers
	     * (e.g. `(eq lhs (not c:1))`) expect a BitVec result, not a
	     * Bool.  Implement as ITE over a Bool view of the operand. */
	    Z3_lbool child_guard;
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast raw = build_z3_atom(par, b, guard ? &child_guard : nullptr, sift);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
            if (guard && child_guard != Z3_L_UNDEF)
                  *guard = child_guard == Z3_L_TRUE ? Z3_L_FALSE : Z3_L_TRUE;
	    par.skip_ws(); par.expect(')');
	    Z3_ast cond = constraint_value_to_bool_(b, raw);
	    Z3_sort bv1 = Z3_mk_bv_sort(b.ctx, 1);
	    Z3_ast one  = Z3_mk_unsigned_int64(b.ctx, 1, bv1);
	    Z3_ast zero = Z3_mk_unsigned_int64(b.ctx, 0, bv1);
	    /* If x is true (non-zero), !x = 0; if false, !x = 1. */
	    return Z3_mk_ite(b.ctx, cond, zero, one);
      }

      if (op == "idxeq") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    b.integral_context_width = 0;
	    b.integral_context_sign = -1;
	    Z3_ast index = build_z3_atom(par, b);
	    string token = par.read_token();
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    const char*number = token.compare(0, 2, "c:") == 0
		  ? token.c_str() + 2 : token.c_str();
	    char*end = nullptr;
	    errno = 0;
	    long long declared = strtoll(number, &end, 10);
	    if (end == number || errno == ERANGE || !end || *end != ':'
		|| strcmp(end + 1, "64:s") != 0) {
		  b.state_errors.push_back("malformed symbolic fixed-array index bound");
		  return Z3_mk_false(b.ctx);
	    }
	    return constraint_index_equal_(b, index, (int64_t)declared);
      }

      // Binary comparison: lt le gt ge eq ne
      bool real_unique = op == "real-unique-ne";
      if (real_unique) op = "ne";
      if (op == "lt" || op == "le" || op == "gt" || op == "ge"
	  || op == "eq" || op == "ne") {
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    IRParser types = par;
	    constraint_integral_type_t left_type, right_type;
	    bool inferred_type = infer_constraint_integral_type_(types, left_type)
		&& infer_constraint_integral_type_(types, right_type);
	    if (!inferred_type) {
		  if (b.integral_typed_mode) b.state_errors.push_back(
			"unsupported typed comparison in constraint cast");
		  b.integral_context_width = 0;
		  b.integral_context_sign = -1;
	    } else {
		  /* IEEE 1800-2017/2023 11.8.2: equality and relational operands
		   * determine a common context from their self-determined widths and
		   * signedness, then propagate that context into context-determined
		   * subexpressions. Preserve it while building both operands so an
		   * unsigned peer makes nested arithmetic zero-extend signed leaves. */
		  b.integral_context_width = max(left_type.width, right_type.width);
		  b.integral_context_sign = left_type.sign && right_type.sign ? 1 : 0;
	    }
	    Z3_ast left  = build_z3_atom(par, b);
	    Z3_ast right = build_z3_atom(par, b);
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;
	    par.skip_ws(); par.expect(')');
	    if (b.is_real(left) || b.is_real(right)) {
		  Z3_ast lhs = z3_to_real_(b, left);
		  Z3_ast rhs = z3_to_real_(b, right);
		  Z3_ast relation = op == "lt" ? Z3_mk_fpa_lt(b.ctx, lhs, rhs)
			: op == "le" ? Z3_mk_fpa_leq(b.ctx, lhs, rhs)
			: op == "gt" ? Z3_mk_fpa_gt(b.ctx, lhs, rhs)
			: op == "ge" ? Z3_mk_fpa_geq(b.ctx, lhs, rhs)
			: Z3_mk_fpa_eq(b.ctx, lhs, rhs);
		  record_real_bound_(b, real_bounds_parent, op, left, right,
				     relation);
		  if (op != "ne") return relation;
		  Z3_ast different = Z3_mk_not(b.ctx, relation);
		  if (real_unique)
			b.real_unique_atoms.emplace(different, make_pair(left, right));
		  return different;
	    }
	      // A nested comparison is a one-bit SystemVerilog integral value,
	      // although Z3 represents it as Bool. Equality and relational
	      // operators therefore size it like bit[0:0] before comparing.
	    left = bool_to_bv1(b.ctx, left);
	    right = bool_to_bv1(b.ctx, right);

	      // Relational operands are unsigned when either operand is
	      // unsigned (IEEE 1800-2017 11.8.1). Bare decimal literals are
	      // signed, but that must not make `bit [7:0] u; u < 5' compare
	      // u as an 8-bit signed value after extension. Both operands
	      // must be signed before selecting the signed BV predicate.
	    bool use_signed = b.is_signed(left) && b.is_signed(right);

	      // This is the CONTEXT (Table 11-21): a comparison sizes
	      // both of its operands to max(L(i), L(j)) of their
	      // SELF-DETERMINED widths, and that is where an arithmetic
	      // subexpression built at full precision above finally
	      // truncates. `a + b == 300' therefore evaluates the add at
	      // 32 bits (the literal's width) and matches; `c == a + b'
	      // with an 8-bit c evaluates it at 8 and wraps, which is
	      // equally what the LRM says.
	    unsigned ctx_w = b.sv_of(left);
	    if (b.sv_of(right) > ctx_w) ctx_w = b.sv_of(right);
	    left  = b.coerce_in_context(left,  ctx_w, use_signed);
	    right = b.coerce_in_context(right, ctx_w, use_signed);

	    if (op == "lt") return use_signed ? Z3_mk_bvslt(b.ctx, left, right)
					      : Z3_mk_bvult(b.ctx, left, right);
	    if (op == "le") return use_signed ? Z3_mk_bvsle(b.ctx, left, right)
					      : Z3_mk_bvule(b.ctx, left, right);
	    if (op == "gt") return use_signed ? Z3_mk_bvsgt(b.ctx, left, right)
					      : Z3_mk_bvugt(b.ctx, left, right);
	    if (op == "ge") return use_signed ? Z3_mk_bvsge(b.ctx, left, right)
					      : Z3_mk_bvuge(b.ctx, left, right);
	    if (op == "eq") return Z3_mk_eq(b.ctx, left, right);
	    // ne
	    return Z3_mk_not(b.ctx, Z3_mk_eq(b.ctx, left, right));
      }

      if (op == "inside") {
	    // Format: (inside p:N:W [lo,hi] val ...) where lo/hi/val are
	    // atoms: c:V literals or parenthesized expressions.
	    unsigned outer_context = b.integral_context_width;
	    int outer_sign = b.integral_context_sign;
	    bool typed = b.integral_typed_mode;
	    bool type_ok = false;
	    constraint_integral_type_t common_type;
	    if (typed) {
		  IRParser types = par;
		  type_ok = infer_constraint_inside_type_(types, common_type);
		  if (!type_ok) {
			b.state_errors.push_back(
			      "unsupported integral type in constraint inside expression");
		  }
	    }
	    b.integral_context_width = type_ok ? common_type.width : 0;
	    b.integral_context_sign = type_ok ? (common_type.sign ? 1 : 0) : -1;
	    Z3_ast subject = build_z3_atom(par, b);
	    if (type_ok)
		  subject = b.coerce_in_context(subject, common_type.width,
					       common_type.sign);
	    unsigned subj_sv = type_ok ? common_type.width : b.sv_of(subject);
	      // A signed subject selects signed range semantics
	      // (IEEE 1800-2017 11.4.13, 11.8.1).
	    bool subj_signed = type_ok ? common_type.sign : b.is_signed(subject);
	    bool real_subject = b.is_real(subject);
	    bool scalar_real = real_subject && b.real_property(subject) != UINT_MAX;
	    bool array_real = real_subject && b.is_real_elem(subject);
	    Z3Builder::RealAffineExpr affine_subject;
	    bool affine_real = false;
	    if (real_subject && !scalar_real && !array_real) {
		  auto affine = b.real_affine.find(Z3_get_ast_id(b.ctx, subject));
		  if (affine != b.real_affine.end()) {
			affine_subject = affine->second;
			affine_real = true;
		  }
	    }
	    unsigned real_range_count = 0;
	    Z3_ast real_range_lower = nullptr;
	    Z3_ast real_range_upper = nullptr;
	    Z3_ast real_range_ge = nullptr;
	    Z3_ast real_range_le = nullptr;
	    vector<Z3_ast> real_points;
	    auto real_point_eq = [&](Z3_ast value) {
		  Z3_ast point = z3_to_real_(b, value);
		  if (scalar_real || array_real) real_points.push_back(point);
		  return Z3_mk_fpa_eq(b.ctx, z3_to_real_(b, subject), point);
	    };

	      // IEEE 1800-2017/2023 Table 11-21 omits inside sizing, but the
	      // reported LRM-issue consensus and interoperable implementation
	      // policy use one common type across the subject, every member, and
	      // both range bounds before doing any comparison. The typed cast
	      // path computes that type above. The helpers below retain the old
	      // pairwise behavior only for constraints outside a typed cast.
	    auto member_width = [&](Z3_ast a) -> unsigned {
		  unsigned mw = b.sv_of(a);
		  return mw > subj_sv ? mw : subj_sv;
	    };
	    auto match_width = [&](Z3_ast a) -> Z3_ast {
		  return type_ok
			? b.coerce_in_context(a, common_type.width,
					      common_type.sign)
			: b.coerce(a, member_width(a));
	    };
	    auto subj_at = [&](Z3_ast member) -> Z3_ast {
		  return type_ok ? subject
			: b.coerce(subject, bv_width(b.ctx, member));
	    };
	    auto range_ge = [&](Z3_ast x, Z3_ast lo) -> Z3_ast {
		  return subj_signed ? Z3_mk_bvsge(b.ctx, x, lo)
				     : Z3_mk_bvuge(b.ctx, x, lo);
	    };
	    auto range_le = [&](Z3_ast x, Z3_ast hi) -> Z3_ast {
		  return subj_signed ? Z3_mk_bvsle(b.ctx, x, hi)
				     : Z3_mk_bvule(b.ctx, x, hi);
	    };

	    vector<Z3_ast> clauses;
	    par.skip_ws();
	    while (par.peek() != ')' && !par.at_end()) {
		  if (par.peek() == '[') {
			par.consume(); // '['
			par.skip_ws();
			bool lo_open = par.peek() == '*';
			Z3_ast lo_raw = 0;
			if (lo_open) par.consume();
			else lo_raw = build_z3_atom(par, b);
			par.expect(',');
			par.skip_ws();
			bool hi_open = par.peek() == '*';
			Z3_ast hi_raw = 0;
			if (hi_open) par.consume();
			else hi_raw = build_z3_atom(par, b);
			par.expect(']');
			  // One width for the whole range test: the widest
			  // of the subject and every present bound. `*' is the
			  // open `$' endpoint from an inside/dist range.
			unsigned rw = subj_sv;
			if (lo_raw && member_width(lo_raw) > rw) rw = member_width(lo_raw);
			if (hi_raw && member_width(hi_raw) > rw) rw = member_width(hi_raw);
			if (type_ok) rw = common_type.width;
		  Z3_ast sx = type_ok || real_subject
			? subject : b.coerce(subject, rw);
		  Z3_ast c1 = lo_raw
			      ? (real_subject || b.is_real(lo_raw)
				    ? Z3_mk_fpa_geq(b.ctx, z3_to_real_(b, sx),
					  z3_to_real_(b, lo_raw))
				    : range_ge(sx, type_ok
				    ? b.coerce_in_context(lo_raw, rw,
							 common_type.sign)
				    : b.coerce(lo_raw, rw))) : 0;
		  Z3_ast c2 = hi_raw
			      ? (real_subject || b.is_real(hi_raw)
				    ? Z3_mk_fpa_leq(b.ctx, z3_to_real_(b, sx),
					  z3_to_real_(b, hi_raw))
				    : range_le(sx, type_ok
				    ? b.coerce_in_context(hi_raw, rw,
							 common_type.sign)
				    : b.coerce(hi_raw, rw))) : 0;
		  if (real_subject) {
			real_range_count += 1;
			if (real_range_count == 1) {
			      real_range_lower = lo_raw;
			      real_range_upper = hi_raw;
			      real_range_ge = c1;
			      real_range_le = c2;
			}
		  }
			if (c1 && c2) {
			      Z3_ast both[2] = {c1, c2};
			      clauses.push_back(Z3_mk_and(b.ctx, 2, both));
			} else if (c1) {
			      clauses.push_back(c1);
			} else if (c2) {
			      clauses.push_back(c2);
			} else {
			      clauses.push_back(b.mk_true());
			}
		  } else if (par.peek() == '(') {
			Z3_ast v = build_z3_atom(par, b);
			if (real_subject || b.is_real(v)) {
			      double point = 0.0;
			      if (scalar_real
				  && b.real_constant(v, point)
				  && isfinite(point))
				    b.real_inside_points[subject].push_back(point);
			      clauses.push_back(real_point_eq(v));
			} else {
			      v = match_width(v);
			      clauses.push_back(Z3_mk_eq(b.ctx, subj_at(v), v));
			}
		  } else if (constraint_inside_token_is_variable_(par)) {
			/* A variable or state member (`p:', `r:', `e:', `v:' ...)
			   is an ordinary member: it was silently dropped, which
			   narrowed `x inside {a, b}' to the other members or to
			   everything. */
			Z3_ast v = build_z3_atom(par, b);
			if (real_subject || b.is_real(v))
			      clauses.push_back(real_point_eq(v));
			else {
			      v = match_width(v);
			      clauses.push_back(Z3_mk_eq(b.ctx, subj_at(v), v));
			}
		  } else {
			// Single value token
			string tok = par.read_token();
			if (tok.compare(0, 2, "f:") == 0) {
			      IRParser value_parser(tok);
			      Z3_ast value = build_z3_atom(value_parser, b);
			      if (!value_parser.at_end())
				    b.state_errors.push_back(
					  "malformed real constraint inside member");
			      if (real_subject || b.is_real(value)) {
				    double point = 0.0;
				    uint64_t point_bits = strtoull(tok.c_str() + 2,
					  nullptr, 10);
				    memcpy(&point, &point_bits, sizeof point);
				    if (scalar_real
					&& isfinite(point))
					  b.real_inside_points[subject].push_back(point);
				    clauses.push_back(real_point_eq(value));
			      } else
				    clauses.push_back(Z3_mk_eq(b.ctx,
					  subj_at(value), value));
			} else if (tok.compare(0, 3, "cw:") == 0) {
			      uint64_t pattern_bits = 0, pattern_known = 0;
			      unsigned pattern_width = 0;
			      bool pattern_signed = false;
			      if (!parse_constraint_inside_wildcard_(
				    tok, pattern_bits, pattern_known,
				    pattern_width, pattern_signed)) {
				    b.state_errors.push_back(
					  "malformed wildcard constant in constraint inside expression");
				    clauses.push_back(Z3_mk_false(b.ctx));
			      } else {
				    unsigned target_width = type_ok ? common_type.width
					  : max(subj_sv, pattern_width);
				    bool target_signed = type_ok ? common_type.sign
					  : subj_signed;
				    if (target_width > 64) {
					  b.state_errors.push_back(
						"wildcard inside comparison wider than 64 bits is not yet supported");
					  target_width = 64;
				    }
				    uint64_t target_mask = target_width == 64
					  ? UINT64_MAX
					  : (UINT64_C(1) << target_width) - 1;
				    if (target_width > pattern_width) {
					  bool signed_extend = target_signed && pattern_signed;
					  bool sign_known =
						(pattern_known >> (pattern_width - 1)) & 1;
					  bool sign_value =
						(pattern_bits >> (pattern_width - 1)) & 1;
					  unsigned extra = target_width - pattern_width;
					  uint64_t high_mask = extra == 64 ? UINT64_MAX
						: ((UINT64_C(1) << extra) - 1)
						  << pattern_width;
					  if (signed_extend && sign_known && sign_value)
						pattern_bits |= high_mask;
					  if (!signed_extend || sign_known)
						pattern_known |= high_mask;
				    }
				    pattern_bits &= target_mask;
				    pattern_known &= target_mask;
				    Z3_sort sort = Z3_mk_bv_sort(b.ctx, target_width);
				    Z3_ast value = Z3_mk_unsigned_int64(
					  b.ctx, pattern_bits, sort);
				    Z3_ast mask = Z3_mk_unsigned_int64(
					  b.ctx, pattern_known, sort);
				    if (pattern_signed)
					  value = b.tag_signed_constant(value);
				    Z3_ast sized_subject = type_ok ? subject
					  : b.coerce(subject, target_width);
				    Z3_ast masked_subject = Z3_mk_bvand(
					  b.ctx, sized_subject, mask);
				    Z3_ast masked_value = Z3_mk_bvand(
					  b.ctx, value, mask);
				    clauses.push_back(Z3_mk_eq(
					  b.ctx, masked_subject, masked_value));
			      }
			} else if (tok.substr(0,2) == "c:") {
			      const char*cs = tok.c_str() + 2;
			      char*ce = nullptr;
			      uint64_t v = strtoull(cs, &ce, 10);
			      unsigned cw = 32;
			      bool csign = false;
			      if (ce && *ce == ':') {
				    cw = (unsigned)strtoul(ce + 1, &ce, 10);
				    if (cw == 0) cw = 32;
				    csign = ce && *ce == ':' && ce[1] == 's';
			      }
		      Z3_ast cv = Z3_mk_unsigned_int64(b.ctx, v,
					      Z3_mk_bv_sort(b.ctx, cw));
		      if (csign) cv = b.tag_signed_constant(cv);
		      if (real_subject)
			clauses.push_back(real_point_eq(cv));
		      else {
			cv = match_width(cv);
			clauses.push_back(Z3_mk_eq(b.ctx, subj_at(cv), cv));
		      }
			} else if (tok.compare(0, 5, "qbad:") == 0) {
			      if (b.collect_preferences && !b.collect_refs_only) {
				    Z3Builder::StateCheck check = {
					  b.mk_true(),
					  "X/Z inside container state element in constraint (IEEE 1800-2017/2023 18.3)"
				    };
				    b.state_checks.push_back(check);
			      }
			      // Placeholder only; the guarded state check above
			      // prevents every active solve from accepting it.
			      clauses.push_back(Z3_mk_false(b.ctx));
			} else if (tok == "qbadconst") {
			      if (b.collect_preferences && !b.collect_refs_only) {
				    Z3Builder::StateCheck check = {
					  b.mk_true(),
					  "X/Z value in constant constraint expression (IEEE 1800-2017/2023 18.3)"
				    };
				    b.state_checks.push_back(check);
			      }
			      clauses.push_back(Z3_mk_false(b.ctx));
			} else if (tok == "qempty"
				   || tok.compare(0, 7, "qempty:") == 0) {
			      clauses.push_back(Z3_mk_false(b.ctx));
			} else if (tok.substr(0,2) == "q:") {
			      // Queue/darray property container: expand the
			      // membership set from the container's contents
			      // at solve time. An empty (or unallocated)
			      // container contributes an unsatisfiable
			      // clause: `x inside {empty}` has no legal
			      // values, so randomize() must fail.
			      unsigned qpidx, qewid; bool qesig;
			      parse_pws_header(tok.substr(2), qpidx, qewid, qesig);
			      if (typed && qewid > 64) {
				    b.state_errors.push_back(
					  "inside container elements wider than 64 bits are not yet supported");
			      }
			      if (qewid > 64) {
				    qewid = 64;
			      }
			      uint64_t qcount = b.cobj
				    ? cobj_darray_size(b.cobj, qpidx) : 0;
			      if (qcount == 0) {
				    clauses.push_back(Z3_mk_false(b.ctx));
			      } else for (uint64_t qi = 0; qi < qcount; qi += 1) {
				    uint64_t bits = 0;
				    vvp_vector4_t value;
				    bool known = cobj_elem_vec4_(
					  b.cobj, qpidx, (unsigned)qi, value)
					  && value.size() == qewid
					  && vec4_to_uint64_(value, bits);
				    if (b.collect_preferences
				        && !b.collect_refs_only && !known) {
					  Z3Builder::StateCheck check = {
						b.mk_true(),
						"X/Z inside container state element in constraint (IEEE 1800-2017/2023 18.3)"
					  };
					  b.state_checks.push_back(check);
				    }
				    if (!typed || !known)
					  bits = cobj_elem_bits(
						b.cobj, qpidx, (unsigned)qi);
				    if (qewid < 64)
					  bits &= (1ULL << qewid) - 1;
				    if (qesig && qewid < 64
					&& ((bits >> (qewid - 1)) & 1))
					  bits |= ~((1ULL << qewid) - 1);
				      /* Build the member at its OWN element
					 width and size it with the subject,
					 like any other `inside' member.
					 Masking it down to the subject's
					 width instead made a value that
					 cannot fit -- 300 against an 8-bit
					 subject -- match at 44. */
				    Z3_ast cv = Z3_mk_unsigned_int64(b.ctx, bits,
					    Z3_mk_bv_sort(b.ctx, qewid));
				    if (qesig) cv = b.tag_signed_constant(cv);
				    cv = match_width(cv);
				    clauses.push_back(
					  Z3_mk_eq(b.ctx, subj_at(cv), cv));
			      }
			} else if (tok.empty()) {
			      // Unrecognized input: consume one char so the
			      // scan always makes forward progress (a stuck
			      // parser here previously hung the simulation).
			      if (!par.at_end()) par.consume();
			}
		  }
		  par.skip_ws();
	    }
	    par.expect(')');
	    bool product_handled = false;
	    if (real_range_count == 1 && real_range_lower && real_range_upper
		  && clauses.size() == 1 && real_subject
		  && !scalar_real && !array_real) {
		  auto product = b.real_product_exprs.find(
			Z3_get_ast_id(b.ctx, subject));
		  double lower_value = 0.0, upper_value = 0.0;
		  bool lower_const = false, upper_const = false;
		  if (product != b.real_product_exprs.end()) {
			lower_const = z3_real_constant_fold_(b,
			      real_range_lower, lower_value);
			upper_const = z3_real_constant_fold_(b,
			      real_range_upper, upper_value);
		  }
		  if (product != b.real_product_exprs.end() && lower_const
		      && upper_const && isfinite(lower_value)
		      && isfinite(upper_value)) {
			uint64_t lower_key = 1, upper_key = 0;
			bool nonempty = z3_real_product_key_interval_(
			      product->second.multiplier, lower_value, upper_value,
			      lower_key, upper_key);
			if (real_bounds_parent) {
			      Z3_ast scalar = product->second.source;
			      auto&record = b.real_product_bounds[scalar];
			      if (!record.has) {
				    record.has = true;
				    record.valid = nonempty;
				    record.lower_key = lower_key;
				    record.upper_key = upper_key;
			      } else {
				    if (lower_key > record.lower_key)
					  record.lower_key = lower_key;
				    if (upper_key < record.upper_key)
					  record.upper_key = upper_key;
				    record.valid = record.valid && nonempty
					  && record.lower_key <= record.upper_key;
			      }
			}
			clauses.clear();
			if (nonempty)
			      clauses.push_back(z3_real_key_range_(b.ctx,
				    product->second.source, lower_key, upper_key));
			else
			      clauses.push_back(b.mk_false());
			product_handled = true;
		  }
	    }
	    if (!product_handled && real_range_count == 1 && affine_real
		  && clauses.size() == 1) {
		  if (real_bounds_parent) {
			double lower_value = 0.0, upper_value = 0.0;
			bool has_lower = real_range_lower
			      && b.real_constant(real_range_lower, lower_value);
			bool has_upper = real_range_upper
			      && b.real_constant(real_range_upper, upper_value);
			if (has_lower || has_upper) {
			      auto&bounds = b.real_bounds[affine_subject.variable];
			      if (has_lower) {
					double value = (lower_value - affine_subject.offset)
					      / affine_subject.scale;
					if (isfinite(value))
					      restrict_real_interval_(bounds,
						    affine_subject.scale > 0.0 ? "ge" : "le",
						    value);
			      }
			      if (has_upper) {
					double value = (upper_value - affine_subject.offset)
					      / affine_subject.scale;
					if (isfinite(value))
					      restrict_real_interval_(bounds,
						    affine_subject.scale > 0.0 ? "le" : "ge",
						    value);
			      }
			}
		  }
	    } else if (!product_handled && real_range_count == 1
		&& (scalar_real || (array_real && clauses.size() == 1))) {
		  if (real_range_lower)
			record_real_bound_(b, real_bounds_parent, "ge",
					   subject, real_range_lower, real_range_ge);
		  if (real_range_upper)
			record_real_bound_(b, real_bounds_parent, "le",
					   subject, real_range_upper, real_range_le);
	    }
	    b.integral_context_width = outer_context;
	    b.integral_context_sign = outer_sign;

	    if (clauses.empty()) return b.mk_true();
	    Z3_ast result = clauses.size() == 1 ? clauses[0]
		  : Z3_mk_or(b.ctx, (unsigned)clauses.size(), clauses.data());
	    if (real_points.size() == clauses.size())
		  b.real_point_atoms.emplace(result, make_pair(subject, std::move(real_points)));
	    return result;
      }

      if (op == "soft") {
	    // I4 (Phase 62c): soft constraint.  Build the inner expression
	    // as a Z3 boolean and queue it as a soft assert.
	    //
	    // Default weight 256: Z3's optimize check is multi-objective
	    // lex-ordered.  Our diversity bvxor minimize objectives produce
	    // costs in 0..2^width-1 (typically 0..255 for 8-bit props).  A
	    // soft default weight that's 256 ensures the soft preference
	    // dominates the bvxor diversity cost when both are feasible
	    // — soft constraints get satisfied unless a hard conflict.
	    // Hard constraints still take priority (soft asserts are
	    // optional by definition).
	    std::set<Z3Builder::VarRef> refs;
	    std::set<Z3Builder::VarRef>* saved = b.collect_refs;
	    size_t nested_soft_begin = b.pending_soft.size();
	    size_t nested_dist_begin = b.dist_specs.size();
	    size_t side_begin = b.side_constraints.size();
	    b.collect_refs = &refs;
	    b.soft_keyword_depth += 1;
	    Z3_ast inner = bv_to_bool(b.ctx, build_z3_atom(par, b));
	    size_t side_end = b.side_constraints.size();
	    if (side_end != side_begin) {
		  Z3_ast validity = constraint_side_conjunction_(
			b, side_begin, side_end);
		  Z3_ast valid_inner[2] = { validity, inner };
		  inner = Z3_mk_and(b.ctx, 2, valid_inner);
		  b.side_constraints.resize(side_begin);
	    }
	    b.soft_keyword_depth -= 1;
	    b.collect_refs = saved;
	    if (b.collect_preferences) {
		  // The owner of a nested preference is the complete outer soft
		  // expression, not just the dist subject. Thus `disable soft guard'
		  // also suppresses `(soft (guard -> x dist {...}))'. Scheduling
		  // continues to use each dist's subject-only refs.
                  ++b.preference_order;
		  for (size_t i = nested_soft_begin;
		       i < b.pending_soft.size(); ++i) {
			b.pending_soft[i].refs = refs;
                        b.pending_soft[i].priority = b.preference_order;
                  }
		  for (size_t i = nested_dist_begin;
		       i < b.dist_specs.size(); ++i) {
			b.dist_specs[i].disableable = true;
			b.dist_specs[i].disable_refs = refs;
                        b.dist_specs[i].priority = b.preference_order;
			for (auto&fallback : b.dist_specs[i].fallback) {
			      fallback.refs = refs;
                              fallback.priority = b.preference_order;
                        }
		  }
	    }
	    par.skip_ws();
	    par.expect(')');
	    Z3Builder::SoftAssert sa = {
		  b.guard_soft_assert(inner), 256, true /* from_soft_kw */, refs,
                  b.preference_order
	    };
	    if (b.collect_preferences)
		  b.pending_soft.push_back(sa);
	    return b.mk_true();
      }

      if (op == "disable-soft") {
	    // M3B-3: `disable soft <var>;` — record the property index(es) in
	    // the operand so any soft constraint referencing them is dropped
	    // before the pending soft asserts are applied. The operand is a
	    // plain variable reference (or a small expression over one); we
	    // collect every property it mentions.
	    std::set<Z3Builder::VarRef> refs;
	    std::set<Z3Builder::VarRef>* saved = b.collect_refs;
	    bool saved_refs_only = b.collect_refs_only;
	    b.collect_refs = &refs;
	    b.collect_refs_only = true;
	    (void) build_z3_atom(par, b);
	    b.collect_refs_only = saved_refs_only;
	    b.collect_refs = saved;
	    par.skip_ws();
	    par.expect(')');
            if (b.collect_preferences) {
                  ++b.preference_order;
                  for (const auto&ref : refs)
                        b.disabled_soft_refs[ref] = b.preference_order;
            }
	    return b.mk_true();
      }

      if (op == "dist") {
	    // C7 (Phase 62b): weighted distribution.
	    // Format: (dist <expr> (b MODE W <range>) ...)
	    // MODE is `:=' or `:/'. Historical `(b W <range>)' IR remains
	    // valid and gives a range its former aggregate `:/' meaning.
	    // - Hard constraint: <expr> ∈ union of all branches.
	    // - Soft preference: per branch, Z3_optimize_assert_soft of
	    //   `(<expr> matches branch)` with weight W, so the optimizer
	    //   prefers higher-weight branches when feasible.
	    std::set<Z3Builder::VarRef> subject_refs;
	    std::set<Z3Builder::VarRef>* saved_refs = b.collect_refs;
	    b.collect_refs = &subject_refs;
	    Z3_ast subject = bool_to_bv1(b.ctx, build_z3_atom(par, b));
	    b.collect_refs = saved_refs;
	    if (saved_refs)
		  saved_refs->insert(subject_refs.begin(), subject_refs.end());
	    unsigned sw = b.sv_of(subject);
	    bool subject_signed = b.is_signed(subject);
	    vector<Z3_ast> hard_clauses;
	      // RANDOM-DIST fix #2: structural record of this dist's branches,
	      // parallel to hard_clauses/pending_soft above, so the solver can
	      // later draw a value proportional to its weight instead of just
	      // preferring the heaviest branch (see Z3Builder::DistSpec).
	    Z3Builder::DistSpec dspec;
            dspec.rng_owner = b.cobj;
            dspec.priority = b.preference_order;
	    dspec.subject = subject;
	    dspec.guards = b.soft_guards;
	    dspec.width = sw;
	    dspec.refs = subject_refs;
	    dspec.disable_refs.clear();
	    dspec.exact_supported = false;
            dspec.requires_large_exact = false;
            dspec.state_weights = true;
            dspec.weight_state_refs = false;
	    dspec.disableable = b.soft_keyword_depth != 0;
	    bool exact_supported = true;
	    bool real_subject = b.is_real(subject);
	    bool real_points_supported = real_subject
		  && b.real_property(subject) != UINT_MAX;
	    dspec.real_subject = real_subject;
	    auto warn_exact_item_boundary = []() {
		  static bool warned = false;
		  if (!warned) {
			fprintf(stderr, "Warning: dist item is outside the "
				"ground <=64-bit common-order exact-sampling "
				"subset; using the weighted-soft fallback "
				"(further similar warnings suppressed).\n");
			warned = true;
		  }
	    };
	    if (real_subject) {
		  /* shortcut: finite static point items only; upgrade for exact real-range sampling. */
		  exact_supported = false;
	    }
	    auto width_mask = [](unsigned width) -> uint64_t {
		  return width >= 64 ? UINT64_MAX
			: ((uint64_t)1 << width) - 1;
	    };
	    auto ordered_coordinate = [&](uint64_t bits, unsigned width,
					  bool is_signed) -> uint64_t {
		  bits &= width_mask(width);
		  if (is_signed)
			bits ^= (uint64_t)1 << (width - 1);
		  return bits;
	    };
	    auto coerce_for_compare = [&](Z3_ast value, unsigned width,
					  bool use_signed) -> Z3_ast {
		  unsigned actual = bv_width(b.ctx, value);
		  if (actual == width) return value;
		  if (actual > width)
			return Z3_mk_extract(b.ctx, width - 1, 0, value);
		  return use_signed
			? Z3_mk_sign_ext(b.ctx, width - actual, value)
			: Z3_mk_zero_ext(b.ctx, width - actual, value);
	    };
	    auto ground_at_width = [&](Z3_ast value, unsigned width,
					 bool use_signed,
					 uint64_t& bits,
					 const string* source_ir) -> bool {
		  if (!value || width == 0 || width > 64)
			return false;
		  unsigned source_width = b.sv_of(value);
		  value = coerce_for_compare(value, width, use_signed);
		  value = b.resolve_constant_aliases(value);
		  value = Z3_simplify(b.ctx, value);
		  if (!z3_ground_uint64(b.ctx, value, bits)) {
			if (!source_ir) return false;
			IRParser value_parser(*source_ir);
			uint64_t state_bits = 0;
			bool overflow = false, negative = false, state_value = false;
			if (!eval_runtime_integral_ir(value_parser, b, state_bits,
				      overflow, &negative, &state_value)
			    || overflow || !state_value || !value_parser.at_end())
			      return false;
			if (source_width == 0 || source_width > 64) return false;
			uint64_t source_mask = width_mask(source_width);
			state_bits &= source_mask;
			if (width > source_width && use_signed
			    && (state_bits & ((uint64_t)1 << (source_width - 1))))
			      state_bits |= ~source_mask;
			bits = state_bits;
		  }
		  bits &= width_mask(width);
		  return true;
	    };
	    auto parse_integral_atom = [&](bool& ok, string* source_ir) -> Z3_ast {
		  par.skip_ws();
		  const char* start = par.p;
		  bool recognized = *start == '('
			|| strncmp(start, "c:", 2) == 0
			|| strncmp(start, "f:", 2) == 0
			|| strncmp(start, "p:", 2) == 0
			|| strncmp(start, "u:", 2) == 0
			|| strncmp(start, "m:", 2) == 0
			|| strncmp(start, "a:", 2) == 0
			|| strncmp(start, "r:", 2) == 0
			|| strncmp(start, "x:", 2) == 0
			|| strncmp(start, "s:", 2) == 0
			|| strncmp(start, "e:", 2) == 0;
		  Z3_ast value = build_z3_atom(par, b);
		  if (source_ir) *source_ir = string(start, par.p - start);
		  ok = recognized && par.p != start && value;
		  if (!ok) return 0;
		  value = bool_to_bv1(b.ctx, value);
		  Z3_sort sort = Z3_get_sort(b.ctx, value);
		  ok = Z3_get_sort_kind(b.ctx, sort) == Z3_BV_SORT;
		  return ok ? value : 0;
	    };
	    auto subject_domain_endpoint = [&](unsigned width, bool high,
					       uint64_t& bits) -> bool {
		  if (sw == 0 || sw > 64 || width < sw || width > 64)
			return false;
		  if (!subject_signed) {
			bits = high ? width_mask(sw) : 0;
			return true;
		  }
		  if (high) {
			bits = sw == 64 ? (UINT64_MAX >> 1)
			      : (((uint64_t)1 << (sw - 1)) - 1);
			return true;
		  }
		  bits = (uint64_t)1 << (sw - 1);
		  if (width > sw)
			bits |= width_mask(width) & ~width_mask(sw);
		  return true;
	    };
	      // Items wider than 64 bits keep ground ordered coordinates as
	      // exact bit-vector numerals (see z3_resolve_dist_exact_wide).
	    auto wide_bit = [&](unsigned width, unsigned pos) -> Z3_ast {
		  std::unique_ptr<bool[]> bits(new bool[width]);
		  for (unsigned i = 0; i < width; ++i) bits[i] = i == pos;
		  return Z3_mk_bv_numeral(b.ctx, width, bits.get());
	    };
	    auto ground_wide = [&](Z3_ast value, unsigned width,
				   bool use_signed, Z3_ast& out) -> bool {
		  if (!value || width == 0) return false;
		  value = coerce_for_compare(value, width, use_signed);
		  value = b.resolve_constant_aliases(value);
		  value = Z3_simplify(b.ctx, value);
		  if (!Z3_is_numeral_ast(b.ctx, value)) return false;
		  out = value;
		  return true;
	    };
	    auto ordered_wide = [&](Z3_ast bits, unsigned width,
				    bool is_signed) -> Z3_ast {
		  if (!is_signed) return bits;
		  return Z3_simplify(b.ctx, Z3_mk_bvxor(b.ctx, bits,
					wide_bit(width, width - 1)));
	    };
	    auto subject_domain_wide = [&](unsigned width, bool high,
					   Z3_ast& out) -> bool {
		  if (sw == 0 || width < sw) return false;
		  std::unique_ptr<bool[]> bits(new bool[width]);
		  for (unsigned i = 0; i < width; ++i) {
			if (!subject_signed)
			      bits[i] = high && i < sw;
			else if (high)
			      bits[i] = i + 1 < sw;
			else
			      bits[i] = i + 1 >= sw;
		  }
		  out = Z3_mk_bv_numeral(b.ctx, width, bits.get());
		  return true;
	    };
	    bool saw_branch = false;
	    vector<Z3_ast> explicit_memberships;
	    bool have_default_item = false;
	    unsigned default_weight = 0, default_soft_weight = 0;
	    bool default_dynamic_weight = false;
	    Z3_ast default_weight_expression = nullptr;
	    par.skip_ws();
	    while (par.peek() != ')' && !par.at_end()) {
		  // A branch is `(b MODE W <range>)`; 2023 default uses
		  // `(d :/ W default)`.
		  if (par.peek() != '(') break;
		  par.consume(); // '('
		  string br_op = par.read_token();
		  bool is_default = br_op == "d";
		  if (br_op != "b" && !is_default) {
			if (real_subject) real_points_supported = false;
			// Unknown branch shape; skip to matching ')'.
			int depth = 1;
			while (!par.at_end() && depth > 0) {
			      char c = par.consume();
			      if (c == '(') ++depth;
			      else if (c == ')') --depth;
			}
			par.skip_ws();
			continue;
		  }
		  saw_branch = true;
		  bool range_weight_per_value = false;
		  bool legacy_range_weight = false;
		  par.skip_ws();
		  if (par.peek() == ':') {
			string mode = par.read_token();
			if (mode == ":=17") {
			      range_weight_per_value = true;
			      legacy_range_weight = true;
			} else if (mode == ":/17") {
			      legacy_range_weight = true;
			} else if (mode == ":=")
			      range_weight_per_value = true;
			else if (mode != ":/") {
			      static bool warned_mode = false;
			      if (!warned_mode) {
				    fprintf(stderr, "Warning: unknown dist range-weight "
					    "mode '%s'; treating it as :/ (further "
					    "similar warnings suppressed).\n",
					    mode.c_str());
				    warned_mode = true;
			      }
			}
			dspec.legacy_range_weights = dspec.legacy_range_weights
			      || legacy_range_weight;
		  }
		  uint64_t weight64 = 1;
		  bool weight_overflow = false;
                  bool state_weight = false;
                  bool weight_has_refs = false;
                  bool weight_has_state_checks = false;
		  Z3_ast weight_expression = nullptr;
		  if (!eval_runtime_integral_ir(par, b, weight64,
						 weight_overflow, nullptr, &state_weight,
						 &weight_expression, &weight_has_refs,
                                                 &weight_has_state_checks)) {
                        state_weight = false;
                        if (weight_has_state_checks) {
                              // Rebuild in the owning solver so checks and their
                              // symbolic guards refer to its actual variables.
                              weight_expression = build_z3_atom(par, b);
                              b.nonground_weight_state_checks = true;
                        } else {
			static bool warned_weight = false;
			if (!warned_weight) {
			      fprintf(stderr, "Warning: dist weight expression could "
				      "not be evaluated at randomize time; its branch "
				      "has zero weight (further similar warnings "
				      "suppressed).\n");
			      warned_weight = true;
			}
			/* Consume the malformed weight atom so recovery always
			 * advances to the branch value. Use a private builder to
			 * avoid turning the ignored weight into a solver variable. */
			const char* before = par.p;
			Z3Builder ignored(b.ctx, b.defn, b.cobj);
			(void) build_z3_atom(par, ignored);
			if (par.p == before && !par.at_end()) par.consume();
			weight64 = 0;
                        }
                  }
                  dspec.state_weights = dspec.state_weights && state_weight;
                  dspec.weight_state_refs = dspec.weight_state_refs
                        || weight_has_refs;
		  bool dynamic_weight = weight_expression != nullptr;
		  if (!dynamic_weight && weight_overflow) {
			static bool warned_weight_overflow = false;
			if (!warned_weight_overflow) {
			      fprintf(stderr, "Warning: dist weight result exceeds "
				      "the runtime uint64 representation; using the "
				      "weighted-soft fallback with a saturated "
				      "objective (further similar warnings "
				      "suppressed).\n");
			      warned_weight_overflow = true;
			}
			exact_supported = false;
			if (real_subject) real_points_supported = false;
		  } else if (!dynamic_weight && weight64 > UINT_MAX) {
			static bool warned_weight_width = false;
			if (!warned_weight_width) {
			      fprintf(stderr, "Warning: dist weight exceeds the "
				      "exact-sampling UINT_MAX boundary; using the "
				      "weighted-soft fallback (further similar "
				      "warnings suppressed).\n");
			      warned_weight_width = true;
			}
			exact_supported = false;
			if (real_subject) real_points_supported = false;
		  }
		  unsigned weight = dynamic_weight ? 1
			: weight_overflow || weight64 > UINT_MAX
			      ? UINT_MAX : (unsigned)weight64;
		  unsigned soft_weight = dynamic_weight ? 1 : weight;
		  Z3_ast clause = b.mk_false();
		  if (is_default) {
			if (real_subject) real_points_supported = false;
			string marker = par.read_token();
			par.expect(')');
			if (marker != "default" || have_default_item) {
			      exact_supported = false;
			      warn_exact_item_boundary();
			      par.skip_ws();
			      continue;
			}
			have_default_item = true;
			default_weight = weight;
			default_soft_weight = soft_weight;
			default_dynamic_weight = dynamic_weight;
			default_weight_expression = weight_expression;
			par.skip_ws();
			continue;
		  }
		  par.skip_ws();
		  if (par.peek() == '[') {
			par.consume();
			par.skip_ws();
			bool lo_open = par.peek() == '*';
			if (lo_open) par.consume();
			bool lo_valid = lo_open;
			string lo_source_ir;
			Z3_ast lo_raw = lo_open ? 0
			      : parse_integral_atom(lo_valid, &lo_source_ir);
			par.expect(',');
			par.skip_ws();
			bool hi_open = par.peek() == '*';
			if (hi_open) par.consume();
			bool hi_valid = hi_open;
			string hi_source_ir;
			Z3_ast hi_raw = hi_open ? 0
			      : parse_integral_atom(hi_valid, &hi_source_ir);
			par.expect(']');
			bool lo_order_signed = subject_signed
			      && (lo_open || (lo_raw && b.is_signed(lo_raw)));
			bool hi_order_signed = subject_signed
			      && (hi_open || (hi_raw && b.is_signed(hi_raw)));

			  // Match `inside' sizing: one context width for the
			  // subject and every present endpoint. Keeping the typed
			  // endpoint AST is essential for narrow signed constants.
			unsigned rw = sw;
			if (lo_raw && b.sv_of(lo_raw) > rw) rw = b.sv_of(lo_raw);
			if (hi_raw && b.sv_of(hi_raw) > rw) rw = b.sv_of(hi_raw);
		    Z3_ast c1 = lo_raw
			  ? (real_subject || b.is_real(lo_raw)
				? Z3_mk_fpa_geq(b.ctx,
				      z3_to_real_(b, subject), z3_to_real_(b, lo_raw))
				: lo_order_signed
			    ? Z3_mk_bvsge(b.ctx,
				  coerce_for_compare(subject, rw, true),
				  coerce_for_compare(lo_raw, rw, true))
				    : Z3_mk_bvuge(b.ctx,
					  coerce_for_compare(subject, rw, false),
					  coerce_for_compare(lo_raw, rw, false)))
			      : 0;
		    Z3_ast c2 = hi_raw
			  ? (real_subject || b.is_real(hi_raw)
				? Z3_mk_fpa_leq(b.ctx,
				      z3_to_real_(b, subject), z3_to_real_(b, hi_raw))
				: hi_order_signed
				    ? Z3_mk_bvsle(b.ctx,
					  coerce_for_compare(subject, rw, true),
					  coerce_for_compare(hi_raw, rw, true))
				    : Z3_mk_bvule(b.ctx,
					  coerce_for_compare(subject, rw, false),
					  coerce_for_compare(hi_raw, rw, false)))
			      : 0;
			if (!lo_valid || !hi_valid) {
			      clause = b.mk_false();
			      exact_supported = false;
			      warn_exact_item_boundary();
			} else if (c1 && c2) {
			      Z3_ast both[2] = {c1, c2};
			      clause = Z3_mk_and(b.ctx, 2, both);
			} else if (c1) {
			      clause = c1;
			} else if (c2) {
			      clause = c2;
			} else {
			      clause = b.mk_true();
			}

			if (real_subject) {
			      if (!lo_valid || !hi_valid || lo_open || hi_open
				  || dynamic_weight || range_weight_per_value
				  || weight == 0) {
					real_points_supported = false;
			      } else {
					double lo_value = 0.0, hi_value = 0.0;
					bool values_ok = lo_raw && hi_raw
					      && b.real_constant(lo_raw, lo_value)
					      && b.real_constant(hi_raw, hi_value)
					      && isfinite(lo_value) && isfinite(hi_value)
					      && lo_value <= hi_value;
					if (!values_ok)
					      real_points_supported = false;
					else
					      dspec.real_ranges.push_back(
						    {lo_value, hi_value, weight});
				      }
			} else if (rw > 64) {
			      Z3_ast lo_wide = 0, hi_wide = 0;
			      bool wide_ok = lo_order_signed == hi_order_signed
				    && lo_valid && hi_valid
				    && (lo_open ? subject_domain_wide(rw, false, lo_wide)
					: ground_wide(lo_raw, rw, lo_order_signed, lo_wide))
				    && (hi_open ? subject_domain_wide(rw, true, hi_wide)
					: ground_wide(hi_raw, rw, hi_order_signed, hi_wide));
			      if (!wide_ok) {
				    exact_supported = false;
				    warn_exact_item_boundary();
			      }
			      if (range_weight_per_value && weight != 0)
				    soft_weight = UINT_MAX;
			      if (weight != 0 && wide_ok) {
				    dspec.requires_large_exact = true;
			      Z3Builder::DistBranch db = {
					  weight, true, range_weight_per_value,
					  rw, lo_order_signed, 0, 0,
					  ordered_wide(lo_wide, rw, lo_order_signed),
					  ordered_wide(hi_wide, rw, hi_order_signed),
					  weight_expression, false, nullptr
				    };
				    dspec.branches.push_back(db);
			      }
			} else {
			uint64_t lo_bits = 0, hi_bits = 0;
		    bool real_range = real_subject
			  || (lo_raw && b.is_real(lo_raw))
			  || (hi_raw && b.is_real(hi_raw));
		    bool bounds_ok = !real_range && lo_valid && hi_valid && (lo_open
			      ? subject_domain_endpoint(rw, false, lo_bits)
			      : ground_at_width(lo_raw, rw, lo_order_signed,
						lo_bits, &lo_source_ir));
			bounds_ok = (hi_valid && (hi_open
			      ? subject_domain_endpoint(rw, true, hi_bits)
			      : ground_at_width(hi_raw, rw, hi_order_signed,
				hi_bits, &hi_source_ir))) && bounds_ok;
			bool common_order = lo_order_signed == hi_order_signed;
			bool coordinate_signed = lo_order_signed;
			if (!common_order && bounds_ok && subject_signed
			    && !lo_open && !hi_open) {
			      uint64_t sign_bit = (uint64_t)1 << (rw - 1);
			      // When both endpoints are nonnegative in the signed subject's
			      // range, signed and unsigned comparisons have the same order.
			      // Keep each endpoint's original comparison in `clause'; only
			      // the sampler uses this common ordered coordinate.
			      if (lo_bits < sign_bit && hi_bits < sign_bit) {
				    common_order = true;
				    coordinate_signed = true;
			      }
			}
			bounds_ok = bounds_ok && common_order;
			uint64_t lo_coord = 1, hi_coord = 0;
			if (bounds_ok) {
			      lo_coord = ordered_coordinate(lo_bits, rw,
						    coordinate_signed);
			      hi_coord = ordered_coordinate(hi_bits, rw,
						    coordinate_signed);
			} else {
			      exact_supported = false;
			      warn_exact_item_boundary();
			}
			if (range_weight_per_value && weight != 0
			    && bounds_ok && hi_coord >= lo_coord) {
			      uint64_t span = hi_coord - lo_coord + 1;
			      if (span == 0 || span > UINT_MAX / weight)
				    soft_weight = UINT_MAX;
			      else
				    soft_weight = weight * (unsigned)span;
			}
			if (weight != 0 && bounds_ok) {
			      if (hi_coord >= lo_coord) {
			            uint64_t exact_span = hi_coord - lo_coord + 1;
			            if (exact_span == 0 || exact_span > 512)
			                  dspec.requires_large_exact = true;
			      }
			      Z3Builder::DistBranch db = {
				    weight, true, range_weight_per_value,
				    rw, coordinate_signed, lo_coord, hi_coord,
				    nullptr, nullptr, weight_expression, false, nullptr
			      };
			      dspec.branches.push_back(db);
			}
			}
		  } else {
			bool value_valid = false;
			string value_source_ir;
			Z3_ast value_raw = parse_integral_atom(value_valid,
							    &value_source_ir);
			unsigned vw = sw;
			if (value_valid && b.sv_of(value_raw) > vw)
			      vw = b.sv_of(value_raw);
		    bool value_compare_signed = subject_signed && value_valid
			  && b.is_signed(value_raw);
		    Z3_ast value = value_valid
			  ? coerce_for_compare(value_raw, vw,
					       value_compare_signed) : 0;
		    if (value && (real_subject || b.is_real(value_raw)))
			  clause = Z3_mk_fpa_eq(b.ctx,
				z3_to_real_(b, subject), z3_to_real_(b, value_raw));
		    else if (value)
			  clause = Z3_mk_eq(b.ctx,
				    coerce_for_compare(subject, vw,
						       value_compare_signed), value);
		    if (real_subject) {
			  if (!value_valid || dynamic_weight) {
				real_points_supported = false;
			  } else {
				Z3_ast point = value_raw;
				if (!b.is_real(value_raw)) {
				      Z3_ast integral_value =
					    b.resolve_constant_aliases(value_raw);
				      Z3_ast real_value = b.is_signed(value_raw)
					    ? Z3_mk_fpa_to_fp_signed(b.ctx,
						  Z3_mk_fpa_rne(b.ctx), integral_value,
						  z3_real_sort_(b.ctx))
					    : Z3_mk_fpa_to_fp_unsigned(b.ctx,
						  Z3_mk_fpa_rne(b.ctx), integral_value,
						  z3_real_sort_(b.ctx));
				      point = z3_from_real_(b, real_value);
				}
				point = Z3_simplify(b.ctx, point);
				uint64_t point_bits = 0;
				if (!Z3_is_numeral_ast(b.ctx, point)
				    || !z3_ground_uint64(b.ctx, point, point_bits)
				    || !isfinite(z3_bits_real_(point_bits))) {
				      real_points_supported = false;
				} else if (weight != 0) {
				      dspec.real_points.push_back({point, weight});
				}
			  }
		    } else {
			uint64_t value_bits = 0;
			Z3_ast value_wide = 0;
			bool value_ok = value_valid && !b.is_real(value_raw)
			      && (vw > 64
				  ? ground_wide(value_raw, vw, value_compare_signed,
						value_wide)
				  : ground_at_width(value_raw, vw,
						value_compare_signed, value_bits,
						&value_source_ir));
			if (!value_ok) {
			      exact_supported = false;
			      warn_exact_item_boundary();
			}
			if (weight != 0 && value_ok && vw > 64) {
			      dspec.requires_large_exact = true;
			      Z3_ast coord = ordered_wide(value_wide, vw,
						  value_compare_signed);
			      Z3Builder::DistBranch db = {
				    weight, true, false, vw,
				    value_compare_signed, 0, 0, coord, coord,
				    weight_expression, false, nullptr
			      };
			      dspec.branches.push_back(db);
			} else if (weight != 0 && value_ok) {
			      Z3Builder::DistBranch db = {
				    weight, false, false, vw,
				    value_compare_signed,
				    value_bits, value_bits, nullptr, nullptr,
				    weight_expression, false, nullptr
			      };
			      dspec.branches.push_back(db);
			}
		    }
		  }
		  par.skip_ws();
		  par.expect(')'); // close (b ...)
		  par.skip_ws();
		  explicit_memberships.push_back(clause);
		  if (dynamic_weight) {
			Z3_sort weight_sort = Z3_get_sort(b.ctx, weight_expression);
			Z3_ast zero = Z3_mk_unsigned_int64(b.ctx, 0, weight_sort);
			Z3_ast positive = Z3_mk_not(b.ctx,
			      Z3_mk_eq(b.ctx, weight_expression, zero));
			Z3_ast guarded[2] = {clause, positive};
			clause = Z3_mk_and(b.ctx, 2, guarded);
		  }
		  if (weight == 0 && !dynamic_weight)
			continue;
		  hard_clauses.push_back(clause);
		  // Retain the optimizer approximation with this distribution
		  // rather than installing every dist objective globally. That lets
		  // solve...before activate the group at the subject's ordering rank.
		  // An ordinary hard dist is not affected by `disable soft'; only a
		  // dist nested in an outer soft owns disableable references.
		  Z3Builder::SoftAssert sa = {
			b.guard_soft_assert(clause), soft_weight,
			false /* dist */,
			dspec.disableable ? subject_refs
					  : std::set<Z3Builder::VarRef>(), dspec.priority
		  };
		  dspec.fallback.push_back(sa);
		  // Scope std::randomize also keeps the weighted-soft group as the
		  // fallback; class randomize schedules the structural group
		  // below and attempts exact sampling first.
		  if (b.collect_preferences && b.defn == nullptr)
			b.pending_soft.push_back(sa);
	    }
	    par.expect(')');
	    if (have_default_item) {
		  Z3_ast excluded = b.mk_false();
		  if (explicit_memberships.size() == 1) {
			excluded = explicit_memberships.front();
		  } else if (!explicit_memberships.empty()) {
			excluded = Z3_mk_or(b.ctx,
			      (unsigned)explicit_memberships.size(),
			      explicit_memberships.data());
		  }
		  Z3_ast default_membership = Z3_mk_not(b.ctx, excluded);
		  Z3_ast clause = default_membership;
		  if (default_dynamic_weight) {
			Z3_sort weight_sort = Z3_get_sort(
			      b.ctx, default_weight_expression);
			Z3_ast zero = Z3_mk_unsigned_int64(b.ctx, 0, weight_sort);
			Z3_ast positive = Z3_mk_not(b.ctx,
			      Z3_mk_eq(b.ctx, default_weight_expression, zero));
			Z3_ast guarded[2] = {clause, positive};
			clause = Z3_mk_and(b.ctx, 2, guarded);
		  }
		  if (default_weight || default_dynamic_weight) {
			hard_clauses.push_back(clause);
			Z3Builder::SoftAssert sa = {
			      b.guard_soft_assert(clause), default_soft_weight,
			      false /* dist */,
			      dspec.disableable ? subject_refs
					: std::set<Z3Builder::VarRef>(), dspec.priority
			};
			dspec.fallback.push_back(sa);
			if (b.collect_preferences && b.defn == nullptr)
			      b.pending_soft.push_back(sa);
			Z3_ast wide_lo = nullptr, wide_hi = nullptr;
			uint64_t hi = sw >= 64 ? UINT64_MAX
			      : sw ? (((uint64_t)1 << sw) - 1) : 0;
			if (sw > 64) {
			      std::unique_ptr<bool[]> bits(new bool[sw]);
			      for (unsigned i = 0; i < sw; ++i) bits[i] = false;
			      wide_lo = Z3_mk_bv_numeral(b.ctx, sw, bits.get());
			      for (unsigned i = 0; i < sw; ++i) bits[i] = true;
			      wide_hi = Z3_mk_bv_numeral(b.ctx, sw, bits.get());
			}
			Z3Builder::DistBranch db = {
			      default_weight, true, false, sw, false, 0, hi,
			      wide_lo, wide_hi, default_weight_expression,
			      true, default_membership
			};
			dspec.branches.push_back(db);
			dspec.requires_large_exact = true;
		  }
	    }
	    if (real_subject) {
		  exact_supported = real_points_supported;
		  dspec.real_points_supported = real_points_supported;
		  if (!real_points_supported) warn_exact_item_boundary();
	    }
	    // Keep the structural eligibility independent of an enclosing
	    // constraint guard. The resolver may use exact sampling for a large
	    // guarded dist only after proving every guard active in the current
	    // solve context; inactive and unresolved guards must not be sampled.
	    dspec.exact_supported_without_guard = exact_supported
		  && (!dspec.branches.empty()
		      || (real_subject && (!dspec.real_points.empty()
					   || !dspec.real_ranges.empty())));
	    dspec.exact_supported = dspec.exact_supported_without_guard
		  && b.soft_guards.empty();
	      // Scope std::randomize keeps its weighted soft group as the
	      // fallback, but resolves each exact-capable dist by a draw first.
	    if (b.collect_preferences
		&& (!dspec.fallback.empty() || !dspec.state_weights))
		  b.dist_specs.push_back(dspec);
	    if (hard_clauses.empty())
		  return saw_branch ? b.mk_false() : b.mk_true();
	    if (hard_clauses.size() == 1) return hard_clauses[0];
	    return Z3_mk_or(b.ctx, (unsigned)hard_clauses.size(), hard_clauses.data());
      }

      // Unknown operator — legacy callers skip it; the direct scope-queue
      // route rejects it rather than silently weakening a constraint.
      if (b.strict_ir)
	    b.state_errors.push_back("unsupported scope queue constraint operator: " + op);
      int depth = 1;
      while (!par.at_end() && depth > 0) {
	    char c = par.consume();
	    if (c == '(') ++depth;
	    else if (c == ')') --depth;
      }
      return b.mk_true();
}

// Parse the full constraint IR string into Z3 assertions (implicit AND)
static Z3_ast parse_constraint_ir(const string& ir, Z3Builder& b)
{
      IRParser par(ir);
      vector<Z3_ast> assertions;
	/* A builder may parse many independent constraint strings. Append only
	 * aliases created by this parse so every occurrence is constrained once
	 * without repeatedly growing earlier conjunctions. */
      size_t alias_begin = b.constant_aliases.size();

      while (!par.at_end()) {
	    par.skip_ws();
	    if (par.at_end()) break;
	    const char* before = par.p;
	    size_t side_begin = b.side_constraints.size();
	    size_t checks_begin = b.state_checks.size();
	    Z3_ast expr = constraint_value_to_bool_(b, build_z3_atom(par, b));
	    size_t side_end = b.side_constraints.size();
	    size_t checks_end = b.state_checks.size();
	    if (side_end != side_begin) {
		  Z3_ast validity = constraint_side_conjunction_(
			b, side_begin, side_end);
		  Z3_ast valid_expr[2] = { validity, expr };
		  expr = Z3_mk_and(b.ctx, 2, valid_expr);
		  b.side_constraints.resize(side_begin);
	    }
	    // Keep evaluation-error branches satisfiable long enough to obtain a
	    // diagnostic model. The solve normally asserts every check false; if
	    // that is UNSAT, the relaxed assertion proves which guarded read failed.
	    if (checks_end != checks_begin) {
		  Z3_ast either[2] = {
			expr, constraint_state_error_disjunction_(
			      b, checks_begin, checks_end)
		  };
		  expr = Z3_mk_or(b.ctx, 2, either);
	    }
	    if (par.p == before) {
		  if (b.strict_ir)
			b.state_errors.push_back("malformed scope queue constraint IR");
		  static bool warned_no_progress = false;
		  if (!warned_no_progress) {
			fprintf(stderr, "Warning: malformed constraint IR made no "
				"parser progress; skipping one byte (further "
				"similar warnings suppressed).\n");
			warned_no_progress = true;
		  }
		  if (*par.p) par.consume();
		  continue;
	    }
	    assertions.push_back(expr);
      }

      for (size_t i = alias_begin ; i < b.constant_aliases.size()
	   ; i += 1) {
	    const auto& alias = b.constant_aliases[i];
	    assertions.push_back(Z3_mk_eq(b.ctx, alias.first, alias.second));
      }

      if (assertions.empty()) return b.mk_true();
      if (assertions.size() == 1) return assertions[0];
      return Z3_mk_and(b.ctx, (unsigned)assertions.size(), assertions.data());
}

/* Extract uint64 bits from a vvp_cobject property (up to 64 bits). */
static uint64_t cobj_prop_bits(vvp_cobject* cobj, unsigned idx)
{
      vvp_vector4_t vec;
      cobj->get_vec4(idx, vec);
      uint64_t bits = 0;
      unsigned wid = vec.size();
      if (wid > 64) wid = 64;
      for (unsigned b = 0; b < wid; ++b)
	    if (vec.value(b) == BIT4_1) bits |= (1ULL << b);
      return bits;
}

static uint64_t cobj_prop_real_bits_(vvp_cobject*cobj, unsigned idx)
{
      return z3_real_bits_(cobj->get_real(idx));
}

/* Read one ordered packed-property slice. The parent can exceed 64 bits;
 * each solve-before variable remains a scalar slice of at most 64 bits. */
static bool cobj_prop_slice_bits_(vvp_cobject*cobj, unsigned idx,
				  unsigned offset, unsigned width,
				  uint64_t&bits)
{
      if (!cobj || !width || width > 64) return false;
      vvp_vector4_t vec;
      cobj->get_vec4(idx, vec);
      if (offset > vec.size() || width > vec.size() - offset)
	    return false;
      bits = 0;
      for (unsigned bit = 0; bit < width; ++bit)
	    if (vec.value(offset + bit) == BIT4_1)
		  bits |= UINT64_C(1) << bit;
      return true;
}

static bool cobj_set_prop_vec4_(vvp_cobject*cobj, unsigned idx,
                                const vvp_vector4_t&value)
{
      vvp_vector4_t current;
      cobj->get_vec4(idx, current);
      if (current.size() != value.size()) return false;
      cobj->set_vec4(idx, value);
      return true;
}

/* Resolve the synthetic vvp_cobject that stores one unpacked-struct class
 * property. The compiler only emits member tokens for a scalar outer
 * property, so word zero is the complete value aggregate. */
static vvp_cobject*cobj_struct_prop(vvp_cobject*cobj, unsigned outer)
{
      if (!cobj) return nullptr;
      vvp_object_t object;
      cobj->get_object(outer, object, 0);
      vvp_cobject*member_owner = object.peek<vvp_cobject>();
      if (!member_owner || !member_owner->get_defn()->is_struct_type())
	    return nullptr;
      return member_owner;
}

static uint64_t cobj_member_bits(vvp_cobject*cobj, unsigned outer,
				 unsigned member)
{
      vvp_cobject*owner = cobj_struct_prop(cobj, outer);
      return owner ? cobj_prop_bits(owner, member) : 0;
}

static uint64_t cobj_member_elem_bits(vvp_cobject*cobj, unsigned outer,
				      unsigned member, unsigned elem)
{
      vvp_cobject*owner = cobj_struct_prop(cobj, outer);
      return owner ? cobj_elem_bits(owner, member, elem) : 0;
}

static bool cobj_member_elem_vec4_(vvp_cobject*cobj, unsigned outer,
				   unsigned member, unsigned elem,
				   vvp_vector4_t&value)
{
      vvp_cobject*owner = cobj_struct_prop(cobj, outer);
      return owner && cobj_elem_vec4_(owner, member, elem, value);
}

static bool vec4_to_uint64_(const vvp_vector4_t&value, uint64_t&bits)
{
      if (value.size() == 0 || value.size() > 64) return false;
      bits = 0;
      for (unsigned bit = 0 ; bit < value.size() ; bit += 1) {
	    if (value.value(bit) == BIT4_1)
		  bits |= UINT64_C(1) << bit;
	    else if (value.value(bit) != BIT4_0)
		  return false;
      }
      return true;
}

/* Create a fresh vvp_darray for the given %new/darray-style type text
 * (subset used by rand dynamic-array properties). */
static vvp_darray* make_darray_for_type(const string&text, size_t size)
{
      unsigned word_wid = 0;
      size_t n = 0;
      if (text == "b8")   return new vvp_darray_atom<uint8_t>(size);
      if (text == "b16")  return new vvp_darray_atom<uint16_t>(size);
      if (text == "b32")  return new vvp_darray_atom<uint32_t>(size);
      if (text == "b64")  return new vvp_darray_atom<uint64_t>(size);
      if (text == "sb8")  return new vvp_darray_atom<int8_t>(size);
      if (text == "sb16") return new vvp_darray_atom<int16_t>(size);
      if (text == "sb32") return new vvp_darray_atom<int32_t>(size);
      if (text == "sb64") return new vvp_darray_atom<int64_t>(size);
      if ((1 == sscanf(text.c_str(), "v%u%zn", &word_wid, &n))
	  && n == text.size())
	    return new vvp_darray_vec4(size, word_wid);
      if ((1 == sscanf(text.c_str(), "sv%u%zn", &word_wid, &n))
	  && n == text.size())
	    return new vvp_darray_vec4(size, word_wid);
      return new vvp_darray_vec4(size, 32);
}

/* Decode the size-variable container descriptor. Dynamic arrays retain the
 * historical bare element encoding. A queue is Q<MAX>:<ENC>, where MAX is
 * its declared maximum element count (0 for an unbounded queue). Rand queue
 * lowering currently admits only integral elements, so every queue created
 * here is the vec4 flavor and elem_width is exact. */
struct random_container_desc_t {
      bool is_queue = false;
      uint64_t max_size = 0;
      string elem_type;
      unsigned elem_width = 32;
      bool elem_integral = false;
};

static random_container_desc_t random_container_desc_(const string&text)
{
      random_container_desc_t desc;
      desc.elem_type = text;
      if (!text.empty() && text[0] == 'Q') {
	    char*end = nullptr;
	    desc.max_size = strtoull(text.c_str() + 1, &end, 10);
	    if (end != text.c_str() + 1 && end && *end == ':') {
		  desc.is_queue = true;
		  desc.elem_type = string(end + 1);
	    }
      }

      unsigned width = 0;
      size_t n = 0;
      const char*elem = desc.elem_type.c_str();
      if ((1 == sscanf(elem, "b%u%zn", &width, &n) && n == desc.elem_type.size())
	  || (1 == sscanf(elem, "sb%u%zn", &width, &n) && n == desc.elem_type.size())
	  || (1 == sscanf(elem, "v%u%zn", &width, &n) && n == desc.elem_type.size())
	  || (1 == sscanf(elem, "sv%u%zn", &width, &n) && n == desc.elem_type.size())) {
	    desc.elem_width = width ? width : 32;
	    desc.elem_integral = true;
      }
      return desc;
}

static const uint64_t RANDOM_CONTAINER_SIZE_CAP = UINT64_C(65536);

static uint64_t random_container_size_cap_(const string&text)
{
      random_container_desc_t desc = random_container_desc_(text);
      uint64_t cap = RANDOM_CONTAINER_SIZE_CAP;
      if (desc.is_queue && desc.max_size && desc.max_size < cap)
	    cap = desc.max_size;
      return cap;
}

static vvp_darray* make_random_container_(const random_container_desc_t&desc,
					  size_t size)
{
      if (desc.is_queue)
	    return new vvp_queue_vec4;
      return make_darray_for_type(desc.elem_type, size);
}

/* Read the current bits of an array-property element (darray object or
 * static array), for the satisfied-already pre-check and xor targets. */
/* One scalar property of ONE ELEMENT of an object-handle array property. */
static uint64_t cobj_qelem_member_bits(vvp_cobject* cobj, unsigned qprop,
				       unsigned elem, unsigned member)
{
      if (!cobj) return 0;
      vvp_object_t propobj;
      cobj->get_object(qprop, propobj, 0);
      vvp_darray*da = propobj.peek<vvp_darray>();
      if (!da || elem >= da->get_size()) return 0;
      vvp_object_t elemobj;
      da->get_word(elem, elemobj);
      vvp_cobject*eco = elemobj.peek<vvp_cobject>();
      if (!eco) return 0;
      return cobj_prop_bits(eco, member);
}

static uint64_t cobj_elem_bits(vvp_cobject* cobj, unsigned idx, unsigned elem,
                                size_t leaf)
{
      vvp_object_t propobj;
      get_leaf_object_(cobj, idx, leaf, propobj);
      if (vvp_darray*da = propobj.peek<vvp_darray>()) {
	    if (elem >= da->get_size()) return 0;
	    vvp_vector4_t vec;
	    da->get_word(elem, vec);
	    uint64_t bits = 0;
	    unsigned wid = vec.size(); if (wid > 64) wid = 64;
	    for (unsigned b = 0; b < wid; ++b)
		  if (vec.value(b) == BIT4_1) bits |= (1ULL << b);
	    return bits;
      }
      if (vvp_assoc_base*assoc = propobj.peek<vvp_assoc_base>()) {
	    string key_text, val_str;
	    vvp_vector4_t val_vec;
	    double val_real = 0;
	    int val_kind = -1;
	    if (!assoc->peek_entry(elem, key_text, val_vec, val_real,
				   val_str, val_kind) || val_kind != 0)
		  return 0;
	    uint64_t bits = 0;
	    unsigned wid = val_vec.size();
	    if (wid > 64) wid = 64;
	    for (unsigned bit = 0 ; bit < wid ; bit += 1)
		  if (val_vec.value(bit) == BIT4_1) bits |= (UINT64_C(1) << bit);
	    return bits;
      }
      vvp_vector4_t vec;
      cobj->get_vec4(idx, vec, elem);
      uint64_t bits = 0;
      unsigned wid = vec.size(); if (wid > 64) wid = 64;
      for (unsigned b = 0; b < wid; ++b)
	    if (vec.value(b) == BIT4_1) bits |= (1ULL << b);
      return bits;
}

static bool cobj_elem_vec4_(vvp_cobject*cobj, unsigned idx, unsigned elem,
                            vvp_vector4_t&value, size_t leaf)
{
      vvp_object_t propobj;
      get_leaf_object_(cobj, idx, leaf, propobj);
      if (vvp_darray*da = propobj.peek<vvp_darray>()) {
            if (elem >= da->get_size()) return false;
            da->get_word(elem, value);
            return true;
      }
      if (vvp_assoc_base*assoc = propobj.peek<vvp_assoc_base>()) {
            string key_text, val_str;
            double val_real = 0;
            int val_kind = -1;
            return assoc->peek_entry(elem, key_text, value, val_real,
                                     val_str, val_kind) && val_kind == 0;
      }
      cobj->get_vec4(idx, value, elem);
      return value.size() != 0;
}

static Z3_ast z3_vec4_constant_(Z3_context ctx,
                                const vvp_vector4_t&value,
                                unsigned width)
{
      if (width == 0 || value.size() != width || !vec4_is_two_state_(value))
            return nullptr;
      vector<Z3_ast> chunks;
      for (unsigned high = width; high > 0;) {
            unsigned low = high > 64 ? high - 64 : 0;
            unsigned chunk_width = high - low;
            uint64_t bits = 0;
            for (unsigned bit = 0; bit < chunk_width; ++bit)
                  if (value.value(low + bit) == BIT4_1)
                        bits |= UINT64_C(1) << bit;
            chunks.push_back(Z3_mk_unsigned_int64(
                  ctx, bits, Z3_mk_bv_sort(ctx, chunk_width)));
            high = low;
      }
      Z3_ast result = chunks[0];
      for (size_t idx = 1; idx < chunks.size(); ++idx)
            result = Z3_mk_concat(ctx, result, chunks[idx]);
      return result;
}

/* Write bits into an array-property element. */
/* Write a complete value into an array-property element. A fixed array
 * element keeps its declared width; the value is truncated or zero-extended
 * to it. */
static void cobj_set_elem_vec4_(vvp_cobject* cobj, unsigned idx, unsigned elem,
				const vvp_vector4_t&value, size_t leaf = 0)
{
      vvp_object_t propobj;
      get_leaf_object_(cobj, idx, leaf, propobj);
      if (vvp_darray*da = propobj.peek<vvp_darray>()) {
	    if (elem >= da->get_size()) return;
	    da->set_word(elem, value);
	    const class_type*defn = cobj->get_defn();
	    if (defn->property_is_static(idx))
		  defn->static_randomize_transaction_mark_dirty(idx, leaf);
	    return;
      }
      if (vvp_assoc_base*assoc = propobj.peek<vvp_assoc_base>()) {
	    (void) assoc->poke_entry(elem, value, 0.0, string(), 0);
	    const class_type*defn = cobj->get_defn();
	    if (defn->property_is_static(idx))
		  defn->static_randomize_transaction_mark_dirty(idx, leaf);
	    return;
      }
      vvp_vector4_t vec;
      cobj->get_vec4(idx, vec, elem);
      unsigned wid = vec.size();
      if (wid == 0) return;
      for (unsigned b = 0; b < wid; ++b)
	    vec.set_bit(b, b < value.size() ? value.value(b) : BIT4_0);
      cobj->set_vec4(idx, vec, elem);
}

/* Current size of a dynamic-array property (0 when unallocated). */
static uint64_t cobj_darray_size(vvp_cobject* cobj, unsigned idx,
				 size_t leaf)
{
      vvp_object_t propobj;
      get_leaf_object_(cobj, idx, leaf, propobj);
      if (vvp_darray*da = propobj.peek<vvp_darray>())
	    return da->get_size();
      if (vvp_assoc_base*assoc = propobj.peek<vvp_assoc_base>())
	    return assoc->size();
      return 0;
}

/* Replace unknown runtime caller slots with typed atoms whose errors follow
 * the existing guarded-constraint handling in build_z3_atom(). */
string vvp_z3_mark_unknown_slots(const string&ir, const vector<bool>&unknown)
{
      string result;
      const char*begin = ir.c_str();
      const char*p = begin;
      while (*p) {
	    bool token_start = p == begin
		  || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
	    if (token_start && p[0] == 'v' && p[1] == ':') {
		  char*end = nullptr;
		  unsigned long slot = strtoul(p + 2, &end, 10);
		  if (end != p + 2 && *end == ':' && slot < unknown.size()
		      && unknown[(size_t)slot]) {
			result += "xbad";
			p = end;
			continue;
		  }
	    }
	    result += *p++;
      }
      return result;
}

/* Substitute "v:N:W[:s]" value-slot tokens with shaped constants. The
 * runtime stack carries only raw bits, so the IR token is the authoritative
 * SystemVerilog width/sign metadata. Retaining it also prevents a signed
 * byte such as 8'h8d, widened by an intermediate runtime operation, from
 * becoming the unrelated 32-bit value 0xffffff8d in the solver. */
static string substitute_slots(const string& ir,
                                const vector<uint64_t>& slot_vals)
{
      if (slot_vals.empty()) return ir;
      string result;
      const char*begin = ir.c_str();
      const char* p = begin;
      while (*p) {
	    // Match a complete value-slot token. Queue value slots use `qv:';
	    // treating the embedded `v:' as scalar substitution rewrites qv:N:W
	    // to the invalid token qc:V before queue expansion can see it.
	    bool token_start = p == begin
		  || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
	    if (token_start && p[0]=='v' && p[1]==':') {
		  const char*q = p + 2;
		  unsigned slot = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
		  unsigned width = 32;
		  bool is_signed = false;
		  if (*q == ':') {
			q++;
			width = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
			if (width == 0 || width > 64) width = 32;
			if (q[0] == ':' && q[1] == 's') {
			      is_signed = true;
			      q += 2;
			}
		  }
		  if (slot < slot_vals.size()) {
			uint64_t value = slot_vals[slot];
			if (width < 64)
			      value &= (UINT64_C(1) << width) - 1;
			result += "c:" + to_string(value) + ":"
			       + to_string(width) + (is_signed ? ":s" : "");
		  } else {
			result += "c:0:" + to_string(width)
			       + (is_signed ? ":s" : "");
		  }
		  p = q;
	    } else {
		  result += *p++;
	    }
      }
      return result;
}

/* Inline caller-state function captures use fv:N:W[:s]. Unlike ordinary
 * scalar value slots, their result must not collapse X/Z to zero before the
 * constraint solve. */
static bool substitute_function_slots_(const string&ir,
      const vector<vvp_vector4_t>&slot_vals, string&result, string&error)
{
      result.clear();
      const char*begin = ir.c_str();
      const char*p = begin;
      while (*p) {
            bool token_start = p == begin
                  || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
            if (!token_start || p[0] != 'f' || p[1] != 'v' || p[2] != ':') {
                  result += *p++;
                  continue;
            }
            const char*q = p + 3;
            char*end = nullptr;
            unsigned long slot = strtoul(q, &end, 10);
            if (end == q || *end != ':') {
                  error = "malformed inline constraint function capture";
                  return false;
            }
            q = end + 1;
            unsigned long width = strtoul(q, &end, 10);
            if (end == q || width == 0 || width > UINT_MAX) {
                  error = "invalid inline constraint function capture width";
                  return false;
            }
            q = end;
            bool is_signed = q[0] == ':' && q[1] == 's';
            if (is_signed) q += 2;
            if (slot > UINT_MAX || slot >= slot_vals.size()
                || slot_vals[(size_t)slot].size() != width) {
                  error = "missing inline constraint function capture slot "
                        + to_string(slot);
                  return false;
            }
            const vvp_vector4_t&value = slot_vals[(size_t)slot];
            for (unsigned bit = 0; bit < value.size(); ++bit)
                  if (value.value(bit) != BIT4_0 && value.value(bit) != BIT4_1) {
                        error = "X/Z value in inline constraint function capture slot "
                              + to_string(slot);
                        return false;
                  }
            string constant = "c:0:" + to_string(width)
                  + (is_signed ? ":s" : "");
            if (width <= 64) {
                  uint64_t bits = 0;
                  for (unsigned bit = 0; bit < width; ++bit)
                        if (value.value(bit) == BIT4_1) bits |= UINT64_C(1) << bit;
                  constant = "c:" + to_string(bits) + ":" + to_string(width)
                        + (is_signed ? ":s" : "");
            } else {
                  /* Constraint IR constants are bounded to 64 bits; the
                   * elaborator currently admits only representable results. */
                  error = "inline constraint function capture width exceeds 64 bits";
                  return false;
            }
            result += constant;
            p = q;
      }
      return true;
}

/* Class-constraint function captures retain their complete four-state value.
 * Build wide constants from existing concat/trunc IR instead of narrowing the
 * runtime value through uint64_t. */
static bool substitute_class_slots_(const string&ir,
      const vector<vvp_vector4_t>&slot_vals, string&result, string&error,
      unsigned min_width = 0)
{
      result.clear();
      const char*begin = ir.c_str();
      const char*p = begin;
      while (*p) {
            bool token_start = p == begin
                  || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
            if (!token_start || p[0] != 'v' || p[1] != ':') {
                  result += *p++;
                  continue;
            }
            const char*q = p + 2;
            char*end = nullptr;
            unsigned long slot = strtoul(q, &end, 10);
            if (end == q || *end != ':') {
                  error = "malformed class constraint function capture";
                  return false;
            }
            q = end + 1;
            unsigned long width = strtoul(q, &end, 10);
            if (end == q || width == 0 || width > UINT_MAX) {
                  error = "invalid class constraint function capture width";
                  return false;
            }
            q = end;
            bool is_signed = q[0] == ':' && q[1] == 's';
            if (is_signed) q += 2;
            if (width <= min_width) {
                  result.append(p, q - p);
                  p = q;
                  continue;
            }
            if (slot > UINT_MAX || slot >= slot_vals.size()
                || slot_vals[(size_t)slot].size() == 0) {
                  error = "missing class constraint function capture slot "
                        + to_string(slot);
                  return false;
            }
            const vvp_vector4_t&value = slot_vals[(size_t)slot];
            if (value.size() != width) {
                  error = "class constraint function capture slot "
                        + to_string(slot) + " has width "
                        + to_string(value.size()) + ", expected "
                        + to_string(width);
                  return false;
            }
            bool unknown = false;
            for (unsigned bit = 0; bit < value.size(); ++bit)
                  unknown = unknown || (value.value(bit) != BIT4_0
                        && value.value(bit) != BIT4_1);
            if (unknown) {
                  result += "xbad:" + to_string(width)
                        + (is_signed ? ":s" : "");
                  p = q;
                  continue;
            }
            string constant;
            for (unsigned high = value.size(); high > 0;) {
                  unsigned low = high > 64 ? high - 64 : 0;
                  unsigned chunk_width = high - low;
                  uint64_t bits = 0;
                  for (unsigned bit = 0; bit < chunk_width; ++bit)
                        if (value.value(low + bit) == BIT4_1)
                              bits |= UINT64_C(1) << bit;
                  constant += "c:" + to_string(bits) + ":"
                            + to_string(chunk_width) + " ";
                  high = low;
            }
            if (value.size() > 64) constant = "(concat " + constant + ")";
            else constant.resize(constant.size() - 1);
            if (is_signed)
                  constant = "(trunc:" + to_string(width) + ":s "
                           + constant + ")";
            result += constant;
            p = q;
      }
      return true;
}

/* Value slots wider than 64 bits cannot pass through the uint64_t slot
 * vectors. Substitute them from their complete runtime values first, leaving
 * narrower slots for the ordinary path. */
bool vvp_z3_substitute_wide_value_slots(const string&ir,
      const vector<vvp_vector4_t>&slot_words, string&result, string&error)
{
      return substitute_class_slots_(ir, slot_words, result, error, 64);
}

/* Scope std::randomize may also carry queue/darray membership operands.
 * qv:N:W[:s] expands known elements to ordinary constants and unknown ones
 * to qbad:W[:s], which the typed inside path turns into a guard-aware 18.3
 * error. Keep qempty:W[:s] so an empty queue is false rather than vacuously
 * true, while retaining its declared type for context sizing. */
static const unsigned QELEM_MAX_ELEMENTS = 1u << 18;


static string substitute_scope_object_slots(
      const string&ir, const vector<vector<uint64_t> >&object_vals,
      const vector<vector<bool> >&object_known)
{
      string result;
      const char*p = ir.c_str();
      while (*p) {
	    if (strncmp(p, "(qelem qe:", 10) == 0
		|| strncmp(p, "(qelem qb:", 10) == 0) {
		  /* Element of a captured caller queue/darray at a possibly
		     symbolic index: an ite chain over its current elements.
		     A missing or four-state element is 0 for a 2-state array
		     and xbad:W (an 18.3 error) for a 4-state one. */
		  bool two_state = p[8] == 'b';
		  const char*q = p + 10;
		  unsigned slot = (unsigned)strtoul(q,
						 const_cast<char**>(&q), 10);
		  if (*q != ':') { result += *p++; continue; }
		  q += 1;
		  unsigned width = (unsigned)strtoul(q,
						const_cast<char**>(&q), 10);
		  bool is_signed = false;
		  if (q[0] == ':' && q[1] == 's') { is_signed = true; q += 2; }
		  if (*q != ' ' || !width || width > 64) {
			result += *p++;
			continue;
		  }
		  q += 1;
		  const char*idx_begin = q;
		  if (*q == '(') {
			int depth = 0;
			do {
			      if (*q == '(') depth += 1;
			      else if (*q == ')') depth -= 1;
			      q += 1;
			} while (*q && depth > 0);
		  } else {
			while (*q && !isspace((unsigned char)*q) && *q != ')')
			      q += 1;
		  }
		  if (*q != ')') { result += *p++; continue; }
		  string index_ir(idx_begin, q - idx_begin);
		  string suffix = is_signed ? ":s" : "";
		  string missing = two_state
			? "c:0:" + to_string(width) + suffix
			: "xbad:" + to_string(width) + suffix;
		  string expanded = missing;
		  if (slot < object_vals.size()
		      && object_vals[slot].size() <= QELEM_MAX_ELEMENTS) {
			const vector<uint64_t>&vals = object_vals[slot];
			shared_ptr<qsel_table_s> table(new qsel_table_s);
			table->missing = missing;
			for (size_t i = 0 ; i < vals.size() ; i += 1) {
			      bool known = slot < object_known.size()
				    && i < object_known[slot].size()
				    && object_known[slot][i];
			      uint64_t value = vals[i];
			      if (width < 64)
				    value &= (UINT64_C(1) << width) - 1;
			      table->elements.push_back(known
				    ? "c:" + to_string(value) + ":"
				      + to_string(width) + suffix
				    : missing);
			}
			expanded = qsel_text_(table, width, is_signed, index_ir);
		  }
		  result += expanded;
		  p = q + 1;
		  continue;
	    }
	    if (strncmp(p, "(qfield qf:", 11) == 0) {
		  const char*q = p + 11;
		  unsigned slot = (unsigned)strtoul(q,
						 const_cast<char**>(&q), 10);
		  if (*q != ':') { result += *p++; continue; }
		  q += 1;
		  (void)strtoul(q, const_cast<char**>(&q), 10); // member id
		  if (*q != ':') { result += *p++; continue; }
		  q += 1;
		  unsigned width = (unsigned)strtoul(q,
						const_cast<char**>(&q), 10);
		  if (width == 0 || width > 64) width = 32;
		  bool is_signed = false;
		  if (q[0] == ':' && q[1] == 's') {
			is_signed = true;
			q += 2;
		  }
		  if (*q != ' ') { result += *p++; continue; }
		  q += 1;
		  const char*idx_begin = q;
		  if (*q == '(') {
			int depth = 0;
			do {
			      if (*q == '(') depth += 1;
			      else if (*q == ')') depth -= 1;
			      q += 1;
			} while (*q && depth > 0);
		  } else {
			while (*q && !isspace((unsigned char)*q) && *q != ')')
			      q += 1;
		  }
		  if (*q != ')') { result += *p++; continue; }
		  string index_ir(idx_begin, q - idx_begin);
		  string suffix = is_signed ? ":s" : "";
		  string expanded = "c:0:" + to_string(width) + suffix;
		  if (slot < object_vals.size()) {
			const vector<uint64_t>&vals = object_vals[slot];
			for (size_t i = vals.size() ; i-- > 0 ; ) {
			      uint64_t value = vals[i];
			      if (width < 64)
				    value &= (UINT64_C(1) << width) - 1;
			      expanded = "(ite (eq " + index_ir + " c:"
				    + to_string(i) + ":32) c:"
				    + to_string(value) + ":" + to_string(width)
				    + suffix + " " + expanded + ")";
			}
		  }
		  result += expanded;
		  p = q + 1;
	    } else if (p[0] == 'q' && p[1] == 'v' && p[2] == ':') {
		  const char*q = p + 3;
		  unsigned slot = (unsigned)strtoul(q,
						 const_cast<char**>(&q), 10);
		  unsigned width = 32;
		  bool is_signed = false;
		  if (*q == ':') {
			q++;
			width = (unsigned)strtoul(q,
						const_cast<char**>(&q), 10);
			if (*q == ':' && q[1] == 's') { is_signed = true; q += 2; }
		  }
		  if (slot >= object_vals.size() || object_vals[slot].empty()) {
			result += "qempty:" + to_string(width)
			      + (is_signed ? ":s" : "");
		  } else {
			for (size_t i = 0 ; i < object_vals[slot].size() ; i += 1) {
			      if (i) result += " ";
			      bool known = slot < object_known.size()
				    && i < object_known[slot].size()
				    && object_known[slot][i];
			      result += known
				    ? "c:" + to_string(object_vals[slot][i])
					  + ":" + to_string(width)
					  + (is_signed ? ":s" : "")
				    : "qbad:" + to_string(width)
					  + (is_signed ? ":s" : "");
			}
		  }
		  p = q;
	    } else {
		  result += *p++;
	    }
      }
      return result;
}

static bool rand_active_(const class_type*, vvp_cobject*,
                         const vector<bool>*, unsigned);
static bool rand_member_active_(const class_type*, vvp_cobject*,
                                const vector<bool>*, unsigned, unsigned);

/* IEEE 1800-2017 18.5.8.1/18.5.13 and 1800-2023 18.5.7.1/18.5.12:
 * expand state collections before solving, preserving predicate guards.
 * Reuse IRParser and the typed Z3 evaluator. Evaluation errors are carried
 * until enclosing guards are evaluated; an excluded null/OOB read is not an
 * error, regardless of the order of the guard's subexpressions. */
struct state_foreach_value_t {
      string text;
      string error;
      bool ground = false;
};

class state_foreach_expander_t {
      const vector<vvp_vector4_t>&slots_;
      const vector<vvp_object_t>&objects_;
      vector<vvp_object_t> queues_;
      vvp_cobject*receiver_;
      const vector<bool>*active_;
      z3_object_graph_t*graph_;
      Z3_context context_;
      unsigned template_depth_ = 0;

      static bool decimal_(const string&text, uint64_t&value)
      {
            if (text.empty()) return false;
            value = 0;
            for (char c : text) {
                  if (c < '0' || c > '9'
                      || value > (UINT64_MAX - (c - '0')) / 10) return false;
                  value = value * 10 + (c - '0');
            }
            return true;
      }

      static bool unsigned_token_(const string&text, unsigned&value)
      {
            uint64_t number;
            if (!decimal_(text, number) || number > UINT_MAX) return false;
            value = number;
            return true;
      }

      static bool header_(const string&text, const char*prefix,
                          unsigned&slot, unsigned&member, unsigned&width,
                          bool&sign, bool field)
      {
            if (text.compare(0, strlen(prefix), prefix) != 0) return false;
            istringstream input(text.substr(strlen(prefix)));
            string part;
            if (!getline(input, part, ':') || !unsigned_token_(part, slot)) return false;
            if (field && (!getline(input, part, ':')
                || !unsigned_token_(part, member))) return false;
            if (!getline(input, part, ':') || !unsigned_token_(part, width)
                || width == 0 || width > 64) return false;
            sign = !input.eof();
            return !sign || (getline(input, part) && part == "s");
      }

      static void constant_(state_foreach_value_t&out, uint64_t value,
                            unsigned width = 1, bool sign = false)
      {
            out.text = "c:" + to_string(value) + ":" + to_string(width)
                  + (sign ? ":s" : "");
            out.error.clear();
            out.ground = true;
      }

      static void error_(state_foreach_value_t&out, const string&message,
                         unsigned width = 1, bool sign = false)
      {
            constant_(out, 0, width, sign);
            out.error = message;
            out.ground = false;
      }

      bool number_(const state_foreach_value_t&value, uint64_t&bits,
                   bool*negative = nullptr)
      {
            if (!value.ground || !value.error.empty()) return false;
            IRParser parser(value.text);
            // Even an inactive ternary arm determines width/signedness
            // (IEEE 1800-2017/2023 11.6.1, 11.8.2). Retain its typed
            // canonical references while evaluating a known state result.
            Z3Builder builder(context_, receiver_->get_defn(), receiver_, graph_);
            builder.prop_active = active_;
            builder.object_vals = &objects_;
            bool overflow = false;
            return eval_runtime_integral_ir(parser, builder, bits, overflow, negative)
                  && !overflow && parser.at_end();
      }

      static void word_(state_foreach_value_t&out, const vvp_vector4_t&word,
                        unsigned width, bool sign)
      {
            if (word.size() != width) {
                  error_(out, "state value width does not match constraint metadata", width, sign);
                  return;
            }
            uint64_t bits = 0;
            for (unsigned bit = 0; bit < width; ++bit) {
                  if (word.value(bit) != BIT4_0 && word.value(bit) != BIT4_1) {
                        error_(out, "X/Z state value in constraint (IEEE 1800-2017/2023 18.3)", width, sign);
                        return;
                  }
                  if (word.value(bit) == BIT4_1) bits |= UINT64_C(1) << bit;
            }
            constant_(out, bits, width, sign);
      }

      void field_(state_foreach_value_t&out, vvp_cobject*record,
                  unsigned member, unsigned width, bool sign)
      {
            if (!record) {
                  error_(out, "null/non-class state foreach element", width, sign);
                  return;
            }
            const class_type*type = record->get_defn();
            if (member >= type->property_count()
                || type->property_array_size(member) != 1
                || type->property_vec4_width(member) != width) {
                  error_(out, "invalid state foreach field metadata", width, sign);
                  return;
            }
            // IEEE 1800-2017 18.5.9 / 1800-2023 18.5.8: aliases of
            // selected fields participate in the same problem, even when
            // reached through an otherwise state-only foreach collection.
            if (graph_) {
                  unsigned idx = graph_->intern(record, member);
                  if (graph_->active(idx)) {
                        out.text = "g:" + to_string(idx) + ":" + to_string(width)
                              + (sign ? ":s" : "");
                        out.ground = false;
                        return;
                  }
            }
            vvp_vector4_t word;
            record->get_vec4(member, word);
            word_(out, word, width, sign);
      }

      /* x:I.J.P:W:E[:s]:t -- a nested fixed-array element read as caller
       * state. Elements that belong to the problem are left symbolic. */
      bool nested_state_element_(state_foreach_value_t&out)
      {
            const string&token = out.text;
            if (token.size() < 4 || token.compare(token.size() - 2, 2, ":t") != 0)
                  return true;
            vector<unsigned> path;
            const char*p = token.c_str() + 2;
            while (*p) {
                  char*end = nullptr;
                  unsigned long idx = strtoul(p, &end, 10);
                  if (end == p || idx > UINT_MAX) return false;
                  path.push_back((unsigned)idx);
                  p = end;
                  if (*p == '.') { ++p; continue; }
                  break;
            }
            if (path.empty() || *p != ':') return false;
            char*end = nullptr;
            unsigned long width = strtoul(p + 1, &end, 10);
            if (end == p + 1 || *end != ':' || !width || width > 64) return false;
            p = end + 1;
            unsigned long elem = strtoul(p, &end, 10);
            if (end == p) return false;
            bool sign = end[0] == ':' && end[1] == 's';
            vvp_cobject*record = receiver_;
            for (size_t i = 0; record && i + 1 < path.size(); ++i) {
                  if (path[i] >= record->get_defn()->property_count()) return false;
                  vvp_object_t child;
                  record->get_object(path[i], child, 0);
                  record = child.peek<vvp_cobject>();
            }
            if (!record) {
                  error_(out, "X/Z value in constraint state (IEEE 1800-2017/2023 18.3)",
                         (unsigned)width, sign);
                  return true;
            }
            if (path.back() >= record->get_defn()->property_count()
                || elem >= record->get_defn()->property_array_size(path.back()))
                  return false;
            if (graph_ && graph_->element_active(graph_->intern(record, path.back()),
                                                 (unsigned)elem))
                  return true;
            vvp_vector4_t word;
            record->get_vec4(path.back(), word, (unsigned)elem);
            word_(out, word, (unsigned)width, sign);
            return true;
      }

      bool property_(state_foreach_value_t&out)
      {
            string token = out.text;
            vector<unsigned> path;
            unsigned first = 0, member = 0, width = 0; bool sign = false;
            bool scalar = token[0] == 'p', aggregate = token[0] == 'm';
            if (scalar || aggregate) {
                  if (!header_(token, scalar ? "p:" : "m:", first, member,
                               width, sign, aggregate)) return false;
                  path.push_back(first);
                  if (aggregate) path.push_back(member);
            } else {
                  size_t end = token.find(':', 2);
                  if (end == string::npos || !header_("0:" + token.substr(end+1),
                      "", first, member, width, sign, false)) return false;
                  istringstream input(token.substr(2, end-2));
                  string part;
                  while (getline(input, part, '.')) {
                        if (!unsigned_token_(part, first)) return false;
                        path.push_back(first);
                  }
                  if (path.empty() || token[end-1] == '.') return false;
            }
            vvp_cobject*record = receiver_;
            for (size_t i = 0; record && i + 1 < path.size(); ++i) {
                  const class_type*type = record->get_defn();
                  if (path[i] >= type->property_count()
                      || type->property_array_size(path[i]) != 1
                      || type->property_base_type(path[i]) != "o") return false;
                  vvp_object_t child;
                  record->get_object(path[i], child, 0);
                  record = child.peek<vvp_cobject>();
            }
            if (record && (path.back() >= record->get_defn()->property_count()
                || record->get_defn()->property_vec4_width(path.back()) != width)) return false;
            if (!graph_ && scalar && rand_active_(receiver_->get_defn(), receiver_, active_, first))
                  return true;
            if (!graph_ && aggregate && record && rand_member_active_(receiver_->get_defn(),
                receiver_, active_, path[0], path[1])) return true;
            field_(out, record, path.back(), width, sign);
            return true;
      }

      vvp_darray*queue_(unsigned slot, state_foreach_value_t&out)
      {
            const vvp_object_t&object = queues_[slot];
            if (object.test_nil()) return nullptr; // empty, unallocated storage
            if (!object.peek<vvp_darray_object>() && !object.peek<vvp_queue_object>()) {
                  error_(out, "state foreach object is not a queue/dynamic array of objects");
                  return nullptr;
            }
            return object.peek<vvp_darray>();
      }

      /* Direct caller-state collections are integral queues/darrays. Keep
       * their scalar representation separate from queue_(), whose object
       * element check protects the existing owner/member field template. */
      vvp_darray*direct_queue_(unsigned slot, state_foreach_value_t&out)
      {
            const vvp_object_t&object = queues_[slot];
            if (object.test_nil()) return nullptr; // empty, unallocated storage
            vvp_darray*array = object.peek<vvp_darray>();
            if (!array) {
                  error_(out, "direct state foreach collection is not a queue/dynamic array");
                  return nullptr;
            }
            return array;
      }

    public:
      state_foreach_expander_t(const vector<vvp_vector4_t>&slots,
                              const vector<vvp_object_t>&objects,
                              vvp_cobject*receiver, const vector<bool>*active,
                              z3_object_graph_t*graph)
      : slots_(slots), objects_(objects), queues_(objects.size()),
        receiver_(receiver), active_(active), graph_(graph)
      {
            Z3_config config = Z3_mk_config();
            context_ = Z3_mk_context(config);
            Z3_del_config(config);
      }
      ~state_foreach_expander_t() { Z3_del_context(context_); }

      bool expression(IRParser&parser, state_foreach_value_t&out)
      {
            if (parser.peek() == '[') {
                  parser.consume();
                  state_foreach_value_t lo, hi;
                  if (!expression(parser, lo) || !parser.expect(',')
                      || !expression(parser, hi) || !parser.expect(']')) return false;
                  out.text = "[" + lo.text + "," + hi.text + "]";
                  out.error = lo.error.empty() ? hi.error : lo.error;
                  out.ground = lo.ground && hi.ground;
                  return true;
            }
            if (parser.peek() != '(') {
                  out.text = parser.read_token();
                  if (out.text.empty()) return false;
                  if (out.text == "L" || out.text == "C")
                        return template_depth_ != 0;
                  if (out.text.compare(0, 2, "v:") == 0) {
                        unsigned slot = 0, member = 0, width = 0; bool sign = false;
                        if (!header_(out.text, "v:", slot, member, width, sign, false)
                            || slot >= slots_.size()) return false;
                        word_(out, slots_[slot], width, sign);
                  } else if (out.text.compare(0, 2, "c:") == 0) {
                        string spec = out.text.substr(2);
                        size_t colon = spec.find(':');
                        uint64_t value;
                        unsigned width = 32, member = 0, unused = 0;
                        bool sign = false;
                        if (!decimal_(spec.substr(0, colon), value)) return false;
                        if (colon != string::npos
                            && !header_("0:" + spec.substr(colon + 1), "",
                                        unused, member, width, sign, false)) return false;
                        out.ground = true;
                  } else if (out.text.compare(0, 2, "p:") == 0
                             || out.text.compare(0, 2, "m:") == 0
                             || out.text.compare(0, 2, "r:") == 0) {
                        if (!property_(out)) return false;
                  } else if (out.text.compare(0, 2, "x:") == 0) {
                        if (!nested_state_element_(out)) return false;
                  } else if (out.text.compare(0, 2, "s:") != 0
                             && out.text.compare(0, 2, "e:") != 0
			     && out.text.compare(0, 2, "a:") != 0
                             && out.text != ":=" && out.text != ":/"
                             && out.text != ":=17" && out.text != ":/17") return false;
                  return true;
            }
            parser.consume();
            string op = parser.read_token();
            if (op.empty()) return false;
            if (op == "hselectfield") {
                  out.text = "(hselectfield" + capture_balanced_form(parser) + ")";
                  out.ground = false;
                  return true;
            }
            if (op == "heq" || op == "hne") {
                  if (template_depth_) {
                        out.text = "(" + op + capture_balanced_form(parser) + ")";
                        return true;
                  }
                  auto index_value = [&](IRParser&index, uint64_t&value, string&error) {
                        state_foreach_value_t item;
                        bool negative = false;
                        if (expression(index, item) && number_(item, value, &negative)
                            && !negative) return true;
                        error = item.error.empty() ? "invalid state class-handle index" : item.error;
                        return false;
                  };
                  vvp_object_t left, right;
                  string left_error, right_error;
                  read_constraint_handle_(parser, receiver_, &objects_, &queues_,
                                          index_value, left, left_error);
                  read_constraint_handle_(parser, receiver_, &objects_, &queues_,
                                          index_value, right, right_error);
                  if (!parser.expect(')')) return false;
                  if (!left_error.empty() || !right_error.empty())
                        error_(out, left_error.empty() ? right_error : left_error);
                  else constant_(out, op == "heq" ? left == right : left != right);
                  return true;
            }
            // Independent rand-array templates still belong to the existing
            // size/element solver passes (2017 18.5.8.1 / 2023 18.5.7.1).
            // Check their structure, then retain the original template: its
            // L is not an index into this state collection.
            if (op == "strforeach") {
                  unsigned property = 0;
                  if (template_depth_
                      || !unsigned_token_(parser.read_token(), property)
                      || property >= receiver_->get_defn()->property_count())
                        return false;
                  const char*begin = parser.p;
                  state_foreach_value_t ignored;
                  ++template_depth_;
                  bool valid = expression(parser, ignored);
                  --template_depth_;
                  if (!valid || !parser.expect(')')) return false;
                  out.text = "(strforeach " + to_string(property)
                        + string(begin, parser.p - begin);
                  return true;
            }
            if (op == "assocforeach") {
                  unsigned property = 0;
                  if (template_depth_
                      || !unsigned_token_(parser.read_token(), property)
                      || property >= receiver_->get_defn()->property_count())
                        return false;
                  const char*begin = parser.p;
                  state_foreach_value_t ignored;
                  ++template_depth_;
                  bool valid = expression(parser, ignored);
                  --template_depth_;
                  if (!valid || !parser.expect(')')) return false;
                  out.text = "(assocforeach " + to_string(property)
                        + string(begin, parser.p - begin);
                  return true;
            }
            if (op == "qkeymember") {
                  unsigned member = 0, unused = 0, width = 0; bool sign = false;
                  if (!header_(parser.read_token(), "", member, unused,
                               width, sign, false)
                      || !parser.expect(')')) return false;
                  out.text = "(qkeymember " + to_string(member) + ":"
                        + to_string(width) + (sign ? ":s)" : ")");
                  out.ground = false;
                  return true;
            }
            if (op == "dynforeach" || op == "delem" || op == "qmelem") {
                  const char*begin = parser.p;
                  string header = parser.read_token();
                  unsigned property = 0, member = 0, width = 0; bool sign = false;
                  if (op == "dynforeach" && !header.empty()
                      && header[0] == 'S') {
                        const char*text = header.c_str() + 1;
                        char*end = nullptr;
                        unsigned long outer = strtoul(text, &end, 10);
                        if (end == text || *end != ':'
                            || outer >= receiver_->get_defn()->property_count())
                              return false;
                        text = end + 1;
                        unsigned long field = strtoul(text, &end, 10);
                        if (end == text || *end != ':') return false;
                        text = end + 1;
                        unsigned long element_width = strtoul(text, &end, 10);
                        if (end == text || element_width == 0
                            || (*end != 0 && !(*end == ':' && end[1] == 's'
                                               && end[2] == 0))) return false;
                        property = (unsigned)outer;
                        member = (unsigned)field;
                        width = (unsigned)element_width;
                        sign = *end == ':';
                  } else if (!header_(header, "", property, member, width,
                                     sign, op == "qmelem")
                             || property >= receiver_->get_defn()->property_count())
                        return false;
                  bool loop = op == "dynforeach";
                  if (loop && template_depth_) return false;
                  if (loop) ++template_depth_;
                  state_foreach_value_t ignored;
                  bool valid = expression(parser, ignored);
                  if (loop) --template_depth_;
                  if (!valid || !parser.expect(')')) return false;
                  out.text = "(" + op + string(begin, parser.p - begin);
                  return true;
            }
            if (op == "qforeach") {
                  unsigned slot = 0, member = 0;
                  if (template_depth_ || !unsigned_token_(parser.read_token(), slot)
                      || slot >= objects_.size()
                      || !unsigned_token_(parser.read_token(), member)) return false;
                  parser.skip_ws();
                  const char*begin = parser.p;
                  state_foreach_value_t ignored;
                  ++template_depth_;
                  bool valid = expression(parser, ignored);
                  --template_depth_;
                  string body(begin, parser.p - begin);
                  if (!valid || !parser.expect(')')) return false;
                  // UINT_MAX-1 denotes a direct caller-state associative
                  // array. Its loop variable ranges over existing keys,
                  // regardless of the element value type.
                  if (member == UINT_MAX || member == UINT_MAX - 1) {
                        queues_[slot] = objects_[slot];
                  } else {
                        vvp_cobject*owner = objects_[slot].peek<vvp_cobject>();
                        if (!owner) {
                              error_(out, "null/non-class state foreach collection owner");
                              return true;
                        }
                        const class_type*type = owner->get_defn();
                        if (member >= type->property_count()
                            || type->property_array_size(member) != 1) return false;
                        const string&base_type = type->property_base_type(member);
                        if (base_type.empty() || (base_type[0] != 'Q' && base_type[0] != 'D'))
                              return false;
                        owner->get_object(member, queues_[slot], 0);
                  }
                  if (member == UINT_MAX - 1) {
                        vvp_assoc_base*assoc = queues_[slot].peek<vvp_assoc_base>();
                        if (!assoc) {
                              error_(out, "state foreach object is not an associative array");
                              return true;
                        }
                        constant_(out, 1);
                        vvp_vector4_t key;
                        for (bool ok = assoc->first_key(key); ok;
                             ok = assoc->next_key(key)) {
                              uint64_t bits = 0;
                              if (!key.size() || key.size() > 64
                                  || !vec4_to_uint64_(key, bits)) {
                                    error_(out, "unsupported associative foreach key");
                                    return true;
                              }
                              string instance = subst_loop_token(body, bits,
                                                                  key.size(), false);
                              IRParser expanded(instance);
                              state_foreach_value_t item;
                              if (!expression(expanded, item) || !expanded.at_end())
                                    return false;
                              if (!item.error.empty()) { out = item; return true; }
                              out.text = "(and " + out.text + " " + item.text + ")";
                              out.ground = out.ground && item.ground;
                        }
                        return true;
                  }
                  vvp_darray*queue = member == UINT_MAX
                        ? direct_queue_(slot, out) : queue_(slot, out);
                  if (!out.error.empty()) return true;
                  constant_(out, 1);
                  for (size_t i = 0; queue && i < queue->get_size(); ++i) {
                        string instance = subst_loop_token(body, i);
                        IRParser expanded(instance);
                        state_foreach_value_t item;
                        if (!expression(expanded, item) || !expanded.at_end()) return false;
                        if (!item.error.empty()) { out = item; return true; }
                        out.text = "(and " + out.text + " " + item.text + ")";
                        out.ground = out.ground && item.ground;
                  }
                  return true;
            }
            if (op == "qfield") {
                  unsigned slot = 0, member = 0, width = 0; bool sign = false;
                  if (!header_(parser.read_token(), "qf:", slot, member, width, sign, true)
                      || slot >= objects_.size()) return false;
                  state_foreach_value_t index;
                  if (!expression(parser, index) || !parser.expect(')')) return false;
                  if (template_depth_) { out.text = "L"; return true; }
                  uint64_t offset = 0;
                  bool negative = false;
                  if (!number_(index, offset, &negative)) {
                        error_(out, index.error.empty() ? "non-state index in state foreach" : index.error, width, sign);
                        return true;
                  }
                  vvp_darray*queue = member == UINT_MAX
                        ? direct_queue_(slot, out) : queue_(slot, out);
                  if (!out.error.empty()) return true;
                  if (negative || !queue || offset >= queue->get_size() || offset > UINT_MAX) {
                        error_(out, "out-of-bounds state foreach index", width, sign);
                        return true;
                  }
                  if (member == UINT_MAX) {
                        vvp_vector4_t word;
                        queue->get_word((unsigned)offset, word);
                        word_(out, word, width, sign);
                  } else {
                        vvp_object_t object;
                        queue->get_word((unsigned)offset, object);
                        field_(out, object.peek<vvp_cobject>(), member, width, sign);
                  }
                  return true;
            }
            vector<state_foreach_value_t> args;
            while (parser.peek() && parser.peek() != ')') {
                  state_foreach_value_t arg;
                  if (!expression(parser, arg)) return false;
                  args.push_back(arg);
            }
            if (!parser.expect(')')) return false;
            // Validate before calling the older, permissive solver parser.
            static const map<string, unsigned> arities = {
                  {"not",1}, {"neg",1}, {"bnot",1}, {"redand",1},
                  {"redor",1}, {"redxor",1}, {"countones",1},
                  {"onehot",1}, {"onehot0",1}, {"soft",1}, {"disable-soft",1},
                  {"add",2}, {"sub",2}, {"mul",2}, {"div",2}, {"mod",2},
                  {"pow",2}, {"lt",2}, {"le",2}, {"gt",2}, {"ge",2},
                  {"eq",2}, {"ne",2}, {"idxeq",2}, {"and",2}, {"or",2}, {"impl",2},
                  {"iff",2}, {"band",2}, {"bor",2}, {"bxor",2},
                  {"shl",2}, {"lshr",2}, {"ashr",2}, {"bit",2}, {"bit4",2},
                  {"order",2}, {"ite",3}, {"part",3}, {"cast",3}
            };
            auto arity = arities.find(op);
            bool directive = op == "order" || op == "vars" || op == "dist"
                  || op == "b" || op == "soft" || op == "disable-soft";
            if (arity != arities.end()) {
                  if (args.size() != arity->second) return false;
            } else if (op.compare(0, 6, "trunc:") == 0) {
                  unsigned unused = 0, member = 0, width = 0; bool sign = false;
                  if (args.size() != 1 || !header_("0:" + op.substr(6), "",
                      unused, member, width, sign, false)) return false;
            } else if (op == "inside" || op == "dist") {
                  if (args.size() < 2) return false;
            } else if (op == "b") {
                  if (args.size() != 2 && args.size() != 3) return false;
            } else if (op != "concat" && op != "vars") return false;
            out.text = "(" + op;
            out.ground = !directive;
            for (const auto&arg : args) {
                  out.text += " " + arg.text;
                  out.ground = out.ground && arg.ground;
                  if (out.error.empty()) out.error = arg.error;
            }
            out.text += ")";
            uint64_t bits = 0;
            if (op == "impl" || op == "and" || op == "or") {
                  if (args.size() != 2) return false;
                  if (op == "impl" && number_(args[0], bits)) {
                        if (!bits) constant_(out, 1);
                        else out = args[1];
                  } else if (op != "impl") {
                        for (const auto&arg : args)
                              if (number_(arg, bits) && ((op == "and" && !bits)
                                  || (op == "or" && bits))) {
                                    constant_(out, op == "or");
                                    break;
                              }
                  }
            } else if (op == "ite" && number_(args[0], bits)) {
                  // Preserve both typed arms: pruning changes ternary width
                  // and signedness (IEEE 1800-2017/2023 11.6.1, 11.8.2).
                  out.error = args[bits ? 1 : 2].error;
                  out.ground = args[bits ? 1 : 2].ground;
            } else if ((op == "div" || op == "mod")
                       && number_(args[1], bits) && !bits) {
                  // IEEE 1800-2017/2023 11.4.3, 18.3: zero division
                  // produces X, which cannot be used as a constraint value.
                  // Keep the expression's type for an enclosing ternary.
                  out.error = "division/remainder by zero in state constraint";
                  out.ground = false;
            }
            return true;
      }
};

static bool expand_state_foreach_(const string&ir,
      const vector<vvp_vector4_t>&slot_vals,
      const vector<vvp_object_t>&objects, vvp_cobject*receiver,
      const vector<bool>*active, string&expanded, z3_object_graph_t*graph)
{
      if (!receiver) {
            fprintf(stderr, "ERROR: state foreach constraint: null/non-class randomize receiver.\n");
            return false;
      }
      state_foreach_expander_t expander(slot_vals, objects, receiver, active, graph);
      IRParser parser(ir);
      expanded.clear();
      while (!parser.at_end()) {
            state_foreach_value_t result;
            if (!expander.expression(parser, result) || !result.error.empty()) {
                  fprintf(stderr, "ERROR: state foreach constraint: %s.\n",
                          result.error.empty() ? "malformed object/constraint metadata"
                                               : result.error.c_str());
                  return false;
            }
            if (!expanded.empty()) expanded += " ";
            expanded += result.text;
      }
      return true;
}

bool vvp_z3_expand_state_foreach(const string&ir,
      const vector<vvp_vector4_t>&slot_vals,
      const vector<vvp_object_t>&objects, vvp_cobject*receiver,
      const vector<bool>*active, string&expanded)
{
      return expand_state_foreach_(ir, slot_vals, objects, receiver, active,
                                   expanded, nullptr);
}

/* Result of one solve pass. SAT_APPLIED: a model was found and written
 * back. SAT_CURRENT: the pre-filled values already satisfy the
 * constraints. FAILED covers both proven UNSAT and UNKNOWN: neither may
 * commit tentative values or randc history (IEEE 1800-2017 18.6.1). */
enum z3_pass_status { Z3PASS_FAILED = 0, Z3PASS_SAT_APPLIED = 1,
		      Z3PASS_SAT_CURRENT = 2 };

/* One logical object-RNG stream for the complete solve. A dynamic foreach
 * requires a speculative size pass followed by the authoritative element
 * pass. Rewind replays pass-1 words from this tape without rewinding the
 * object's generator; only a pass that needs a longer prefix advances the
 * object further. Thus the two internal passes consume one external stream.
 * This local tape does not itself rewind the object after failure; the
 * enclosing randomize graph transaction journals and restores every visited
 * object's RNG as part of the campaign's atomic-call contract.
 *
 * uniform_index uses rejection against the largest multiple of `bound' in
 * [0,2^32), eliminating the low-index bias of `rng_next() % bound'. Exact
 * dist aggregate totals can exceed 2^32, so uniform_u64 combines two words
 * and uses the equivalent full-width rejection boundary. */
class z3_rng_stream_t {
    public:
      explicit z3_rng_stream_t(vvp_cobject*cobj) : cobj_(cobj) { }
	/* Scope randomization has no object to own a generator: derive the
	   stream from the caller's already-random targets instead. */
      explicit z3_rng_stream_t(uint64_t seed)
      : cobj_(nullptr), seed_(seed ? seed : UINT64_C(0x9e3779b97f4a7c15)) { }

      uint32_t next()
      {
	    if (cursor_ < words_.size())
		  return words_[cursor_++];
	    uint32_t word;
	    if (cobj_) word = cobj_->rng_next();
	    else {
		  seed_ ^= seed_ << 13;
		  seed_ ^= seed_ >> 7;
		  seed_ ^= seed_ << 17;
		  word = (uint32_t)(seed_ >> 16);
	    }
	    words_.push_back(word);
	    cursor_ += 1;
	    return word;
      }

      size_t uniform_index(size_t bound)
      {
	    assert(bound > 0 && bound <= UINT32_MAX);
	    const uint64_t span = (uint64_t)UINT32_MAX + 1;
	    const uint64_t limit = span - span % (uint64_t)bound;
	    uint32_t word;
	    do {
		  word = next();
	    } while ((uint64_t)word >= limit);
	    return (size_t)((uint64_t)word % (uint64_t)bound);
      }

      uint64_t uniform_u64(uint64_t bound)
      {
	    assert(bound > 0);
	      /* Unsigned negation wraps modulo 2^64. The resulting threshold
	       * is 2^64 mod bound, so [threshold,2^64) contains an integral
	       * number of complete residue classes. */
	    const uint64_t threshold = (uint64_t)(0 - bound) % bound;
	    uint64_t word;
	    do {
		  word = ((uint64_t)next() << 32) | (uint64_t)next();
	    } while (word < threshold);
	    return word % bound;
      }

      bool try_uniform_u64(uint64_t bound, uint64_t&selected)
      {
	    assert(bound > 0);
	    if (bound == 1) {
		  selected = 0;
		  return true;
	    }
	    const uint64_t threshold = (uint64_t)(0 - bound) % bound;
	    for (unsigned attempt = 0; attempt < 64; ++attempt) {
		  uint64_t word = (uint64_t)next() << 32;
		  word |= next();
		  if (word >= threshold) {
			selected = word % bound;
			return true;
		  }
	    }
	    return false;
      }

      void rewind() { cursor_ = 0; }

    private:
      vvp_cobject*cobj_;
      uint64_t seed_ = 0;
      vector<uint32_t> words_;
      size_t cursor_ = 0;
};

struct z3_t1_weighted_item_t {
      uint64_t weight = 0;
      vector<uint64_t> values;
};

struct z3_t1_cached_plan_t {
      bool classified = false;
      bool weighted = false;
      unsigned width = 0;
      uint64_t total_weight = 0;
      vector<uint64_t> values;
      vector<z3_t1_weighted_item_t> items;
};

struct z3_t2_component_plan_t {
      vector<unsigned> properties;
      vector<unsigned> widths;
      vector<vector<uint64_t> > tuples;
      bool guarded_zero = false;
      unsigned guard_slot = UINT_MAX;
      unsigned zero_slot = UINT_MAX;
};

struct z3_t2_cached_plan_t {
      bool classified = false;
      bool eligible = false;
      vector<z3_t2_component_plan_t> components;
};

static map<const class_type*, map<string, z3_t1_cached_plan_t>,
           std::less<const class_type*> > z3_t1_cached_plans;
static size_t z3_t1_cached_plan_count = 0;
// shortcut: cap cached class/mode plans at 1024; reclassify after mode churn.
static const size_t Z3_FAST_PATH_CACHE_LIMIT = 1024;
static map<const class_type*, map<string, z3_t2_cached_plan_t>,
           std::less<const class_type*> > z3_t2_cached_plans;
static size_t z3_t2_cached_plan_count = 0;
static const size_t Z3_T2_TUPLE_LIMIT = 64;
static const unsigned Z3_T2_PROPOSAL_LIMIT = 64;

static bool z3_t1_single_object_scope_(const vvp_z3_object_s&scope)
{
      return scope.object && scope.rng_owner == scope.object
            && scope.include_class_constraints && !scope.staged_selection
            && !scope.cyclic && scope.inherited_ir.empty()
            && scope.extra_ir.empty() && scope.slot_vals.empty()
            && scope.class_slot_vals.empty()
            && scope.planned_class_ir.empty() && scope.slot_words.empty()
            && scope.object_vals.empty();
}

static bool z3_t1_graph_eligible_(const z3_object_graph_t*graph,
                                  const class_type*defn, vvp_cobject*cobj)
{
      if (!graph) return true;
      if (!defn || !cobj || graph->objects.size() != 1
          || graph->properties.size() != 1)
            return false;
      const auto&scope = graph->objects.front();
      const auto&property = graph->properties.front();
      return z3_t1_single_object_scope_(scope) && scope.object == cobj
            && defn == cobj->get_defn() && property.object == cobj
            && property.pid == 0 && property.bindings.size() == 1
            && property.bindings.front().scope == &scope
            && property.bindings.front().pid == 0;
}

static bool z3_t1_call_key_(const class_type*defn, vvp_cobject*cobj,
                            const vector<string>&extra_ir,
                            const vector<uint64_t>&slot_vals,
                            const vector<bool>*prop_active,
                            bool include_class_constraints,
                            const vector<vvp_object_t>*object_vals,
                            const vector<vvp_vector4_t>*class_slot_vals,
                            string&key)
{
      if (!defn || !cobj || cobj->get_defn() != defn
          || !include_class_constraints || !extra_ir.empty()
          || !slot_vals.empty() || prop_active
          || (object_vals && !object_vals->empty())
          || (class_slot_vals && !class_slot_vals->empty())) return false;

      key.clear();
      key.reserve(defn->constraint_count() + defn->property_count() + 1);
      for (size_t ci = 0; ci < defn->constraint_count(); ++ci)
            key.push_back(cobj->constraint_mode(ci) ? '1' : '0');
      key.push_back('|');
      for (size_t pi = 0; pi < defn->property_count(); ++pi)
            key.push_back(cobj->rand_mode_any(pi) ? '1' : '0');
      return true;
}

static bool z3_t1_scalar_class_(const class_type*defn, vvp_cobject*cobj)
{
      if (!defn || !cobj || defn->is_struct_type() || defn->runtime_super()
          || defn->property_count() != 1 || !defn->property_is_rand(0)
          || defn->property_is_randc(0) || defn->property_is_static(0)
          || defn->property_is_void(0)
          || defn->property_declared_class_type(0)
          || !defn->property_dimensions(0).empty()
          || defn->property_array_size(0) != 1
          || defn->property_vec4_width(0) == 0
          || defn->property_vec4_width(0) > 10
          || !cobj->rand_mode_any(0)) return false;
      return true;
}

static bool z3_t1_apply_cached_(const class_type*defn, vvp_cobject*cobj,
                               const vector<string>&extra_ir,
                               const vector<uint64_t>&slot_vals,
                               const vector<bool>*prop_active,
                               bool include_class_constraints,
                               const vector<vvp_object_t>*object_vals,
                               const vector<vvp_vector4_t>*class_slot_vals)
{
      string key;
      if (!z3_t1_call_key_(defn, cobj, extra_ir, slot_vals, prop_active,
                           include_class_constraints, object_vals,
                           class_slot_vals, key)) return false;
      auto owner = z3_t1_cached_plans.find(defn);
      if (owner == z3_t1_cached_plans.end()) return false;
      auto found = owner->second.find(key);
      if (found == owner->second.end() || !found->second.classified)
            return false;
      const z3_t1_cached_plan_t&plan = found->second;
      if (plan.width == 0 || (plan.weighted
          ? plan.items.empty() || plan.total_weight == 0
          : plan.values.empty())) return false;

      vvp_vector4_t current;
      cobj->get_vec4(0, current);
      if (current.size() != plan.width || current.has_xz()) return false;

      uint64_t chosen = 0;
      if (!plan.weighted) {
            uint64_t prefill = cobj_prop_bits(cobj, 0);
            return find(plan.values.begin(), plan.values.end(), prefill)
                  != plan.values.end();
      }

      z3_rng_stream_t rng(cobj);
      {
            uint64_t ticket = rng.uniform_u64(plan.total_weight);
            const z3_t1_weighted_item_t*selected = &plan.items.back();
            for (const auto&item : plan.items) {
                  if (ticket < item.weight) {
                        selected = &item;
                        break;
                  }
                  ticket -= item.weight;
            }
            if (selected->values.empty()) return false;
            size_t index = selected->values.size() == 1
                  ? 0 : rng.uniform_index(selected->values.size());
            chosen = selected->values[index];
      }

      vvp_vector4_t value(plan.width, BIT4_0);
      for (unsigned bit = 0; bit < plan.width; ++bit)
            if ((chosen >> bit) & 1) value.set_bit(bit, BIT4_1);
      return cobj_set_prop_vec4_(cobj, 0, value);
}

static bool z3_t2_graph_eligible_(const z3_object_graph_t*graph,
                                  const class_type*defn, vvp_cobject*cobj)
{
      if (!graph) return true;
      if (!defn || !cobj || graph->objects.size() != 1
          || graph->properties.empty() || !graph->valid
          || defn->runtime_super()) return false;
      const auto&scope = graph->objects.front();
      if (!z3_t1_single_object_scope_(scope) || scope.object != cobj
          || defn != cobj->get_defn()) return false;
      for (const auto&property : graph->properties)
            if (property.object != cobj || property.pid >= defn->property_count()
                || property.bindings.size() != 1
                || property.bindings.front().scope != &scope
                || property.bindings.front().pid != property.pid)
                  return false;
      return true;
}

static bool z3_t2_apply_cached_(const class_type*defn, vvp_cobject*cobj,
                               const vector<string>&extra_ir,
                               const vector<uint64_t>&slot_vals,
                               const vector<bool>*prop_active,
                               bool include_class_constraints,
                               const vector<vvp_object_t>*object_vals,
                               const vector<vvp_vector4_t>*class_slot_vals,
                               const z3_object_graph_t*graph,
                               z3_rng_stream_t&rng)
{
      string key;
      if (!defn || defn->runtime_super()
          || !z3_t2_graph_eligible_(graph, defn, cobj)
          || !z3_t1_call_key_(defn, cobj, extra_ir, slot_vals, prop_active,
                              include_class_constraints, object_vals,
                              class_slot_vals, key)) return false;
      auto owner = z3_t2_cached_plans.find(defn);
      if (owner == z3_t2_cached_plans.end()) return false;
      auto found = owner->second.find(key);
      if (found == owner->second.end() || !found->second.classified
          || !found->second.eligible || found->second.components.empty())
            return false;

      vector<pair<unsigned, vvp_vector4_t> > chosen_values;
      for (const auto&component : found->second.components) {
            bool found_tuple = false;
            vector<uint64_t> candidate;
            candidate.reserve(component.widths.size());
            for (unsigned attempt = 0; attempt < Z3_T2_PROPOSAL_LIMIT;
                 ++attempt) {
                  candidate.clear();
                  for (unsigned width : component.widths) {
                        uint64_t value = width == 64
                              ? ((uint64_t)rng.next() << 32) | rng.next()
                              : rng.uniform_u64(UINT64_C(1) << width);
                        candidate.push_back(value);
                  }
                  bool legal = false;
                  if (component.guarded_zero) {
                        legal = component.guard_slot < candidate.size()
                              && component.zero_slot < candidate.size()
                              && (candidate[component.guard_slot] == 0
                                  || candidate[component.zero_slot] == 0);
                  } else {
                        legal = find(component.tuples.begin(),
                              component.tuples.end(), candidate)
                              != component.tuples.end();
                  }
                  if (legal) {
                        for (size_t i = 0; i < candidate.size(); ++i) {
                              vvp_vector4_t value(component.widths[i], BIT4_0);
                              for (unsigned bit = 0; bit < component.widths[i];
                                   ++bit)
                                    if ((candidate[i] >> bit) & 1)
                                          value.set_bit(bit, BIT4_1);
                              chosen_values.emplace_back(component.properties[i],
                                                         std::move(value));
                        }
                        found_tuple = true;
                        break;
                  }
            }
            if (!found_tuple) {
                  rng.rewind();
                  return false;
            }
      }

      vector<pair<unsigned, vvp_vector4_t> > old_values;
      old_values.reserve(chosen_values.size());
      for (const auto&selected : chosen_values) {
            vvp_vector4_t current;
            cobj->get_vec4(selected.first, current);
            if (current.size() != selected.second.size()) {
                  rng.rewind();
                  return false;
            }
            old_values.emplace_back(selected.first, std::move(current));
      }
      size_t applied = 0;
      for (; applied < chosen_values.size(); ++applied)
            if (!cobj_set_prop_vec4_(cobj, chosen_values[applied].first,
                                     chosen_values[applied].second)) break;
      if (applied != chosen_values.size()) {
            while (applied > 0) {
                  --applied;
                  cobj_set_prop_vec4_(cobj, old_values[applied].first,
                                      old_values[applied].second);
            }
            rng.rewind();
            return false;
      }
      return true;
}

static bool z3_real_interval_endpoints_(const constraint_real_bounds_t&bounds,
				       double&lower, double&upper)
{
      lower = bounds.lower;
      upper = bounds.upper;
      if (bounds.lower_open)
	    lower = nextafter(lower, numeric_limits<double>::infinity());
      if (bounds.upper_open)
	    upper = nextafter(upper, -numeric_limits<double>::infinity());
      return isfinite(lower) && isfinite(upper) && lower <= upper;
}

static double z3_draw_real_interval_(double lower, double upper,
				    z3_rng_stream_t&rng)
{
      if (lower == upper) return lower;
      uint64_t sample = ((uint64_t)rng.next() << 21)
	    | (uint64_t)(rng.next() & 0x1fffff);
      double fraction = (double)sample / 9007199254740992.0;
      double candidate = signbit(lower) != signbit(upper)
	    ? lower * (1.0 - fraction) + upper * fraction
	    : lower + (upper - lower) * fraction;
      if (candidate < lower) candidate = lower;
      if (candidate > upper) candidate = upper;
      return candidate;
}

static bool z3_sample_shortreal_candidate_(Z3_context ctx, Z3_solver solver,
					  Z3_ast variable,
					  const constraint_real_bounds_t&bounds,
					  z3_rng_stream_t&rng, uint64_t&bits)
{
      const double fmax = (double)numeric_limits<float>::max();
      double lower = bounds.has_lower ? bounds.lower : -fmax;
      double upper = bounds.has_upper ? bounds.upper : fmax;
      if (lower < -fmax) lower = -fmax;
      if (upper > fmax) upper = fmax;
      if (!isfinite(lower) || !isfinite(upper) || lower > upper)
	    return false;
      float first = (float)lower;
      while ((double)first < lower
	     || (bounds.has_lower && bounds.lower_open
		 && (double)first <= lower)) {
	    first = nextafterf(first, numeric_limits<float>::infinity());
	    if (!isfinite(first)) return false;
      }
      float last = (float)upper;
      while ((double)last > upper
	     || (bounds.has_upper && bounds.upper_open
		 && (double)last >= upper)) {
	    last = nextafterf(last, -numeric_limits<float>::infinity());
	    if (!isfinite(last)) return false;
      }
      if ((double)first > (double)last) return false;
      if (Z3_solver_check(ctx, solver) != Z3_L_TRUE) return false;
      auto feasible_pin = [&](double promoted) {
	    uint64_t candidate_bits = z3_real_bits_(promoted);
	    Z3_ast value = Z3_mk_unsigned_int64(
		  ctx, candidate_bits, Z3_get_sort(ctx, variable));
	    Z3_solver_push(ctx, solver);
	    Z3_solver_assert(ctx, solver, Z3_mk_eq(ctx, variable, value));
	    Z3_lbool feasible = Z3_solver_check(ctx, solver);
	    Z3_solver_pop(ctx, solver, 1);
	    if (feasible == Z3_L_TRUE) {
		  bits = candidate_bits;
		  return true;
	    }
	    return false;
      };
      if (first == last) return feasible_pin((double)first);
	/* Weight each binary32 value by its adjacent-float midpoint cell
	   clipped to the original interval. Sampling the numeric interval
	   and rounding to binary32 gives those exact cell proportions. */
      double clip_lo = max(lower, (double)first);
      double clip_hi = min(upper, (double)last);
      if (!isfinite(clip_lo) || !isfinite(clip_hi) || clip_lo > clip_hi)
	    return false;
      for (unsigned attempt = 0; attempt < 65536; ++attempt) {
	    double candidate = z3_draw_real_interval_(clip_lo, clip_hi, rng);
	    float rounded = (float)candidate;
	    if (!isfinite(rounded) || rounded < first) rounded = first;
	    if (rounded > last) rounded = last;
	    if (feasible_pin((double)rounded)) return true;
      }
      return false;
}

static bool z3_sample_real_candidate_(Z3_context ctx, Z3_solver solver,
				      Z3_ast variable,
				      const constraint_real_bounds_t&bounds,
				      z3_rng_stream_t&rng, uint64_t&bits,
				      bool shortreal = false)
{
      if (shortreal)
	    return z3_sample_shortreal_candidate_(ctx, solver, variable,
						  bounds, rng, bits);
      double lower = bounds.has_lower ? bounds.lower
		    : -numeric_limits<double>::max();
      double upper = bounds.has_upper ? bounds.upper
		    : numeric_limits<double>::max();
      if (bounds.has_lower && bounds.lower_open)
	    lower = nextafter(lower, numeric_limits<double>::infinity());
      if (bounds.has_upper && bounds.upper_open)
	    upper = nextafter(upper, -numeric_limits<double>::infinity());
      if (!isfinite(lower) || !isfinite(upper) || lower > upper)
	    return false;
      if (Z3_solver_check(ctx, solver) != Z3_L_TRUE) return false;

      /* A half-open or unbounded real constraint has no finite uniform
	 distribution; sample its finite range, then use a feasible solver
	 model when rejection would be impractical (for example `b > a`). */
      const bool bounded = bounds.has_lower && bounds.has_upper;
      const unsigned max_attempts = bounded ? 65536 : 32;
      for (unsigned attempt = 0; attempt < max_attempts; ++attempt) {
	    double candidate = z3_draw_real_interval_(lower, upper, rng);
	    if (!isfinite(candidate)) continue;
	    uint64_t candidate_bits = z3_real_bits_(candidate);
	    Z3_ast value = Z3_mk_unsigned_int64(
		  ctx, candidate_bits, Z3_get_sort(ctx, variable));
	    Z3_solver_push(ctx, solver);
	    Z3_solver_assert(ctx, solver, Z3_mk_eq(ctx, variable, value));
	    Z3_lbool feasible = Z3_solver_check(ctx, solver);
	    Z3_solver_pop(ctx, solver, 1);
	    if (feasible == Z3_L_TRUE) {
		  bits = candidate_bits;
		  return true;
	    }
	    if (feasible == Z3_L_UNDEF) return false;
      }
      if (bounded) return false;
      if (Z3_solver_check(ctx, solver) != Z3_L_TRUE) return false;

      Z3_model model = Z3_solver_get_model(ctx, solver);
      if (!model) return false;
      Z3_model_inc_ref(ctx, model);
      Z3_ast value = nullptr;
      bool ok = Z3_model_eval(ctx, model, variable, true, &value) && value;
      if (ok) value = Z3_simplify(ctx, value);
      uint64_t model_bits = 0;
      if (ok && z3_ground_uint64(ctx, value, model_bits)) {
	    double candidate = 0.0;
	    memcpy(&candidate, &model_bits, sizeof candidate);
	    if (isfinite(candidate))
		  bits = model_bits;
	    else
		  ok = false;
      } else {
	    ok = false;
      }
      Z3_model_dec_ref(ctx, model);
      return ok;
}

/* One solve pass. dyn_sizes null: dynamic-foreach templates are
 * collected (returned via dyn_out) and contribute `true`; sizes are
 * free subject to their constraints. dyn_sizes set: templates expand
 * to the given element counts and every size variable is pinned to
 * the array's current (pass-1-written) size, implementing the
 * IEEE 1800-2017 18.5.8.2 size-before-iterative-constraints order. */
/*
 * Is property `pid` a RANDOM variable for this randomize() call, or a
 * STATE variable (IEEE 1800-2017 18.3)? `sel`, when non-null, is the
 * explicit set from randomize(a, b) / randomize(null) (18.11) and
 * overrides the declaration entirely — 18.11 makes a listed variable
 * random even if it was not declared `rand`. With no explicit set the
 * answer is the declaration, gated by rand_mode() (18.8).
 */
static bool rand_active_(const class_type* defn, vvp_cobject* cobj,
			 const std::vector<bool>* sel, unsigned pid)
{
      if (sel) return pid < sel->size() ? (*sel)[pid] : false;
      if (!defn->property_is_rand(pid)) return false;
      // For an unpacked struct, rand_mode on the aggregate sets each
      // member's mode. A later member call can re-enable one member while
      // the aggregate's saved mode remains off, so its effective activity
      // is the activity of its randomized members.
      const std::string&bt = defn->property_base_type(pid);
      if (cobj && bt.compare(0, 3, "oc:") == 0
          && defn->property_array_size(pid) <= 1) {
	    vvp_cobject*aggregate = cobj_struct_prop(cobj, pid);
	    if (aggregate && aggregate->get_defn()->is_struct_type()
		&& !aggregate->get_defn()->is_union_type()) {
		  const class_type*members = aggregate->get_defn();
		  for (unsigned member = 0; member < members->property_count(); ++member)
			if (members->property_is_rand(member)
			    && aggregate->rand_mode_any(member)) return true;
		  return false;
	    }
      }
      return cobj ? cobj->rand_mode_any(pid) : true;
}

static bool rand_elem_active_(const class_type* defn, vvp_cobject* cobj,
			      const std::vector<bool>* sel, unsigned pid,
			      unsigned elem)
{
      if (sel) return pid < sel->size() ? (*sel)[pid] : false;
      if (!defn->property_is_rand(pid)) return false;
      if (!cobj) return true;
      const std::string&bt = defn->property_base_type(pid);
      if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q' || bt[0] == 'M'))
	    return cobj->rand_mode_for_randomization(pid, elem);
      if (defn->property_array_size(pid) <= 1)
	    return cobj->rand_mode(pid);
      return cobj->rand_mode(pid, elem);
}

static bool rand_member_active_(const class_type*defn, vvp_cobject*cobj,
				const std::vector<bool>*sel,
				unsigned outer, unsigned member)
{
      if (!rand_active_(defn, cobj, sel, outer)) return false;
      vvp_cobject*owner = cobj_struct_prop(cobj, outer);
      if (!owner) return false;
      const class_type*member_defn = owner->get_defn();
      if (member >= member_defn->property_count()
	  || !member_defn->property_is_rand(member))
	    return false;
      return owner->rand_mode_for_randomization(member, 0);
}

static bool rand_member_elem_active_(const class_type*defn,
		vvp_cobject*cobj, const std::vector<bool>*sel,
		unsigned outer, unsigned member, unsigned elem)
{
      if (!rand_active_(defn, cobj, sel, outer)) return false;
      vvp_cobject*owner = cobj_struct_prop(cobj, outer);
      return owner && rand_elem_active_(owner->get_defn(), owner, nullptr,
				       member, elem);
}

bool z3_object_graph_t::active(unsigned idx) const
{
      for (const auto&binding : properties.at(idx).bindings)
            if (rand_active_(binding.scope->object->get_defn(),
                  binding.scope->object, binding.scope->selection(), binding.pid)
                && (!binding.scope->staged_selection
                    || any_of(binding.scope->staged_active.begin(),
                              binding.scope->staged_active.end(),
                              [&](const vvp_z3_ref_s&ref) {
                                    return ref.kind == vvp_z3_ref_s::PROP
                                          && ref.property == binding.pid;
                              })))
                  return true;
      return false;
}

void z3_object_graph_t::select_storage_owners()
{
      for (auto&property : properties)
            for (const auto&binding : property.bindings)
                  if (rand_active_(binding.scope->object->get_defn(),
                        binding.scope->object, binding.scope->selection(), binding.pid)) {
                        property.object = binding.scope->object;
                        property.pid = binding.pid;
                        property.rng_owner = binding.scope->rng_owner;
                        break;
                  }
}

bool z3_object_graph_t::element_active(unsigned idx, unsigned elem) const
{
      for (const auto&binding : properties.at(idx).bindings)
            if (rand_elem_active_(binding.scope->object->get_defn(),
                  binding.scope->object, binding.scope->selection(), binding.pid, elem)
                && (!binding.scope->staged_selection
                    || any_of(binding.scope->staged_active.begin(),
                              binding.scope->staged_active.end(),
                              [&](const vvp_z3_ref_s&ref) {
                                    return ref.kind == vvp_z3_ref_s::ELEM
                                          && ref.property == binding.pid
                                          && ref.leaf == elem;
                              })))
                  return true;
      return false;
}

bool z3_object_graph_t::member_active(unsigned idx, unsigned member) const
{
      for (const auto&binding : properties.at(idx).bindings)
            if (rand_member_active_(binding.scope->object->get_defn(),
                  binding.scope->object, binding.scope->selection(),
                  binding.pid, member)
                && (!binding.scope->staged_selection
                    || any_of(binding.scope->staged_active.begin(),
                              binding.scope->staged_active.end(),
                              [&](const vvp_z3_ref_s&ref) {
                                    return ref.kind == vvp_z3_ref_s::MEMBER
                                          && ref.property == binding.pid
                                          && ref.leaf == member;
                              })))
                  return true;
      return false;
}

bool z3_object_graph_t::size_active(unsigned idx, unsigned leaf) const
{
      for (const auto&binding : properties.at(idx).bindings)
            if ((binding.scope->object->get_defn()
                    ->property_dimensions(binding.pid).empty()
                  ? rand_active_(binding.scope->object->get_defn(),
                        binding.scope->object, binding.scope->selection(),
                        binding.pid)
                  : rand_elem_active_(binding.scope->object->get_defn(),
                        binding.scope->object, binding.scope->selection(),
                        binding.pid, leaf))
                && (!binding.scope->staged_selection
                    || any_of(binding.scope->staged_active.begin(),
                              binding.scope->staged_active.end(),
                              [&](const vvp_z3_ref_s&ref) {
                                    return ref.kind == vvp_z3_ref_s::SIZE
                                          && ref.property == binding.pid
                                          && ref.leaf == leaf;
                              })))
                  return true;
      return false;
}

static bool rand_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned idx)
{
      return builder.graph ? builder.graph->active(idx)
            : rand_active_(builder.defn, builder.cobj, selection, idx);
}

static bool rand_scalar_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned idx)
{
      if (builder.graph) {
            const string&type = builder.type(idx)->property_base_type(builder.local_index(idx));
            // A rand handle selects its object; its address/non-nullness is
            // state, not a random bit (IEEE 1800-2017/2023 18.4).
            if (type == "o" || type.compare(0, 3, "oc:") == 0
                || (!type.empty() && (type[0] == 'D' || type[0] == 'Q' || type[0] == 'M')))
                  return false;
      }
      return rand_active_(builder, selection, idx);
}

static bool rand_elem_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned idx, unsigned elem)
{
      return builder.graph ? builder.graph->element_active(idx, elem)
            : rand_elem_active_(builder.defn, builder.cobj, selection, idx, elem);
}

static bool rand_size_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned idx, unsigned leaf)
{
      if (builder.graph) return builder.graph->size_active(idx, leaf);
      return builder.defn && !builder.defn->property_dimensions(idx).empty()
            ? rand_elem_active_(builder.defn, builder.cobj, selection,
                                idx, leaf)
            : rand_active_(builder.defn, builder.cobj, selection, idx);
}

static bool rand_nested_elem_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned idx, unsigned leaf, unsigned elem)
{
	// A fixed-array leaf that is a queue has two independently selectable
	// rand_mode levels. The queue's element state already reflects calls on
	// the containing word (which set every element) and subsequent overrides
	// on individual queue elements. Do not gate such an override a second
	// time through the containing word's mode.
	const class_type*type = builder.type(idx);
	unsigned pid = builder.local_index(idx);
	if (type && pid < type->property_count()
	    && !type->property_dimensions(pid).empty()) {
	      const std::string&bt = type->property_base_type(pid);
	      if (!bt.empty() && bt[0] == 'Q') {
		if (selection && idx < selection->size() && (*selection)[idx])
		      return true;
		if (!type->property_is_rand(pid)) return false;
		vvp_object_t object;
		get_leaf_object_(builder.object(idx), builder.local_index(idx),
				 leaf, object);
		vvp_darray*array = object.peek<vvp_darray>();
		if (!array) return true; // The size pass may create this queue.
		return elem < array->get_size() ? array->rand_mode(elem)
		      : array->rand_mode_default();
	      }
	}
      if (!rand_size_active_(builder, selection, idx, leaf)) return false;
      if (leaf > 0
	  && builder.type(idx)->property_is_dyn2(builder.local_index(idx))
	  && !rand_elem_active_(builder, selection, idx, leaf - 1))
	    return false;
      if (builder.graph) {
            for (const auto&binding : builder.graph->properties.at(idx).bindings) {
                  const vector<bool>*selected = binding.scope->selection();
                  if (selected && binding.pid < selected->size()
                      && (*selected)[binding.pid]) return true;
            }
      } else if (selection && idx < selection->size() && (*selection)[idx])
            return true;
      vvp_object_t object;
      get_leaf_object_(builder.object(idx), builder.local_index(idx), leaf, object);
      vvp_darray*array = object.peek<vvp_darray>();
      if (!array) return true; // The size pass may create this queue.
      return elem < array->get_size() ? array->rand_mode(elem)
                                      : array->rand_mode_default();
}

static bool rand_elem_var_active_(const Z3Builder&builder,
      const vector<bool>*selection, const Z3Builder::ElemVar&ev)
{
      return ev.nested
            ? rand_nested_elem_active_(builder, selection,
                                       ev.idx, ev.leaf, ev.elem)
            : rand_elem_active_(builder, selection, ev.idx, ev.elem);
}

static bool rand_member_active_(const Z3Builder&builder,
      const vector<bool>*selection, unsigned outer, unsigned member)
{
      if (!builder.graph)
            return rand_member_active_(builder.defn, builder.cobj,
                                       selection, outer, member);
      if (!builder.graph->member_active(outer, member)) return false;
      vvp_cobject*owner = cobj_struct_prop(builder.object(outer),
                                          builder.local_index(outer));
      return owner != nullptr;
}

static bool rand_member_elem_active_(const Z3Builder&builder,
		const vector<bool>*selection, unsigned outer,
		unsigned member, unsigned elem)
{
      if (builder.graph) {
	    vvp_cobject*owner = cobj_struct_prop(builder.object(outer),
					  builder.local_index(outer));
	    if (!owner) return false;
	    unsigned idx = builder.graph->intern(owner, member);
	    return builder.graph->element_active(idx, elem);
      }
      return rand_member_elem_active_(builder.defn, builder.cobj, selection,
				      outer, member, elem);
}

/* IEEE 1800-2017 18.5.13 / 1800-2023 18.5.12: classify from source
 * references before simplifying. x==x or x**0 is still RANDOM when x is
 * active; ordinary state variables, including disabled rand fields, can
 * decide a guard before the solver pins them. Logical sifting is performed
 * recursively by build_z3_expr and takes precedence over this leaf check. */
static Z3_lbool state_guard_truth_(Z3Builder&b, Z3_ast value,
                                  const set<Z3Builder::VarRef>&refs)
{
      bool random = false;
      set<Z3Builder::VarRef> state_refs;
      for (const auto&ref : refs) {
            if (!b.defn) return Z3_L_UNDEF; // scope randomize arguments
            bool active = ref.kind == Z3Builder::VarRef::PROP
                  ? rand_scalar_active_(b, b.prop_active, ref.idx)
                  : ref.kind == Z3Builder::VarRef::MEMBER
                    ? rand_member_active_(b, b.prop_active, ref.idx, ref.leaf)
                    : ref.kind == Z3Builder::VarRef::MEMBER_ELEM
                      ? rand_member_elem_active_(b, b.prop_active, ref.idx,
						ref.leaf, ref.subleaf)
                    : ref.kind == Z3Builder::VarRef::ELEM
                      ? rand_elem_active_(b, b.prop_active, ref.idx, ref.leaf)
                      : ref.kind == Z3Builder::VarRef::NESTED_ELEM
                        ? rand_nested_elem_active_(b, b.prop_active, ref.idx,
                                                   ref.leaf, ref.subleaf)
                      : !(b.dyn_sizes && b.dyn_sizes->count(make_pair(ref.idx, ref.leaf)))
                        && rand_size_active_(b, b.prop_active, ref.idx,
					      ref.leaf);
            if (active) random = true;
            else state_refs.insert(ref);
      }
      vector<Z3_ast> from, to;
      for (const auto&alias : b.constant_aliases) {
            from.push_back(alias.first);
            to.push_back(alias.second);
      }
      auto bits = [&](Z3_ast var, uint64_t number) {
            from.push_back(var);
            to.push_back(Z3_mk_unsigned_int64(b.ctx, number, Z3_get_sort(b.ctx, var)));
      };
      auto word = [&](Z3_ast var, const vvp_vector4_t&data) {
            Z3_ast value;
            if (!vec4_to_bv_const_(b.ctx, data,
                        Z3_get_bv_sort_size(b.ctx, Z3_get_sort(b.ctx, var)),
                        value)) {
                  b.state_errors.push_back("X/Z value in constraint guard (IEEE 1800-2017/2023 18.3)");
                  return false;
            }
            from.push_back(var);
            to.push_back(value);
            return true;
      };
      for (const auto&ref : state_refs) {
            if (ref.kind == Z3Builder::VarRef::PROP) {
                  for (const auto&var : b.prop_vars) if (var.idx == ref.idx) {
                        vvp_vector4_t data;
                        b.object(var.idx)->get_vec4(b.local_index(var.idx), data);
                        if (!word(var.var, data)) return Z3_L_UNDEF;
                  }
            } else if (ref.kind == Z3Builder::VarRef::MEMBER) {
                  for (const auto&var : b.member_vars)
                        if (var.outer == ref.idx && var.member == ref.leaf) {
                              vvp_cobject*owner = cobj_struct_prop(b.object(var.outer), b.local_index(var.outer));
                              vvp_vector4_t data;
                              if (owner) owner->get_vec4(var.member, data);
                              if (!word(var.var, data)) return Z3_L_UNDEF;
                        }
            } else if (ref.kind == Z3Builder::VarRef::ELEM) {
                  for (const auto&var : b.elem_vars)
                        if (!var.nested && var.idx == ref.idx
		      && var.elem == ref.leaf) {
                              vvp_cobject*owner = b.object(var.idx);
                              unsigned pid = b.local_index(var.idx);
                              vvp_vector4_t data;
                              const string&type = owner->get_defn()->property_base_type(pid);
                              if (!type.empty() && (type[0] == 'D' || type[0] == 'Q')) {
                                    vvp_object_t collection;
                                    owner->get_object(pid, collection, 0);
                                    vvp_darray*array = collection.peek<vvp_darray>();
                                    if (array && var.elem < array->get_size()) array->get_word(var.elem, data);
                              } else if (!type.empty() && type[0] == 'M') {
                                    // ELEM identifies the same occupied entry
                                    // used by cobj_elem_bits, retaining X/Z for
                                    // IEEE 1800-2017/2023 18.3 validation.
                                    vvp_object_t collection;
                                    owner->get_object(pid, collection, 0);
                                    if (vvp_assoc_base*array = collection.peek<vvp_assoc_base>()) {
                                          string key, text;
                                          double real = 0;
                                          int kind = -1;
                                          if (!array->peek_entry(var.elem, key, data, real, text, kind)
                                              || kind != 0) data = vvp_vector4_t();
                                    }
                              } else if (!type.empty() && type[0] != 'M'
                                  && var.elem < owner->get_defn()->property_array_size(pid))
                                    owner->get_vec4(pid, data, var.elem);
                              if (!word(var.var, data)) return Z3_L_UNDEF;
                        }
            } else if (ref.kind == Z3Builder::VarRef::NESTED_ELEM) {
                  for (const auto&var : b.elem_vars)
                        if (var.nested && var.idx == ref.idx
                            && var.leaf == ref.leaf
                            && var.elem == ref.subleaf) {
                              vvp_vector4_t data;
                              if (!cobj_elem_vec4_(b.object(var.idx),
                                    b.local_index(var.idx), var.elem, data,
                                    var.leaf) || !word(var.var, data))
                                    return Z3_L_UNDEF;
                        }
            } else if (ref.kind == Z3Builder::VarRef::MEMBER_ELEM) {
                  for (const auto&var : b.member_elem_vars)
                        if (var.outer == ref.idx && var.member == ref.leaf
                            && var.elem == ref.subleaf) {
                              vvp_vector4_t data;
                              cobj_member_elem_vec4_(b.object(var.outer),
                                    b.local_index(var.outer), var.member,
                                    var.elem, data);
                              if (!word(var.var, data)) return Z3_L_UNDEF;
                        }
            } else {
                  for (const auto&var : b.size_vars)
			if (var.idx == ref.idx && var.leaf == ref.leaf)
                              bits(var.var, cobj_darray_size(b.object(var.idx),
				    b.local_index(var.idx), var.leaf));
            }
      }
      for (const auto&var : b.qelem_vars)
            bits(var.var, cobj_qelem_member_bits(b.cobj, var.qprop, var.elem, var.member));
      if (random) return Z3_L_UNDEF;
      value = constraint_value_to_bool_(b, value);
      if (!from.empty()) value = Z3_substitute(b.ctx, value, from.size(), from.data(), to.data());
      return Z3_get_bool_value(b.ctx, Z3_simplify(b.ctx, value));
}

/* ---------------------------------------------------------------
 * RANDOM-DIST fixes #1/#2/#4: exact-uniform / exact-weighted sampling
 * for the overwhelmingly common case -- a single scalar rand property
 * whose feasible set is small enough to enumerate outright.
 *
 * Why: `Z3_optimize_minimize(bvxor(prop, random_target))` (still used
 * below as the fallback for anything NOT handled here) only samples
 * uniformly when the feasible set is closed under XOR with a uniform
 * random target -- true for a full power-of-two range, false for an
 * arbitrary subset, where it instead produces a fixed "nearest in
 * Hamming distance" sink value: `x inside {[0:2]}` on a 2-bit x came
 * back close to 25/25/50 (never uniform 33/33/33), and `x inside
 * {[0:99]}' on a 7-bit x made the top of the range (96-99) up to 7x
 * hot. Enumerating the actual feasible set and choosing an index
 * uniformly at random is exact for any shape of constraint, as long as
 * the set is cheap to enumerate.
 *
 * Bound: ENUM_DOMAIN_CAP caps the property's OWN declared width (2^w),
 * not some run-time count of a big multi-variable search -- so the
 * cost is at most ENUM_DOMAIN_CAP+1 trivial bitvector SAT checks, and
 * only for a property that reaches this code at all (an unconstrained
 * property never enters the Z3 path in the first place, and a
 * constraint the pre-filled random value already satisfies takes the
 * existing fast path above and never reaches here either). Widths
 * whose full domain exceeds the cap keep the old bvxor approximation,
 * documented as such at the point of use below.
 */
static const uint64_t ENUM_DOMAIN_CAP = 1024;
static const unsigned LARGE_JOINT_REJECTION_ATTEMPTS = 4096;

/* Collect every value of VAR in [0, HI] that keeps BASE satisfiable, in
 * ascending order. A satisfiable range query yields one feasible value from
 * its model and splits the range around it; an unsatisfiable one prunes the
 * whole range. About 2F+1 checks for F feasible values, and BASE's
 * assertions never grow, unlike blocking each model value (whose model
 * construction cost grows with every blocked value). Returns false, with OUT
 * cleared, when a query is indeterminate or more than CAP values exist. */
static bool z3_walk_feasible_(Z3_context ctx, Z3_solver base, Z3_ast var,
                              unsigned width, uint64_t hi, size_t cap,
                              vector<uint64_t>& out)
{
      out.clear();
      Z3_sort sort = Z3_mk_bv_sort(ctx, width);
      auto fail = [&]() { out.clear(); return false; };
      auto probe = [&](uint64_t bits) -> Z3_lbool {
	    Z3_ast eq = Z3_mk_eq(ctx, var, Z3_mk_unsigned_int64(ctx, bits, sort));
	    Z3_lbool r = Z3_solver_check_assumptions(ctx, base, 1, &eq);
	    if (r == Z3_L_TRUE) out.push_back(bits);
	    return r;
      };
      vector<pair<uint64_t, uint64_t> > pending(1, make_pair((uint64_t)0, hi));
      while (!pending.empty()) {
	    uint64_t lo = pending.back().first, top = pending.back().second;
	    pending.pop_back();
	    if (out.size() > cap) return fail();
	    if (top - lo >= 4) {
		  Z3_ast range[2] = {
			Z3_mk_bvuge(ctx, var, Z3_mk_unsigned_int64(ctx, lo, sort)),
			Z3_mk_bvule(ctx, var, Z3_mk_unsigned_int64(ctx, top, sort))};
		  Z3_lbool r = Z3_solver_check_assumptions(ctx, base, 2, range);
		  if (r == Z3_L_FALSE) continue;
		  if (r != Z3_L_TRUE) return fail();
		  Z3_model model = Z3_solver_get_model(ctx, base);
		  Z3_model_inc_ref(ctx, model);
		  uint64_t hit = 0;
		  bool have = z3_eval_uint64(ctx, model, var, hit);
		  Z3_model_dec_ref(ctx, model);
		  if (have && hit >= lo && hit <= top) {
			out.push_back(hit);
			if (hit > lo) pending.push_back(make_pair(lo, hit - 1));
			if (hit < top) pending.push_back(make_pair(hit + 1, top));
			continue;
		  }
		    // No usable model value: probe a small range value by value.
		  if (top - lo >= ENUM_DOMAIN_CAP) return fail();
	    }
	    for (uint64_t bits = lo; ; ++bits) {
		  if (probe(bits) == Z3_L_UNDEF) return fail();
		  if (bits == top) break;
	    }
      }
      if (out.size() > cap) return fail();
      std::sort(out.begin(), out.end());
      return true;
}

/* Enumerate every value `var` (a WIDTH-bit bitvector constant) can take
 * while `base` remains satisfiable. `base` already carries every hard
 * constraint/pin relevant to this solve.
 *
 * Do NOT enumerate by repeatedly asking Z3 for a complete model and then
 * blocking the value it chose. A dense 10-bit field needs 1024 models that
 * way, and constructing each model materializes values for every other free
 * variable too. OpenTitan's adc_ctrl_filter_cfg has two such fields and 16
 * instances; model construction alone consumed most of its startup time.
 *
 * Probe each candidate with a temporary equality assumption instead. This
 * has the same bounded <=ENUM_DOMAIN_CAP SAT-check count, discovers exactly
 * the same feasible set, and leaves the solver assertion stack untouched,
 * but never builds the irrelevant full models. An UNKNOWN result makes the
 * exact enumeration fail as a whole so the caller uses its documented
 * fallback rather than sampling an incomplete set. */
static bool z3_enumerate_domain(Z3_context ctx, Z3_solver base, Z3_ast var,
                                 unsigned width, vector<uint64_t>& out)
{
      out.clear();
      if (width == 0 || width > 32) return false;
      uint64_t domain = (uint64_t)1 << width;
      if (domain > ENUM_DOMAIN_CAP) return false;

      Z3_sort sort = Z3_mk_bv_sort(ctx, width);

	/* Most constrained variables have exactly one feasible value (a copy
	 * `x[i] == y[i]', an equality, a pinned field). Find one model value
	 * and ask whether any other exists: two checks and one model instead
	 * of one probe per domain value, which made an n-element copy
	 * constraint cost n * 2^width solver calls. */
      if (domain > 2) {
	    Z3_lbool first = Z3_solver_check(ctx, base);
	    if (first == Z3_L_TRUE) {
		  Z3_model model = Z3_solver_get_model(ctx, base);
		  Z3_model_inc_ref(ctx, model);
		  uint64_t only = 0;
		  bool have = z3_eval_uint64(ctx, model, var, only);
		  Z3_model_dec_ref(ctx, model);
		  if (have && only < domain) {
			Z3_ast cv = Z3_mk_unsigned_int64(ctx, only, sort);
			Z3_ast other = Z3_mk_not(ctx, Z3_mk_eq(ctx, var, cv));
			Z3_lbool more = Z3_solver_check_assumptions(ctx, base, 1, &other);
			if (more == Z3_L_FALSE) {
			      out.push_back(only);
			      return true;
			}
		  }
	    }
      }
      if (!z3_walk_feasible_(ctx, base, var, width, domain - 1,
                             ENUM_DOMAIN_CAP, out))
	    return false;
      return !out.empty();
}

/* Probe a wide property's ACTUAL feasible set up to a small cap.  Unlike
 * z3_enumerate_domain, this is useful for a 32/64-bit property constrained to
 * an equality or short interval (the normal shape of protocol transactions),
 * without attempting its enormous declared domain.  Returning false after
 * CAP+1 distinct values leaves sampling to the general fallback; returning
 * true means the solver proved the complete feasible set was exhausted. The
 * set comes back in ascending order, independent of Z3's model choices. */
static const size_t SPARSE_DOMAIN_CAP = 64;

static bool z3_enumerate_sparse_wide_domain_(Z3_context ctx, Z3_solver base,
                                             Z3_ast var, unsigned width,
                                             vector<uint64_t>& out,
                                             size_t cap = SPARSE_DOMAIN_CAP)
{
      out.clear();
      if (width == 0 || width > 64) return false;

      uint64_t top = width == 64 ? UINT64_MAX : ((uint64_t)1 << width) - 1;
      if (!z3_walk_feasible_(ctx, base, var, width, top, cap, out))
	    return false;
      return !out.empty();
}

/* Sample an exact constrained randc scalar without materializing its whole
 * feasible set. Uniform proposals are checked against the hard solver and
 * committed cycle history; a SAT query over the unseen complement resets
 * an exhausted constrained cycle atomically with the successful solve. */
static bool z3_sample_constrained_randc_(Z3_context ctx, Z3_solver base,
      Z3_ast var, unsigned width, vvp_cobject*owner, size_t pid,
      z3_rng_stream_t&rng, uint64_t&chosen, bool&reset_cycle,
      const char**error, size_t leaf = 0, bool container = false,
      size_t position = 0, size_t word = 0)
{
      // ponytail: stop exact randc rejection after 65,536 probes per solve;
      // add solver-guided counting if sparse legal sets hit this ceiling.
      static const size_t RANDC_REJECTION_PROPOSAL_CAP = 65536;
      *error = nullptr;
      reset_cycle = false;

      uint64_t period = container
	    ? (width && width <= 20 ? (uint64_t)1 << width : 0)
	    : owner->randc_period(pid, leaf);
      if (period == 0 || period > UINT32_MAX) return false;
      auto seen = [&](uint64_t value) {
	    return container
		  ? owner->randc_container_seen(pid, position, value, word)
		  : owner->randc_seen(pid, value, leaf);
      };
      Z3_lbool base_status = Z3_solver_check(ctx, base);
      if (base_status == Z3_L_FALSE) return false;
      if (base_status == Z3_L_UNDEF) {
            *error = "randc hard-constraint satisfiability was indeterminate";
            return false;
      }

      Z3_sort sort = Z3_mk_bv_sort(ctx, width);
      vector<Z3_ast> unseen;
      for (uint64_t value = 0; value < period; ++value) {
	    if (!seen(value)) continue;
            Z3_ast cv = Z3_mk_unsigned_int64(ctx, value, sort);
            unseen.push_back(Z3_mk_not(ctx, Z3_mk_eq(ctx, var, cv)));
      }
      Z3_lbool availability = unseen.empty() ? base_status
            : Z3_solver_check_assumptions(ctx, base,
                  (unsigned)unseen.size(), unseen.data());
      if (availability == Z3_L_UNDEF) {
            *error = "randc cycle-availability check was indeterminate";
            return false;
      }
      reset_cycle = availability == Z3_L_FALSE;

      for (size_t attempt = 0; attempt < RANDC_REJECTION_PROPOSAL_CAP;
           ++attempt) {
            uint64_t candidate = rng.uniform_index((size_t)period);
            bool candidate_seen = seen(candidate);
            if (!reset_cycle && candidate_seen) continue;
            Z3_ast cv = Z3_mk_unsigned_int64(ctx, candidate, sort);
            Z3_ast eq = Z3_mk_eq(ctx, var, cv);
            Z3_lbool feasible = Z3_solver_check_assumptions(
                  ctx, base, 1, &eq);
            if (feasible == Z3_L_TRUE) {
                  chosen = candidate;
                  return true;
            }
            if (feasible == Z3_L_UNDEF) {
                  *error = "randc candidate feasibility was indeterminate";
                  return false;
            }
      }
      *error = "randc exact rejection sampling exhausted its proposal budget";
      return false;
}

/* The same bounded probe for a variable wider than 64 bits, keeping each
 * feasible value as a model numeral. A wide variable is typically an enum or
 * an inside set with a handful of values; choosing uniformly among the proven
 * complete set avoids an expensive wide optimizer objective. */
// ponytail: cap blocking-model enumeration at 256; larger domains use
// full-width rejection (exact but slow when sparse); add count/unrank
// proposals if sparse domains need bounded runtime.
static const size_t WIDE_DOMAIN_CAP = 256;

static bool z3_enumerate_wide_values_(Z3_context ctx, Z3_solver base,
                                      Z3_ast var, vector<Z3_ast>& out)
{
      out.clear();
      bool exhausted = false;
      Z3_solver_push(ctx, base);
      while (out.size() <= WIDE_DOMAIN_CAP) {
	    Z3_lbool r = Z3_solver_check(ctx, base);
	    if (r == Z3_L_FALSE) {
		  exhausted = true;
		  break;
	    }
	    if (r != Z3_L_TRUE) break;
	    Z3_model m = Z3_solver_get_model(ctx, base);
	    Z3_model_inc_ref(ctx, m);
	    Z3_ast value = nullptr;
	    bool ok = Z3_model_eval(ctx, m, var, true, &value) && value
		  && Z3_is_numeral_ast(ctx, value);
	    Z3_model_dec_ref(ctx, m);
	    if (!ok) break;
	    out.push_back(value);
	    Z3_solver_assert(ctx, base, Z3_mk_not(ctx, Z3_mk_eq(ctx, var, value)));
      }
      Z3_solver_pop(ctx, base, 1);
      if (!exhausted || out.empty()) {
	    out.clear();
	    return false;
      }
      return true;
}

/* Performance note on z3_enumerate_domain above: it costs one cheap SAT
 * probe per value in the declared domain. That bounded exhaustive scan is
 * necessary when other free variables make `var == value` an existential
 * question, but it is still more round-trips than a dense single-variable
 * range needs. The function below discovers the SAME
 * feasible set as a small list of maximal intervals via binary search
 * -- O(log(domain)) Z3 calls per interval rather than one per value,
 * e.g. ~14 calls instead of ~100 for a single 100-value contiguous
 * range -- at the cost of only being valid when `var` is the ONLY free
 * variable anywhere in the hard-constraint set (see the caller's
 * eligibility check): with no other free variable to existentially
 * quantify away, "value v is infeasible" is simply the ground logical
 * negation of the same hard-constraint conjunction, which is what makes
 * a second solver holding that negation meaningful. When some other
 * rand property, array element, or array size is also still free, that
 * negation would need to be a FORALL over those other variables, not a
 * simple negated SAT query, so this fast path is skipped for that case
 * (z3_enumerate_domain above still handles it, just at its normal
 * per-value cost). */
static bool z3_enumerate_domain_single_var_fast_(Z3_context ctx,
                                                  Z3_solver base,
                                                  Z3_ast var, unsigned width,
                                                  vector<uint64_t>& out)
{
      out.clear();
      if (width == 0 || width > 32) return false;
      uint64_t domain = (uint64_t)1 << width;
      if (domain > ENUM_DOMAIN_CAP) return false;

      // `base` already carries exactly the hard-constraint conjunction we
      // need for the POSITIVE ("is there a feasible value in here")
      // queries -- reuse it directly rather than build a duplicate
      // solver. The NEGATIVE ("is there an infeasible value in here")
      // queries need the logical negation of that same conjunction, read
      // back from `base` once via Z3_solver_get_assertions (valid here
      // specifically because the eligibility check guarantees `var` is
      // the only free variable in it -- see the function comment above).
      Z3_ast_vector avec = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, avec);
      unsigned n = Z3_ast_vector_size(ctx, avec);
      Z3_ast conj;
      if (n == 0) {
	    conj = Z3_mk_true(ctx);
      } else if (n == 1) {
	    conj = Z3_ast_vector_get(ctx, avec, 0);
      } else {
	    vector<Z3_ast> parts;
	    parts.reserve(n);
	    for (unsigned i = 0 ; i < n ; i += 1)
		  parts.push_back(Z3_ast_vector_get(ctx, avec, i));
	    conj = Z3_mk_and(ctx, n, parts.data());
      }
      Z3_ast_vector_dec_ref(ctx, avec);

      Z3_solver neg = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, neg);
      Z3_solver_assert(ctx, neg, Z3_mk_not(ctx, conj));

      Z3_sort sort = Z3_mk_bv_sort(ctx, width);
      auto exists_in = [&](Z3_solver s, uint64_t lo, uint64_t hi) -> bool {
	    if (lo > hi) return false;
	    Z3_ast loc = Z3_mk_unsigned_int64(ctx, lo, sort);
	    Z3_ast hic = Z3_mk_unsigned_int64(ctx, hi, sort);
	    Z3_ast c1 = Z3_mk_bvuge(ctx, var, loc);
	    Z3_ast c2 = Z3_mk_bvule(ctx, var, hic);
	    Z3_ast both[2] = { c1, c2 };
	    Z3_ast range = Z3_mk_and(ctx, 2, both);
	    Z3_solver_push(ctx, s);
	    Z3_solver_assert(ctx, s, range);
	    Z3_lbool r = Z3_solver_check(ctx, s);
	    Z3_solver_pop(ctx, s, 1);
	    return r == Z3_L_TRUE;
      };

      uint64_t cur = 0;
      const unsigned MAX_INTERVALS = 64;
      unsigned interval_count = 0;
      bool safety_ok = true;
      while (cur < domain && interval_count < MAX_INTERVALS
	     && out.size() < domain) {
	    interval_count += 1;
	    if (!exists_in(base, cur, domain - 1)) break;

	      // Binary search: smallest m in [cur,domain-1] such that a
	      // feasible value exists in [cur,m] -- that m IS the leftmost
	      // feasible value >= cur.
	    uint64_t lo = cur, hi = domain - 1;
	    while (lo < hi) {
		  uint64_t mid = lo + (hi - lo) / 2;
		  if (exists_in(base, cur, mid)) hi = mid;
		  else lo = mid + 1;
	    }
	    uint64_t start = lo;

	      // Binary search: smallest m in [start,domain-1] such that an
	      // INFEASIBLE value exists in [start,m] -- one past the end of
	      // the maximal feasible run starting at `start`. None found
	      // means the run reaches the end of the domain.
	    uint64_t end_incl;
	    if (!exists_in(neg, start, domain - 1)) {
		  end_incl = domain - 1;
	    } else {
		  uint64_t l2 = start, h2 = domain - 1;
		  while (l2 < h2) {
			uint64_t mid = l2 + (h2 - l2) / 2;
			if (exists_in(neg, start, mid)) h2 = mid;
			else l2 = mid + 1;
		  }
		  if (l2 <= start) { safety_ok = false; break; }
		  end_incl = l2 - 1;
	    }

	    for (uint64_t v = start ; v <= end_incl && out.size() < domain
		 ; v += 1)
		  out.push_back(v);
	    cur = end_incl + 1;
      }

      Z3_solver_dec_ref(ctx, neg);
      if (!safety_ok) out.clear();
      return !out.empty();
}

static bool z3_direct_constant_(Z3_context ctx, Z3_ast value)
{
      if (!value || Z3_get_ast_kind(ctx, value) != Z3_APP_AST) return false;
      Z3_app app = Z3_to_app(ctx, value);
      return Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app))
                  == Z3_OP_UNINTERPRETED
            && Z3_get_app_num_args(ctx, app) == 0;
}

static bool z3_collect_constants_(Z3_context ctx, Z3_ast value,
                                  set<Z3_ast>&constants)
{
      vector<Z3_ast> pending(1, value);
      set<Z3_ast> visited;
      while (!pending.empty()) {
            Z3_ast node = pending.back();
            pending.pop_back();
            if (!visited.insert(node).second) continue;
            Z3_ast_kind kind = Z3_get_ast_kind(ctx, node);
            if (kind == Z3_NUMERAL_AST) continue;
            if (kind != Z3_APP_AST) return false;
            Z3_app app = Z3_to_app(ctx, node);
            unsigned count = Z3_get_app_num_args(ctx, app);
            if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app))
                  == Z3_OP_UNINTERPRETED) {
                  if (count != 0) return false;
                  constants.insert(node);
                  continue;
            }
            for (unsigned idx = 0; idx < count; ++idx)
                  pending.push_back(Z3_get_app_arg(ctx, app, idx));
      }
      return true;
}

struct z3_real_axis_t {
      constraint_real_bounds_t bounds;
      bool has_points = false;
      vector<double> points;
};

static bool z3_finite_real_constant_(Z3Builder&b, Z3_ast fp, double&number)
{
      // Use the same binary64 arithmetic as the asserted comparison.
      Z3_ast bits = Z3_simplify(b.ctx, b.resolve_constant_aliases(
	    Z3_mk_fpa_to_ieee_bv(b.ctx, fp)));
      uint64_t raw = 0;
      if (!Z3_get_numeral_uint64(b.ctx, bits, &raw)) return false;
      number = z3_bits_real_(raw);
      return isfinite(number);
}

/* Factor the fixed real leaves into independent intervals and uniqueness
 * components. Hard predicates on the tuple's own axes can filter its
 * product domain. A dependency on another sampler, including through
 * an auxiliary equality, preference or order, is unsupported. */
static bool z3_fixed_real_domains_(Z3Builder&b, Z3_optimize opt,
      map<Z3_ast, z3_real_axis_t>&domains, vector<vector<Z3_ast> >&components)
{
      Z3_context ctx = b.ctx;
      vector<Z3_ast> ordered;
      set<Z3_ast> active_reals;
      set<Z3_ast> tracked;
      for (const auto&leaf : b.real_elem_vars) {
	    tracked.insert(leaf.second);
	    ordered.push_back(leaf.second);
      }
      active_reals = tracked;
      for (const auto&pv : b.prop_vars)
	    if (pv.is_real && rand_scalar_active_(b, b.prop_active, pv.idx)) {
		  active_reals.insert(pv.var);
		  ordered.push_back(pv.var);
	    }
      for (const auto&atom : b.real_unique_atoms) {
	    set<Z3_ast> constants;
	    if (!z3_collect_constants_(ctx, atom.first, constants)) return false;
	    for (Z3_ast var : constants)
		  if (active_reals.count(var)) tracked.insert(var);
      }
      if (tracked.empty()) return true;
      auto independent = [&](Z3_ast expression) {
	    set<Z3_ast> constants;
	    return z3_collect_constants_(ctx, expression, constants)
		  && none_of(constants.begin(), constants.end(),
			[&](Z3_ast var) { return tracked.count(var); });
      };
      auto disabled = [&](const set<Z3Builder::VarRef>&refs, size_t priority) {
	    return any_of(refs.begin(), refs.end(), [&](const Z3Builder::VarRef&ref) {
		  return b.soft_ref_disabled(ref, priority);
	    });
      };
      for (const auto&soft : b.pending_soft)
	    if (!disabled(soft.refs, soft.priority) && !independent(soft.a))
		  return false;
      for (const auto&dist : b.dist_specs) {
	    if (dist.disableable && disabled(dist.disable_refs, dist.priority))
		  continue;
	    if (!independent(dist.subject)) return false;
	    for (Z3_ast guard : dist.guards)
		  if (!independent(guard)) return false;
	    for (const auto&branch : dist.fallback)
		  if (!independent(branch.a)) return false;
	    for (const auto&branch : dist.branches)
		  if (branch.weight_expression && !independent(branch.weight_expression))
			return false;
      }
      auto ordered_real = [&](const Z3Builder::OrderRef&ref) {
	    if (ref.kind == Z3Builder::OrderRef::ELEM)
		  return b.real_elem_vars.count(make_pair(ref.idx, ref.elem)) != 0;
	    return ref.kind == Z3Builder::OrderRef::PROP
		  && any_of(b.prop_vars.begin(), b.prop_vars.end(),
			[&](const Z3Builder::PropVar&pv) {
			      return pv.idx == ref.idx && tracked.count(pv.var);
			});
      };
      for (const auto&order : b.order_pairs)
	    if (ordered_real(order.first) || ordered_real(order.second))
		  return false;

      map<Z3_ast, Z3_ast> parent;
      auto root = [&](Z3_ast var) {
	    auto pos = parent.emplace(var, var).first;
	    while (pos->second != pos->first) {
		  pos->second = parent.at(pos->second);
		  pos = parent.find(pos->second);
	    }
	    return pos->first;
      };
      vector<Z3_ast> point_clauses;
      vector<Z3_ast> residual_clauses;
      vector<Z3_ast> pending;
      // Optimize retains the emitted atoms. The simple solver can rewrite
      // floating-point comparisons as it receives each assertion.
      Z3_ast_vector assertions = Z3_optimize_get_assertions(ctx, opt);
      Z3_ast_vector_inc_ref(ctx, assertions);
      for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i)
	    pending.push_back(Z3_ast_vector_get(ctx, assertions, i));
      Z3_ast_vector_dec_ref(ctx, assertions);
      while (!pending.empty()) {
	    Z3_ast clause = pending.back();
	    pending.pop_back();
	    auto unique_atom = b.real_unique_atoms.find(clause);
	    if (unique_atom != b.real_unique_atoms.end()) {
		  Z3_ast left = unique_atom->second.first;
		  Z3_ast right = unique_atom->second.second;
		  bool live_left = active_reals.count(left);
		  bool live_right = active_reals.count(right);
		  // The other operand may be an inactive leaf or scalar. Its
		  // numeric value still participates in the hard comparison.
		  auto ground = [&](Z3_ast operand) {
			set<Z3_ast> constants;
			return z3_collect_constants_(ctx,
			      b.resolve_constant_aliases(operand), constants)
			      && constants.empty();
		  };
		  if ((live_left || ground(left)) && (live_right || ground(right))) {
			if (live_left && live_right) {
			      Z3_ast lhs = root(left);
			      Z3_ast rhs = root(right);
			      parent[rhs] = lhs;
			} else if (live_left || live_right) {
			      root(live_left ? left : right);
			}
			continue;
		  }
	    }
	    auto atom = b.real_interval_atoms.find(clause);
	    if (atom != b.real_interval_atoms.end() && tracked.count(atom->second.var)) {
		  const auto&bound = atom->second;
		  double endpoint;
		  if (z3_finite_real_constant_(b, bound.endpoint, endpoint)) {
			restrict_real_interval_(domains[bound.var].bounds, bound.relation, endpoint);
			continue;
		  }
	    }
	    auto points = b.real_point_atoms.find(clause);
	    if (points != b.real_point_atoms.end() && tracked.count(points->second.first)) {
		  point_clauses.push_back(clause);
		  continue;
	    }
	    if (Z3_get_ast_kind(ctx, clause) == Z3_APP_AST) {
		  Z3_app app = Z3_to_app(ctx, clause);
		  Z3_decl_kind kind = Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app));
		  if (kind == Z3_OP_AND) {
			for (unsigned i = 0; i < Z3_get_app_num_args(ctx, app); ++i)
			      pending.push_back(Z3_get_app_arg(ctx, app, i));
			continue;
		  }
		  if (kind == Z3_OP_IMPLIES) {
			Z3_ast guard = b.resolve_constant_aliases(Z3_get_app_arg(ctx, app, 0));
			if (Z3_get_bool_value(ctx, Z3_simplify(ctx, guard)) == Z3_L_TRUE) {
			      pending.push_back(Z3_get_app_arg(ctx, app, 1));
			      continue;
			}
		  }
	    }
	    // Logical operators emit side conditions for guarded reads. Some
	    // contain a real operand but simplify to an unconditional truth.
	    if (!independent(clause) && !independent(Z3_simplify(ctx, clause)))
		  residual_clauses.push_back(clause);
      }
      for (Z3_ast clause : residual_clauses) {
	    set<Z3_ast> constants;
	    Z3_ast resolved = Z3_simplify(ctx, b.resolve_constant_aliases(clause));
	    if (!z3_collect_constants_(ctx, resolved, constants)) return false;
	    // A residual predicate may join uniqueness components as long as
	    // every variable in it is already a tuple axis.
	    Z3_ast first = nullptr;
	    for (Z3_ast var : constants) {
		  if (!parent.count(var)) return false;
		  if (!first) first = var;
		  Z3_ast lhs = root(first);
		  Z3_ast rhs = root(var);
		  parent[rhs] = lhs;
	    }
      }
      for (Z3_ast clause : point_clauses) {
	    const auto&atom = b.real_point_atoms.at(clause);
	    if (!parent.count(atom.first)) return false;
	    set<double> values;
	    for (Z3_ast value : atom.second) {
		  double point;
		  if (!z3_finite_real_constant_(b, value, point)) return false;
		  values.insert(point == 0.0 ? 0.0 : point);
	    }
	    z3_real_axis_t&domain = domains[atom.first];
	    if (domain.has_points) {
		  vector<double> intersection;
		  set_intersection(domain.points.begin(), domain.points.end(),
			values.begin(), values.end(), back_inserter(intersection));
		  domain.points = std::move(intersection);
	    } else {
		  domain.points.assign(values.begin(), values.end());
		  domain.has_points = true;
	    }
      }
      map<Z3_ast, size_t> component_index;
      for (Z3_ast var : ordered) {
	    if (parent.count(var)) {
		  auto entry = component_index.emplace(root(var), components.size());
		  if (entry.second) components.emplace_back();
		  components[entry.first->second].push_back(var);
	    } else if (domains.count(var) && b.is_real_elem(var)
		&& !domains.at(var).has_points
		&& (!domains.at(var).bounds.has_lower || !domains.at(var).bounds.has_upper)) {
		  return false;
	    }
      }
      return true;
}

/* Exact uniform draw of STAGES (18.5.9) through the BDD sampler, pinned into
 * BASE and OPT. Only the assertions that reach the staged variables through
 * shared constants are compiled. UNDEF (unsupported operator, BDD budget)
 * pins nothing and consumes no random words, so the caller's own sampler
 * runs exactly as before. A nil RNG only checks, and pins nothing. */
static Z3_lbool z3_bdd_pin_stages_(Z3_context ctx, Z3_solver base,
      Z3_optimize opt, const vector<vector<Z3_ast> >&stages,
      z3_rng_stream_t*rng, uint64_t*count = nullptr)
{
      static int disabled = -1;
      if (disabled < 0) {
            const char*env = getenv("IVL_Z3_NO_BDD");
            disabled = env && *env && strcmp(env, "0") != 0;
      }
      if (disabled) return Z3_L_UNDEF;
      Z3_ast_vector avec = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, avec);
      vector<Z3_ast> all;
      vector<set<Z3_ast> > uses;
      bool ok = true;
      for (unsigned i = 0; ok && i < Z3_ast_vector_size(ctx, avec); ++i) {
            all.push_back(Z3_ast_vector_get(ctx, avec, i));
            uses.emplace_back();
            ok = z3_collect_constants_(ctx, all.back(), uses.back());
      }
      set<Z3_ast> reach;
      for (const auto&stage : stages) reach.insert(stage.begin(), stage.end());
      vector<bool> taken(all.size(), false);
      for (bool grew = ok; grew;) {
            grew = false;
            for (size_t i = 0; i < all.size(); ++i) {
                  if (taken[i] || none_of(uses[i].begin(), uses[i].end(),
                        [&](Z3_ast c) { return reach.count(c) != 0; })) continue;
                  taken[i] = grew = true;
                  reach.insert(uses[i].begin(), uses[i].end());
            }
      }
      vector<Z3_ast> relevant;
      for (size_t i = 0; i < all.size(); ++i)
            if (taken[i]) relevant.push_back(all[i]);
      vector<Z3_ast> values;
      /* A nil RNG only proves the BDD compiles and has a solution. */
      std::function<uint32_t()> rand32;
      if (rng) rand32 = [rng]() { return rng->next(); };
      Z3_lbool result = ok ? z3_bdd_sample(ctx, relevant, stages, rand32,
            values, 1u << 18, count) : Z3_L_UNDEF;
      static int trace = -1;
      if (trace < 0) {
            const char*env = getenv("IVL_Z3_BDD_TRACE");
            trace = env && *env && strcmp(env, "0") != 0;
      }
      if (trace) {
            size_t nvars = 0;
            for (const auto&stage : stages) nvars += stage.size();
            fprintf(stderr, "trace z3-bdd: %s stages=%zu vars=%zu assertions=%zu"
                    " result=%d count=%llu\n", rng ? "draw" : "check",
                    stages.size(), nvars, relevant.size(), (int)result,
                    count ? (unsigned long long)*count : 0ULL);
            if (trace > 0 && getenv("IVL_Z3_BDD_TRACE")[0] == '2')
                  for (Z3_ast a : relevant)
                        fprintf(stderr, "  %s\n", Z3_ast_to_string(ctx, a));
      }
      if (result == Z3_L_TRUE && rng) {
            size_t k = 0;
            for (const auto&stage : stages)
                  for (Z3_ast var : stage) {
                        Z3_ast pin = Z3_mk_eq(ctx, var, values[k++]);
                        Z3_solver_assert(ctx, base, pin);
                        Z3_optimize_assert(ctx, opt, pin);
                  }
      }
      Z3_ast_vector_dec_ref(ctx, avec);
      return result;
}

static uint64_t z3_randc_wide_permute_(uint64_t index, unsigned width,
				       const uint64_t*keys)
{
      unsigned left_width = (width + 1) / 2;
      unsigned right_width = width - left_width;
      const unsigned output_right_width = right_width;
      const uint64_t right_mask = (UINT64_C(1) << right_width) - 1;
      uint64_t left = index >> right_width;
      uint64_t right = index & right_mask;

      for (unsigned round = 0; round < VVP_RANDC_PERMUTATION_ROUNDS; ++round) {
	    const uint64_t left_mask = (UINT64_C(1) << left_width) - 1;
	    uint64_t mix = right + keys[round];
	    mix = (mix ^ (mix >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
	    mix = (mix ^ (mix >> 27)) * UINT64_C(0x94d049bb133111eb);
	    mix ^= mix >> 31;
	    const uint64_t next_left = right;
	    const uint64_t next_right = (left ^ (mix & left_mask)) & left_mask;
	    left = next_left;
	    right = next_right;
	    const unsigned old_left_width = left_width;
	    left_width = right_width;
	    right_width = old_left_width;
      }

      return (left << output_right_width) | right;
}

static bool z3_solver_var_unconstrained_(Z3_context ctx, Z3_solver solver,
					 Z3_ast var)
{
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, solver);
      Z3_ast_vector_inc_ref(ctx, assertions);
      bool independent = true;
      for (unsigned idx = 0; idx < Z3_ast_vector_size(ctx, assertions); ++idx) {
	    set<Z3_ast> constants;
	    if (!z3_collect_constants_(ctx,
			  Z3_ast_vector_get(ctx, assertions, idx), constants)
			  || constants.count(var)) {
		  independent = false;
		  break;
	    }
      }
      Z3_ast_vector_dec_ref(ctx, assertions);
      return independent;
}

static void z3_flatten_conjunction_(Z3_context ctx, Z3_ast value,
                                    vector<Z3_ast>&clauses)
{
      if (value && Z3_get_ast_kind(ctx, value) == Z3_APP_AST) {
            Z3_app app = Z3_to_app(ctx, value);
            if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) == Z3_OP_AND) {
                  for (unsigned idx = 0; idx < Z3_get_app_num_args(ctx, app); ++idx)
                        z3_flatten_conjunction_(ctx,
                              Z3_get_app_arg(ctx, app, idx), clauses);
                  return;
            }
      }
      clauses.push_back(value);
}

/* Build the isolated hard factor for one direct distribution subject. State and
 * earlier-stage pins are usable only when the solver contains a direct
 * equality that proves their ground value. Substitute those equalities to a
 * fixed point before selecting the subject clauses. A retained subject clause
 * with any other free constant is not usable by the interval/negated-factor
 * fast path below. */
static bool z3_isolated_subject_factor_(Z3_context ctx, Z3_solver base,
                                        Z3_ast subject, Z3_ast&factor)
{
      if (!z3_direct_constant_(ctx, subject)) return false;

      vector<Z3_ast> clauses;
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      for (unsigned idx = 0; idx < Z3_ast_vector_size(ctx, assertions); ++idx)
            z3_flatten_conjunction_(ctx,
                  Z3_ast_vector_get(ctx, assertions, idx), clauses);
      Z3_ast_vector_dec_ref(ctx, assertions);

      vector<Z3_ast> from;
      vector<Z3_ast> to;
      bool changed = true;
      while (changed) {
            changed = false;
            for (Z3_ast original : clauses) {
                  Z3_ast clause = original;
                  if (!from.empty())
                        clause = Z3_substitute(ctx, clause, (unsigned)from.size(),
                                               from.data(), to.data());
                  clause = Z3_simplify(ctx, clause);
                  if (Z3_get_ast_kind(ctx, clause) != Z3_APP_AST) continue;
                  Z3_app app = Z3_to_app(ctx, clause);
                  if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) != Z3_OP_EQ
                      || Z3_get_app_num_args(ctx, app) != 2)
                        continue;
                  Z3_ast sides[2] = {Z3_get_app_arg(ctx, app, 0),
                                     Z3_get_app_arg(ctx, app, 1)};
                  for (unsigned side = 0; side < 2; ++side) {
                        Z3_ast var = sides[side];
                        Z3_ast value = Z3_simplify(ctx, sides[1 - side]);
                        if (var == subject || !z3_direct_constant_(ctx, var)
                            || find(from.begin(), from.end(), var) != from.end())
                              continue;
                        set<Z3_ast> constants;
                        if (!z3_collect_constants_(ctx, value, constants)
                            || !constants.empty())
                              continue;
                        from.push_back(var);
                        to.push_back(value);
                        changed = true;
                        break;
                  }
            }
      }

      vector<Z3_ast> local;
      for (Z3_ast clause : clauses) {
            if (!from.empty())
                  clause = Z3_substitute(ctx, clause, (unsigned)from.size(),
                                         from.data(), to.data());
            clause = Z3_simplify(ctx, clause);
            set<Z3_ast> constants;
            if (!z3_collect_constants_(ctx, clause, constants)) return false;
            if (!constants.count(subject)) continue;
            if (constants.size() != 1) return false;
            local.push_back(clause);
      }
      factor = local.empty() ? Z3_mk_true(ctx)
            : local.size() == 1 ? local[0]
            : Z3_mk_and(ctx, (unsigned)local.size(), local.data());
      return true;
}

enum z3_real_product_sample_status {
      Z3_REAL_PRODUCT_SAMPLE_OK,
      Z3_REAL_PRODUCT_SAMPLE_EMPTY,
      Z3_REAL_PRODUCT_SAMPLE_UNKNOWN,
      Z3_REAL_PRODUCT_SAMPLE_UNSUPPORTED
};

static Z3_lbool z3_real_product_query_(Z3_context ctx, Z3_solver base,
				       Z3_ast required, Z3_ast extra)
{
      Z3_solver_push(ctx, base);
      if (required) Z3_solver_assert(ctx, base, required);
      if (extra) Z3_solver_assert(ctx, base, extra);
      Z3_lbool result = Z3_solver_check(ctx, base);
      Z3_solver_pop(ctx, base, 1);
      return result;
}

static bool z3_draw_real_product_key_(Z3_context ctx, uint64_t first_key,
				      uint64_t last_key, z3_rng_stream_t&rng,
				      uint64_t&bits)
{
      uint64_t lower_bits = z3_real_key_bits_(first_key);
      uint64_t upper_bits = z3_real_key_bits_(last_key);
      double lower_value = z3_bits_real_(lower_bits);
      double upper_value = z3_bits_real_(upper_bits);
      if (lower_value == upper_value) {
	    bits = lower_bits;
	    return true;
      }
      uint64_t sample = ((uint64_t)rng.next() << 21)
	    | (uint64_t)(rng.next() & 0x1fffff);
      Z3_sort bv64 = Z3_mk_bv_sort(ctx, 64);
      Z3_sort fp = Z3_mk_fpa_sort_double(ctx);
      Z3_ast lower_fp = Z3_mk_fpa_to_fp_bv(ctx,
	    Z3_mk_unsigned_int64(ctx, lower_bits, bv64), fp);
      Z3_ast upper_fp = Z3_mk_fpa_to_fp_bv(ctx,
	    Z3_mk_unsigned_int64(ctx, upper_bits, bv64), fp);
      Z3_ast lower_real = Z3_mk_fpa_to_real(ctx, lower_fp);
      Z3_ast upper_real = Z3_mk_fpa_to_real(ctx, upper_fp);
      char numerator_text[32];
      char denominator_text[32];
      snprintf(numerator_text, sizeof(numerator_text), "%llu",
	    (unsigned long long)sample);
      snprintf(denominator_text, sizeof(denominator_text), "%llu",
	    (unsigned long long)(UINT64_C(1) << 53));
      Z3_sort real_sort = Z3_mk_real_sort(ctx);
      Z3_ast numerator_real = Z3_mk_numeral(ctx, numerator_text,
	    real_sort);
      Z3_ast denominator_real = Z3_mk_numeral(ctx, denominator_text,
	    real_sort);
      Z3_ast fraction = Z3_mk_div(ctx, numerator_real, denominator_real);
      Z3_ast difference_args[2] = {upper_real, lower_real};
      Z3_ast difference = Z3_mk_sub(ctx, 2, difference_args);
      Z3_ast product_args[2] = {difference, fraction};
      Z3_ast scaled = Z3_mk_mul(ctx, 2, product_args);
      Z3_ast sum_args[2] = {lower_real, scaled};
      Z3_ast interpolated = Z3_mk_add(ctx, 2, sum_args);
      Z3_ast rounded = Z3_mk_fpa_to_fp_real(ctx, Z3_mk_fpa_rne(ctx),
	    interpolated, fp);
      Z3_ast rounded_bits = Z3_simplify(ctx,
	    Z3_mk_fpa_to_ieee_bv(ctx, rounded));
      if (!z3_ground_uint64(ctx, rounded_bits, bits)) return false;
      double value = z3_bits_real_(bits);
      if (!isfinite(value)) return false;
      uint64_t key = z3_real_order_key_(bits);
      if (value == 0.0 && (key < first_key || key > last_key)) {
	    if (bits == 0 && Z3_REAL_NEG_ZERO_KEY >= first_key
		&& Z3_REAL_NEG_ZERO_KEY <= last_key)
		  bits = UINT64_C(0x8000000000000000);
	    else if (bits == UINT64_C(0x8000000000000000)
		&& Z3_REAL_POS_ZERO_KEY >= first_key
		&& Z3_REAL_POS_ZERO_KEY <= last_key)
		  bits = 0;
	    else
		  return false;
	    key = z3_real_order_key_(bits);
      }
      return key >= first_key && key <= last_key;
}

static z3_real_product_sample_status z3_sample_real_product_(
				      Z3_context ctx, Z3_solver base,
				      Z3_ast variable,
				      const constraint_real_product_interval_t&interval,
				      z3_rng_stream_t&rng, uint64_t&bits)
{
      if (!interval.has || !interval.valid
	  || interval.lower_key > interval.upper_key)
	    return Z3_REAL_PRODUCT_SAMPLE_EMPTY;
      Z3_ast factor = nullptr;
      if (!z3_isolated_subject_factor_(ctx, base, variable, factor)
	  || !factor)
	    return Z3_REAL_PRODUCT_SAMPLE_UNSUPPORTED;
      Z3_solver checks = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, checks);
      auto finish = [&](z3_real_product_sample_status status) {
	    Z3_solver_dec_ref(ctx, checks);
	    return status;
      };
      uint64_t lower_key = interval.lower_key;
      uint64_t upper_key = interval.upper_key;
      Z3_ast range = z3_real_key_range_(ctx, variable,
					lower_key, upper_key);
      Z3_ast not_factor = Z3_mk_not(ctx, factor);
      Z3_ast illegal_args[2] = {range, not_factor};
      Z3_ast illegal = Z3_mk_and(ctx, 2, illegal_args);
      Z3_lbool whole = z3_real_product_query_(ctx, checks, nullptr, illegal);
      if (whole == Z3_L_UNDEF)
	    return finish(Z3_REAL_PRODUCT_SAMPLE_UNKNOWN);
      uint64_t first = lower_key;
      uint64_t last = upper_key;
      if (whole != Z3_L_FALSE) {
	    Z3_lbool feasible = z3_real_product_query_(ctx, checks, factor, range);
	    if (feasible == Z3_L_FALSE)
		  return finish(Z3_REAL_PRODUCT_SAMPLE_EMPTY);
	    if (feasible == Z3_L_UNDEF)
		  return finish(Z3_REAL_PRODUCT_SAMPLE_UNKNOWN);
	    uint64_t low = lower_key, high = upper_key;
	    while (low < high) {
		  uint64_t mid = low + (high - low) / 2;
		  Z3_ast prefix = z3_real_key_range_(ctx, variable,
						lower_key, mid);
		  Z3_lbool sat = z3_real_product_query_(ctx, checks, factor,
						prefix);
		  if (sat == Z3_L_UNDEF)
			return finish(Z3_REAL_PRODUCT_SAMPLE_UNKNOWN);
		  if (sat == Z3_L_TRUE) high = mid;
		  else low = mid + 1;
	    }
	    first = low;
	    low = lower_key;
	    high = upper_key;
	    while (low < high) {
		  uint64_t mid = low + (high - low + 1) / 2;
		  Z3_ast suffix = z3_real_key_range_(ctx, variable,
						mid, upper_key);
		  Z3_lbool sat = z3_real_product_query_(ctx, checks, factor,
						 suffix);
		  if (sat == Z3_L_UNDEF)
			return finish(Z3_REAL_PRODUCT_SAMPLE_UNKNOWN);
		  if (sat == Z3_L_TRUE) low = mid;
		  else high = mid - 1;
	    }
	    last = low;
	    if (first > last) return finish(Z3_REAL_PRODUCT_SAMPLE_EMPTY);
	    Z3_ast inside = z3_real_key_range_(ctx, variable, first, last);
	    Z3_ast hole_args[2] = {inside, not_factor};
	    Z3_ast hole = Z3_mk_and(ctx, 2, hole_args);
	    Z3_lbool holes = z3_real_product_query_(ctx, checks, nullptr, hole);
	    if (holes == Z3_L_UNDEF)
		  return finish(Z3_REAL_PRODUCT_SAMPLE_UNKNOWN);
	    if (holes != Z3_L_FALSE)
		  return finish(Z3_REAL_PRODUCT_SAMPLE_UNSUPPORTED);
      }
      if (!z3_draw_real_product_key_(ctx, first, last, rng, bits))
	    return finish(Z3_REAL_PRODUCT_SAMPLE_UNSUPPORTED);
      return finish(Z3_REAL_PRODUCT_SAMPLE_OK);
}

/* RANDOM-DIST fix #2 (IEEE 1800-2023 18.5.3; 2017 18.5.4): `dist`
 * selects an ITEM with probability proportional to that item's aggregate
 * weight, then chooses uniformly among the selected item's feasible member
 * values. For `:=' on an integral range, aggregate weight is the specified
 * weight times the COMPLETE source range size, including values excluded by
 * other constraints. For `:/' it is just the specified weight. Keeping an
 * item as the sampling unit also makes overlapping items additive instead of
 * merging their equal values prematurely.
 *
 * Ranges up to RANGE_EXPAND_CAP retain the bounded enumerator. Larger ranges
 * use exact interval discovery for isolated factors or singleton compound
 * subjects. A direct unsigned subject with a coupled factor selects among
 * weighted items, proves each selected item feasible before accepting it,
 * and rejection-samples uniformly within it. Proven-infeasible items are
 * removed before the next weighted draw; a bounded member miss falls back to
 * exhaustive exact sampling of that same item. If item feasibility is
 * indeterminate, the existing exhaustive projection checks each source range
 * against the complete hard constraints. Rejection draws come only from the
 * caller-supplied owner RNG stream, keeping seeded runs reproducible without
 * advancing any other object's stream.
 * Unsupported large-range
 * shapes fail explicitly instead of silently using the probability-inexact
 * weighted-soft fallback. On success the winning value is pinned as a hard
 * equality into both `base` and `opt`. */
/* Unsigned integer of any width for dist items wider than 64 bits:
 * little-endian 32-bit limbs, normalized without leading zero limbs. */
struct dist_wide_uint_t {
      vector<uint32_t> limb;

      static dist_wide_uint_t from_u64(uint64_t v)
      {
	    dist_wide_uint_t r;
	    if (v) r.limb.push_back((uint32_t)v);
	    if (v >> 32) r.limb.push_back((uint32_t)(v >> 32));
	    return r;
      }
      void trim() { while (!limb.empty() && !limb.back()) limb.pop_back(); }
      bool zero() const { return limb.empty(); }
      bool bit(unsigned i) const
      {
	    return i / 32 < limb.size() && ((limb[i / 32] >> (i % 32)) & 1);
      }
      void set_bit(unsigned i)
      {
	    if (limb.size() <= i / 32) limb.resize(i / 32 + 1, 0);
	    limb[i / 32] |= (uint32_t)1 << (i % 32);
      }
      unsigned bit_length() const
      {
	    if (limb.empty()) return 0;
	    unsigned n = (unsigned)(limb.size() - 1) * 32;
	    for (uint32_t top = limb.back(); top; top >>= 1) ++n;
	    return n;
      }
      uint64_t low64() const
      {
	    uint64_t v = 0;
	    if (limb.size() > 0) v |= limb[0];
	    if (limb.size() > 1) v |= (uint64_t)limb[1] << 32;
	    return v;
      }
      static int cmp(const dist_wide_uint_t&a, const dist_wide_uint_t&b)
      {
	    if (a.limb.size() != b.limb.size())
		  return a.limb.size() < b.limb.size() ? -1 : 1;
	    for (size_t i = a.limb.size(); i > 0; --i)
		  if (a.limb[i - 1] != b.limb[i - 1])
			return a.limb[i - 1] < b.limb[i - 1] ? -1 : 1;
	    return 0;
      }
      static dist_wide_uint_t add(const dist_wide_uint_t&a,
				  const dist_wide_uint_t&b)
      {
	    dist_wide_uint_t r;
	    uint64_t carry = 0;
	    for (size_t i = 0; i < max(a.limb.size(), b.limb.size()) || carry; ++i) {
		  uint64_t sum = carry;
		  if (i < a.limb.size()) sum += a.limb[i];
		  if (i < b.limb.size()) sum += b.limb[i];
		  r.limb.push_back((uint32_t)sum);
		  carry = sum >> 32;
	    }
	    r.trim();
	    return r;
      }
	// Requires a >= b.
      static dist_wide_uint_t sub(const dist_wide_uint_t&a,
				  const dist_wide_uint_t&b)
      {
	    dist_wide_uint_t r = a;
	    int64_t borrow = 0;
	    for (size_t i = 0; i < r.limb.size(); ++i) {
		  int64_t diff = (int64_t)r.limb[i] - borrow
			- (i < b.limb.size() ? (int64_t)b.limb[i] : 0);
		  borrow = diff < 0;
		  r.limb[i] = (uint32_t)(diff + (borrow ? ((int64_t)1 << 32) : 0));
	    }
	    r.trim();
	    return r;
      }
      static dist_wide_uint_t mul_small(const dist_wide_uint_t&a, uint32_t m)
      {
	    dist_wide_uint_t r;
	    uint64_t carry = 0;
	    for (size_t i = 0; i < a.limb.size() || carry; ++i) {
		  uint64_t prod = carry
			+ (i < a.limb.size() ? (uint64_t)a.limb[i] * m : 0);
		  r.limb.push_back((uint32_t)prod);
		  carry = prod >> 32;
	    }
	    r.trim();
	    return r;
      }
	static dist_wide_uint_t mul_u64(const dist_wide_uint_t&a, uint64_t m)
	{
	      dist_wide_uint_t low = mul_small(a, (uint32_t)m);
	      dist_wide_uint_t high = mul_small(a, (uint32_t)(m >> 32));
	      if (!high.limb.empty()) high.limb.insert(high.limb.begin(), 0);
	      return add(low, high);
	}
	static dist_wide_uint_t shift_right_one(const dist_wide_uint_t&a)
	{
	      dist_wide_uint_t r;
	      r.limb.resize(a.limb.size(), 0);
	      uint32_t carry = 0;
	      for (size_t i = a.limb.size(); i > 0; --i) {
		    uint32_t word = a.limb[i - 1];
		    r.limb[i - 1] = (word >> 1) | (carry << 31);
		    carry = word & 1;
	      }
	      r.trim();
	      return r;
	}
	// Exact uniform draw in [0, bound) by rejection over bit_length bits.
      static dist_wide_uint_t uniform_below(z3_rng_stream_t&rng,
					    const dist_wide_uint_t&bound)
      {
	    unsigned bits = bound.bit_length();
	    for (;;) {
		  dist_wide_uint_t r;
		  r.limb.resize((bits + 31) / 32, 0);
		  for (size_t i = 0; i < r.limb.size(); ++i)
			r.limb[i] = rng.next();
		  if (bits % 32 && !r.limb.empty())
			r.limb.back() &= ((uint32_t)1 << (bits % 32)) - 1;
		  r.trim();
		  if (cmp(r, bound) < 0) return r;
	    }
      }
      static bool from_numeral(Z3_context ctx, Z3_ast value,
			       dist_wide_uint_t&out)
      {
	    if (!value || !Z3_is_numeral_ast(ctx, value)) return false;
	    Z3_string text = Z3_get_numeral_string(ctx, value);
	    if (!text || !*text) return false;
	    out.limb.clear();
	    for (const char*p = text; *p; ++p) {
		  if (*p < '0' || *p > '9') return false;
		  out = add(mul_small(out, 10), from_u64((uint64_t)(*p - '0')));
	    }
	    return true;
      }
      Z3_ast numeral(Z3_context ctx, unsigned width) const
      {
	    std::unique_ptr<bool[]> bits(new bool[width]);
	    for (unsigned i = 0; i < width; ++i) bits[i] = bit(i);
	    return Z3_mk_bv_numeral(ctx, width, bits.get());
      }
};

struct z3_legacy_dist_item_t {
      uint64_t specified_weight;
      uint64_t feasible_count;
      uint64_t declared_span;
      bool is_range;
      bool range_weight_per_value;
};

/* Return true when exclusions or an overflowing := aggregate require exact
 * legacy weights. Scale every item by the product of all :/ range spans so
 * each per-value share is exact without narrowing the ticket to uint64_t. */
static bool z3_legacy_dist_weights(
      const vector<z3_legacy_dist_item_t>&items,
      vector<dist_wide_uint_t>&weights)
{
      vector<size_t> divide_ranges;
      bool needs_reweight = false;
      for (size_t i = 0; i < items.size(); ++i) {
	    const auto&item = items[i];
	    if (item.is_range && item.feasible_count < item.declared_span)
		  needs_reweight = true;
	    if (item.is_range && item.range_weight_per_value
		&& item.specified_weight
		      > UINT64_MAX / item.declared_span)
		  needs_reweight = true;
	    if (item.is_range && !item.range_weight_per_value)
		  divide_ranges.push_back(i);
      }
      if (!needs_reweight) return false;

      weights.clear();
      weights.reserve(items.size());
      for (size_t i = 0; i < items.size(); ++i) {
	    const auto&item = items[i];
	    dist_wide_uint_t mass = dist_wide_uint_t::mul_u64(
		  dist_wide_uint_t::from_u64(item.specified_weight),
		  item.feasible_count);
	    for (size_t range : divide_ranges) {
		  if (range == i) continue;
		  mass = dist_wide_uint_t::mul_u64(mass,
			items[range].declared_span);
	    }
	    weights.push_back(std::move(mass));
      }
      return true;
}

/* Evaluate a formula over one bit-vector constant at given values, through a
 * reusable model rather than building a substituted copy per value.
 * eval() returns Z3_L_UNDEF when the result does not reduce to a constant. */
struct z3_ground_eval_t {
      Z3_context ctx;
      Z3_ast formula;
      Z3_func_decl decl;
      Z3_model model;
      z3_ground_eval_t(Z3_context c, Z3_ast f, Z3_ast var)
      : ctx(c), formula(f), decl(Z3_get_app_decl(c, Z3_to_app(c, var))),
        model(Z3_mk_model(c))
      { Z3_model_inc_ref(ctx, model); }
      ~z3_ground_eval_t() { Z3_model_dec_ref(ctx, model); }
      Z3_lbool eval(Z3_ast value)
      {
	    Z3_add_const_interp(ctx, model, decl, value);
	    Z3_ast out = nullptr;
	    if (!Z3_model_eval(ctx, model, formula, true, &out) || !out)
		  return Z3_L_UNDEF;
	    return Z3_get_bool_value(ctx, out);
      }
};

// Equal isolated-factor ASTs describe the same domain even when other pins differ.
typedef pair<pair<unsigned, unsigned>, pair<unsigned, size_t> >
      z3_isolated_count_cache_key_t;

static bool z3_isolated_count_cache_lookup_(Z3_context ctx, Z3_ast subject,
      Z3_ast factor, unsigned width, size_t cap,
      z3_isolated_count_cache_key_t&key, bool&cacheable);
static void z3_isolated_count_cache_store_(Z3_context ctx,
      const z3_isolated_count_cache_key_t&key);

/* True when VAR provably has more than CAP legal values, so an enumeration
 * capped at CAP would fail. Exact: VAR must be an isolated factor of BASE, and
 * every counted value is checked against that factor by ground evaluation
 * around one model value. False means "not shown", never "few". */
static bool z3_isolated_count_exceeds_(Z3_context ctx, Z3_solver base,
                                       Z3_ast var, unsigned width, size_t cap,
                                       Z3_ast*factor_out = nullptr)
{
      typedef dist_wide_uint_t big;
      if (factor_out) *factor_out = nullptr;
      if (width == 0) return false;
      Z3_ast formula = nullptr;
      if (!z3_isolated_subject_factor_(ctx, base, var, formula)) return false;
      if (factor_out) *factor_out = formula;
      z3_isolated_count_cache_key_t cache_key;
      bool cacheable = false;
      if (z3_isolated_count_cache_lookup_(ctx, var, formula, width, cap,
                                          cache_key, cacheable)) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_z3_isolated_count_cache_hit();
#endif
            return true;
      }
      /* Check the isolated factor itself; checking BASE first lets solver
         preprocessing expose auxiliary guards to later assertion queries. */
      Z3_solver isolated = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, isolated);
      Z3_solver_assert(ctx, isolated, formula);
      if (Z3_solver_check(ctx, isolated) != Z3_L_TRUE) {
            Z3_solver_dec_ref(ctx, isolated);
            return false;
      }
      Z3_model model = Z3_solver_get_model(ctx, isolated);
      Z3_model_inc_ref(ctx, model);
      Z3_ast value = nullptr;
      big anchor;
      bool have = Z3_model_eval(ctx, model, var, true, &value) && value
            && big::from_numeral(ctx, value, anchor);
      Z3_model_dec_ref(ctx, model);
      Z3_solver_dec_ref(ctx, isolated);
      if (!have) return false;

      big maximum;
      maximum.set_bit(width);
      maximum = big::sub(maximum, big::from_u64(1));
      z3_ground_eval_t ground(ctx, formula, var);
      size_t legal = 1;
	// Probe outward on both sides; a set denser than one value in four
	// near the anchor is proven within the budget.
      for (uint64_t d = 1; d <= 4 * cap; ++d) {
            big step = big::from_u64(d);
            big up = big::add(anchor, step);
            const bool in_range[2] = {big::cmp(up, maximum) <= 0,
                                      big::cmp(step, anchor) <= 0};
            for (unsigned side = 0; side < 2; ++side) {
                  if (!in_range[side]) continue;
                  big probe = side ? big::sub(anchor, step) : up;
                  Z3_lbool known = ground.eval(probe.numeral(ctx, width));
                  if (known == Z3_L_UNDEF) return false;
                  if (known == Z3_L_TRUE && ++legal > cap) {
                        if (cacheable)
                              z3_isolated_count_cache_store_(ctx, cache_key);
                        return true;
                  }
            }
      }
      return false;
}

static const unsigned WIDE_INTERVAL_MAX_WIDTH = 4096;

enum wide_interval_sampling_t {
  WIDE_INTERVAL_NOT_APPLICABLE,
  WIDE_INTERVAL_SAMPLED,
  WIDE_INTERVAL_INDETERMINATE
};

// shortcut: cache hulls for <=32-bit factors only; widen if profiles justify it.
struct z3_t1_hull_plan_t {
      bool valid = false;
      uint64_t low = 0;
      uint64_t high = 0;
      size_t boundary_queries = 0;
};

/* Sample a conjunction that fixes selected bits of VAR and leaves every
 * other bit unconstrained. Such a cube has a simple exact uniform sampler;
 * walking its one-value intervals can take work proportional to the number
 * of free low-order combinations. */
static bool z3_sample_isolated_bit_cube_(Z3_context ctx, Z3_ast formula,
                                         Z3_ast var, unsigned width,
                                         z3_rng_stream_t&rng,
                                         Z3_ast&sample)
{
      if (!formula || !var || !width || width > WIDE_INTERVAL_MAX_WIDTH)
            return false;

      vector<Z3_ast> clauses;
      z3_flatten_conjunction_(ctx, formula, clauses);
      vector<bool> fixed(width, false);
      vector<bool> value(width, false);
      bool saw_constraint = false;
      for (Z3_ast clause : clauses) {
            if (Z3_get_ast_kind(ctx, clause) != Z3_APP_AST) return false;
            Z3_app app = Z3_to_app(ctx, clause);
            if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) != Z3_OP_EQ
                || Z3_get_app_num_args(ctx, app) != 2)
                  return false;
            Z3_ast left = Z3_get_app_arg(ctx, app, 0);
            Z3_ast right = Z3_get_app_arg(ctx, app, 1);
            Z3_ast selected = nullptr;
            Z3_ast numeral = nullptr;
            if (Z3_is_numeral_ast(ctx, right)) {
                  selected = left;
                  numeral = right;
            } else if (Z3_is_numeral_ast(ctx, left)) {
                  selected = right;
                  numeral = left;
            } else {
                  return false;
            }

            unsigned low = 0;
            unsigned selected_width = width;
            if (selected != var) {
                  if (Z3_get_ast_kind(ctx, selected) != Z3_APP_AST)
                        return false;
                  Z3_app selection = Z3_to_app(ctx, selected);
                  Z3_func_decl decl = Z3_get_app_decl(ctx, selection);
                  if (Z3_get_decl_kind(ctx, decl) != Z3_OP_EXTRACT
                      || Z3_get_decl_num_parameters(ctx, decl) != 2
                      || Z3_get_app_num_args(ctx, selection) != 1
                      || Z3_get_app_arg(ctx, selection, 0) != var)
                        return false;
                  int high = Z3_get_decl_int_parameter(ctx, decl, 0);
                  int first = Z3_get_decl_int_parameter(ctx, decl, 1);
                  if (first < 0 || high < first
                      || (unsigned)high >= width)
                        return false;
                  low = (unsigned)first;
                  selected_width = (unsigned)(high - first + 1);
            }
            Z3_sort numeral_sort = Z3_get_sort(ctx, numeral);
            if (Z3_get_sort_kind(ctx, numeral_sort) != Z3_BV_SORT
                || Z3_get_bv_sort_size(ctx, numeral_sort) != selected_width)
                  return false;
            dist_wide_uint_t bits;
            if (!dist_wide_uint_t::from_numeral(ctx, numeral, bits))
                  return false;
            for (unsigned bit = 0; bit < selected_width; ++bit) {
                  unsigned position = low + bit;
                  if (fixed[position] && value[position] != bits.bit(bit))
                        return false;
                  fixed[position] = true;
                  value[position] = bits.bit(bit);
            }
            saw_constraint = true;
      }
      if (!saw_constraint) return false;

      dist_wide_uint_t free_space;
      unsigned free_bits = 0;
      for (unsigned bit = 0; bit < width; ++bit)
            if (!fixed[bit]) free_space.set_bit(free_bits++);
      dist_wide_uint_t draw = dist_wide_uint_t::uniform_below(
            rng, dist_wide_uint_t::add(free_space,
                                       dist_wide_uint_t::from_u64(1)));
      dist_wide_uint_t result;
      unsigned free_index = 0;
      for (unsigned bit = 0; bit < width; ++bit) {
            bool one = fixed[bit] ? value[bit] : draw.bit(free_index++);
            if (one) result.set_bit(bit);
      }
      sample = result.numeral(ctx, width);
      return sample != nullptr;
}

/* Sample a wide scalar uniformly from a bounded union of feasible intervals.
 * Dense domains use exact uniform rejection; sparse domains use boundary
 * counting. ponytail: cap boundary work and rejection; use exact counting to
 * extend sparse domains beyond these ceilings. */
static wide_interval_sampling_t z3_sample_wide_single_var_intervals_(Z3_context ctx,
                                                                      Z3_solver base,
                                                                      Z3_ast var,
                                                                      unsigned width,
                                                                      z3_rng_stream_t&rng,
                                                                      Z3_ast&sample,
                                                                      Z3_ast isolated_factor = nullptr,
                                                                      const z3_t1_hull_plan_t*cached_hull = nullptr,
                                                                      z3_t1_hull_plan_t*capture_hull = nullptr,
                                                                      bool*used_cached_hull = nullptr)
{
      typedef dist_wide_uint_t big;
      sample = nullptr;
      if (used_cached_hull) *used_cached_hull = false;
      if (width == 0 || width > WIDE_INTERVAL_MAX_WIDTH)
            return WIDE_INTERVAL_NOT_APPLICABLE;

      Z3_ast formula = isolated_factor;
      if (!formula && !z3_isolated_subject_factor_(ctx, base, var, formula))
            return WIDE_INTERVAL_NOT_APPLICABLE;
      if (z3_sample_isolated_bit_cube_(ctx, formula, var, width, rng,
                                       sample))
            return WIDE_INTERVAL_SAMPLED;
      if (Z3_get_bool_value(ctx, formula) == Z3_L_TRUE) {
            big domain;
            domain.set_bit(width);
            sample = big::uniform_below(rng, domain).numeral(ctx, width);
            return sample ? WIDE_INTERVAL_SAMPLED
                           : WIDE_INTERVAL_INDETERMINATE;
      }
      Z3_solver outside = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, outside);
      Z3_solver_assert(ctx, outside, Z3_mk_not(ctx, formula));
	/* The isolated factor alone decides which values of VAR extend to a
	 * full solution, so query a solver that holds only the factor instead
	 * of the whole problem in BASE. */
      Z3_solver inside = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, inside);
      Z3_solver_assert(ctx, inside, formula);

      big power;
      power.set_bit(width);
      const big one = big::from_u64(1);
      const big maximum = big::sub(power, one);
      static const size_t BOUNDARY_QUERY_CAP = 131072;
      size_t boundary_queries = 0;
      auto exists_in = [&](Z3_solver solver, const big&lo,
                           const big&hi) -> Z3_lbool {
            if (big::cmp(lo, hi) > 0) return Z3_L_FALSE;
            if (boundary_queries == BOUNDARY_QUERY_CAP) return Z3_L_UNDEF;
            ++boundary_queries;
            Z3_ast bounds[2] = {
                  Z3_mk_bvuge(ctx, var, lo.numeral(ctx, width)),
                  Z3_mk_bvule(ctx, var, hi.numeral(ctx, width))};
            Z3_ast range = Z3_mk_and(ctx, 2, bounds);
            Z3_solver_push(ctx, solver);
            Z3_solver_assert(ctx, solver, range);
            Z3_lbool result = Z3_solver_check(ctx, solver);
            Z3_solver_pop(ctx, solver, 1);
            return result;
      };
	// Is VALUE legal? The factor mentions only VAR, so evaluating it at a
	// numeral usually gives true or false without a solver search.
      z3_ground_eval_t ground(ctx, formula, var);
      auto legal = [&](Z3_ast value) -> Z3_lbool {
            Z3_lbool known = ground.eval(value);
            if (known != Z3_L_UNDEF) return known;
            Z3_ast eq = Z3_mk_eq(ctx, var, value);
            return Z3_solver_check_assumptions(ctx, inside, 1, &eq);
      };
	// Uniform proposals over [FIRST, FIRST+SPAN); the first legal one is
	// uniform over the legal values in that range.
      auto rejection_sample_in = [&](size_t attempts, const big&first,
                                     const big&span) -> Z3_lbool {
            for (size_t i = 0; i < attempts; ++i) {
                  big candidate = big::add(first, big::uniform_below(rng, span));
                  Z3_ast value = candidate.numeral(ctx, width);
                  Z3_lbool result = legal(value);
                  if (result == Z3_L_TRUE) {
                        sample = value;
                        return result;
                  }
                  if (result == Z3_L_UNDEF) return result;
            }
            return Z3_L_FALSE;
      };
      auto rejection_sample = [&](size_t attempts) -> Z3_lbool {
            return rejection_sample_in(attempts, big(), power);
      };
      auto finish = [&](wide_interval_sampling_t result) {
            Z3_solver_dec_ref(ctx, outside);
            Z3_solver_dec_ref(ctx, inside);
            return result;
      };

      // The first satisfying proposal from a uniform full-domain stream is
      // uniform over legal values. This avoids walking dense periodic domains.
      Z3_lbool proposal = rejection_sample(64);
      if (proposal == Z3_L_TRUE)
            return finish(WIDE_INTERVAL_SAMPLED);
      if (proposal == Z3_L_UNDEF)
            return finish(WIDE_INTERVAL_INDETERMINATE);
      auto recover_after_boundary_search = [&]() {
            Z3_lbool result = rejection_sample(65536);
            if (result == Z3_L_TRUE)
                  return finish(WIDE_INTERVAL_SAMPLED);
            return finish(WIDE_INTERVAL_INDETERMINATE);
      };

	// Narrow proposals to the hull [low, high] of the legal values, found
	// by binary search; strided or clustered domains are then dense enough
	// for rejection, which walking every interval would not be.
      auto bound = [&](bool lowest, big&out) -> Z3_lbool {
            big lo, hi = maximum;
            while (big::cmp(lo, hi) < 0) {
                  big mid = big::shift_right_one(big::add(lo, hi));
                  Z3_lbool r = lowest ? exists_in(inside, big(), mid)
                                      : exists_in(inside, big::add(mid, one), maximum);
                  if (r == Z3_L_UNDEF) return r;
                  if ((r == Z3_L_TRUE) == lowest) hi = mid;
                  else lo = big::add(mid, one);
            }
            out = lo;
            return Z3_L_TRUE;
      };
      big low, high;
      const bool cached_hull_valid = cached_hull && cached_hull->valid
            && width <= 32 && cached_hull->low <= cached_hull->high
            && cached_hull->high < (UINT64_C(1) << width)
            && cached_hull->boundary_queries <= BOUNDARY_QUERY_CAP;
      if (cached_hull_valid) {
            low = big::from_u64(cached_hull->low);
            high = big::from_u64(cached_hull->high);
            // Preserve the later exact-search cap after skipping this proof.
            boundary_queries = cached_hull->boundary_queries;
            if (used_cached_hull) *used_cached_hull = true;
      } else {
            if (bound(true, low) == Z3_L_UNDEF
                || bound(false, high) == Z3_L_UNDEF)
                  return recover_after_boundary_search();
            if (big::cmp(low, high) > 0)    // no legal value at all
                  return finish(WIDE_INTERVAL_NOT_APPLICABLE);
            if (capture_hull && width <= 32) {
                  capture_hull->valid = true;
                  capture_hull->low = low.low64();
                  capture_hull->high = high.low64();
                  capture_hull->boundary_queries = boundary_queries;
            }
      }
      if (big::cmp(low, high) > 0)
            return finish(WIDE_INTERVAL_NOT_APPLICABLE);
      Z3_lbool hull = rejection_sample_in(4096, low,
            big::add(big::sub(high, low), one));
      if (hull == Z3_L_TRUE)
            return finish(WIDE_INTERVAL_SAMPLED);
      if (hull == Z3_L_UNDEF)
            return finish(WIDE_INTERVAL_INDETERMINATE);

      struct interval_t { big first, last; };
      vector<interval_t> intervals;
      big total;
      big cursor = low;
      for (;;) {
            Z3_lbool any = exists_in(inside, cursor, maximum);
            if (any == Z3_L_FALSE) break;
            if (any == Z3_L_UNDEF) return recover_after_boundary_search();

            big lo = cursor, hi = maximum;
            while (big::cmp(lo, hi) < 0) {
                  big mid = big::shift_right_one(big::add(lo, hi));
                  Z3_lbool left = exists_in(inside, cursor, mid);
                  if (left == Z3_L_UNDEF) return recover_after_boundary_search();
                  if (left == Z3_L_TRUE) hi = mid;
                  else lo = big::add(mid, one);
            }
            big first = lo;

            Z3_lbool hole = exists_in(outside, first, maximum);
            if (hole == Z3_L_UNDEF) return recover_after_boundary_search();
            big last = maximum;
            if (hole == Z3_L_TRUE) {
                  lo = first;
                  hi = maximum;
                  while (big::cmp(lo, hi) < 0) {
                        big mid = big::shift_right_one(big::add(lo, hi));
                        Z3_lbool left = exists_in(outside, first, mid);
                        if (left == Z3_L_UNDEF) return recover_after_boundary_search();
                        if (left == Z3_L_TRUE) hi = mid;
                        else lo = big::add(mid, one);
                  }
                  if (big::cmp(lo, first) <= 0)
                        return finish(WIDE_INTERVAL_INDETERMINATE);
                  last = big::sub(lo, one);
            }

            intervals.push_back({first, last});
            total = big::add(total,
                  big::add(big::sub(last, first), one));
            if (big::cmp(last, maximum) == 0) break;
            cursor = big::add(last, one);
      }
      Z3_solver_dec_ref(ctx, outside);
      Z3_solver_dec_ref(ctx, inside);
      if (intervals.empty() || total.zero())
            return WIDE_INTERVAL_NOT_APPLICABLE;

      big ticket = big::uniform_below(rng, total);
      for (const auto&interval : intervals) {
            big count = big::add(big::sub(interval.last, interval.first), one);
            if (big::cmp(ticket, count) < 0) {
                  big selected = big::add(interval.first, ticket);
                  sample = selected.numeral(ctx, width);
                  return sample ? WIDE_INTERVAL_SAMPLED
                                : WIDE_INTERVAL_INDETERMINATE;
            }
            ticket = big::sub(ticket, count);
      }
      return WIDE_INTERVAL_INDETERMINATE;
}

/* Exact dist sampling for items wider than 64 bits (IEEE 1800-2017 18.5.4,
 * 1800-2023 18.5.3), with the same semantics as the <=64-bit path: choose a
 * feasible item in proportion to its aggregate weight (w per value for :=,
 * w for :/), then a value uniformly among the item's feasible values. A value
 * is drawn uniformly over the item range and kept when feasible; after
 * bounded misses the item's feasible values are enumerated with blocking
 * clauses and one is drawn uniformly, which preserves the item ticket and the
 * exact distribution. A feasible set too large to enumerate is reported as
 * indeterminate; the caller then fails loudly instead of approximating. */
static bool z3_resolve_dist_exact_wide(Z3_context ctx, Z3_solver base,
				       Z3_optimize opt,
				       const Z3Builder::DistSpec&spec,
				       z3_rng_stream_t&rng, uint64_t&chosen,
				       bool require_complete_ranges,
				       bool validate_only,
				       bool*indeterminate)
{
      typedef dist_wide_uint_t big;
      auto unsupported = [&]() -> bool {
	    if (indeterminate) *indeterminate = true;
	    return false;
      };
	// The joint-distribution tuple paths carry 64-bit subject values.
      if (require_complete_ranges) return unsupported();
      Z3_lbool full = Z3_solver_check(ctx, base);
      if (full == Z3_L_UNDEF) return unsupported();
      if (full == Z3_L_FALSE) return false;

      Z3_sort subject_sort = Z3_get_sort(ctx, spec.subject);
      if (Z3_get_sort_kind(ctx, subject_sort) != Z3_BV_SORT)
	    return unsupported();
      unsigned physical_width = Z3_get_bv_sort_size(ctx, subject_sort);

      auto power2 = [](unsigned n) { big r; r.set_bit(n); return r; };
      auto subject_coordinate = [&](const Z3Builder::DistBranch&br) -> Z3_ast {
	    Z3_ast sx = spec.subject;
	    if (physical_width < br.value_width)
		  sx = br.comparison_signed
			? Z3_mk_sign_ext(ctx, br.value_width - physical_width, sx)
			: Z3_mk_zero_ext(ctx, br.value_width - physical_width, sx);
	    if (br.comparison_signed)
		  sx = Z3_mk_bvxor(ctx, sx,
			power2(br.value_width - 1).numeral(ctx, br.value_width));
	    return sx;
      };
      auto range_ast = [&](const Z3Builder::DistBranch&br, const big&lo,
			   const big&hi) -> Z3_ast {
	    Z3_ast sx = subject_coordinate(br);
	    Z3_ast bounds[2] = {
		  Z3_mk_bvuge(ctx, sx, lo.numeral(ctx, br.value_width)),
		  Z3_mk_bvule(ctx, sx, hi.numeral(ctx, br.value_width))};
	    return Z3_mk_and(ctx, 2, bounds);
      };
      auto pin_ast = [&](const Z3Builder::DistBranch&br, const big&coord) {
	    return Z3_mk_eq(ctx, subject_coordinate(br),
			    coord.numeral(ctx, br.value_width));
      };
      auto commit = [&](const Z3Builder::DistBranch&br, const big&coord) {
	    Z3_ast pin = pin_ast(br, coord);
	    Z3_solver_assert(ctx, base, pin);
	    Z3_optimize_assert(ctx, opt, pin);
	    big value = coord;
	    if (br.comparison_signed) {
		  big sign = power2(br.value_width - 1);
		  value = big::cmp(coord, sign) >= 0 ? big::sub(coord, sign)
			: big::add(coord, sign);
	    }
	    chosen = value.low64();
	    return true;
      };

      struct item_t {
	    const Z3Builder::DistBranch*br;
	    big first, last, weight;
      };
      vector<item_t> items;
      for (const auto&br : spec.branches) {
	    if (!br.weight) continue;
	    if (br.value_width == 0 || physical_width > br.value_width)
		  return unsupported();
	    big first, last;
	    if (br.value_width > 64) {
		  if (!big::from_numeral(ctx, br.wide_lo, first)
		      || !big::from_numeral(ctx, br.wide_hi, last))
			return unsupported();
	    } else {
		  uint64_t lo = br.lo, hi = br.is_range ? br.hi : br.lo;
		  if (!br.is_range && br.comparison_signed)
			lo = hi = lo ^ ((uint64_t)1 << (br.value_width - 1));
		  first = big::from_u64(lo);
		  last = big::from_u64(hi);
	    }
	    if (big::cmp(last, first) < 0) continue;
	    big declared_span = big::add(big::sub(last, first), big::from_u64(1));
	      // Clip to the subject's representable image, as the narrow path does.
	    big image_lo, image_hi;
	    if (br.comparison_signed) {
		  big center = power2(br.value_width - 1);
		  big half = power2(physical_width - 1);
		  image_lo = big::sub(center, half);
		  image_hi = big::sub(big::add(center, half), big::from_u64(1));
	    } else {
		  image_hi = big::sub(power2(physical_width), big::from_u64(1));
	    }
	    if (big::cmp(first, image_lo) < 0) first = image_lo;
	    if (big::cmp(last, image_hi) > 0) last = image_hi;
	    if (big::cmp(first, last) > 0) continue;
	    big weight = big::from_u64(br.weight);
	    if (br.is_range && br.range_weight_per_value)
		  weight = big::mul_small(declared_span, br.weight);

	    Z3_solver_push(ctx, base);
	    Z3_solver_assert(ctx, base, range_ast(br, first, last));
	    Z3_lbool any = Z3_solver_check(ctx, base);
	    Z3_solver_pop(ctx, base, 1);
	    if (any == Z3_L_UNDEF) return unsupported();
	    if (any == Z3_L_FALSE) continue;
	    items.push_back({&br, first, last, weight});
      }
      if (items.empty()) return false;
      if (validate_only) return true;

      static const size_t WIDE_DIST_ENUM_CAP = 16384;
      while (!items.empty()) {
	    big total;
	    for (const auto&item : items) total = big::add(total, item.weight);
	    big ticket = big::uniform_below(rng, total);
	    size_t selected = items.size() - 1;
	    for (size_t i = 0; i < items.size(); ++i) {
		  if (big::cmp(ticket, items[i].weight) < 0) {
			selected = i;
			break;
		  }
		  ticket = big::sub(ticket, items[i].weight);
	    }
	    const item_t&item = items[selected];
	    const Z3Builder::DistBranch&br = *item.br;
	    big span = big::add(big::sub(item.last, item.first), big::from_u64(1));
	    for (unsigned attempt = 0; attempt < 64; ++attempt) {
		  big coord = big::add(item.first, big::uniform_below(rng, span));
		  Z3_ast pin = pin_ast(br, coord);
		  Z3_lbool feasible = Z3_solver_check_assumptions(ctx, base, 1, &pin);
		  if (feasible == Z3_L_UNDEF) return unsupported();
		  if (feasible == Z3_L_TRUE) return commit(br, coord);
	    }
	      // Same item ticket: enumerate its feasible values exactly.
	    vector<big> values;
	    Z3_solver_push(ctx, base);
	    Z3_solver_assert(ctx, base, range_ast(br, item.first, item.last));
	    Z3_ast coordinate = subject_coordinate(br);
	    for (;;) {
		  Z3_lbool more = Z3_solver_check(ctx, base);
		  if (more == Z3_L_UNDEF || values.size() == WIDE_DIST_ENUM_CAP) {
			Z3_solver_pop(ctx, base, 1);
			return unsupported();
		  }
		  if (more == Z3_L_FALSE) break;
		  Z3_model model = Z3_solver_get_model(ctx, base);
		  Z3_model_inc_ref(ctx, model);
		  Z3_ast value = nullptr;
		  bool ok = Z3_model_eval(ctx, model, coordinate, true, &value);
		  big found;
		  ok = ok && big::from_numeral(ctx, value, found);
		  Z3_model_dec_ref(ctx, model);
		  if (!ok) {
			Z3_solver_pop(ctx, base, 1);
			return unsupported();
		  }
		  values.push_back(found);
		  Z3_solver_assert(ctx, base, Z3_mk_not(ctx, pin_ast(br, found)));
	    }
	    Z3_solver_pop(ctx, base, 1);
	    if (values.empty()) {
		  items.erase(items.begin() + selected);
		  continue;
	    }
	    return commit(br, values.size() == 1 ? values.front()
			  : values[rng.uniform_index(values.size())]);
      }
      return false;
}

static bool z3_resolve_dist_exact_core(Z3_context ctx, Z3_solver base,
                                   Z3_optimize opt,
                                   const Z3Builder::DistSpec& spec,
				   z3_rng_stream_t& rng,
                                   uint64_t& chosen,
                                   bool require_complete_ranges = false,
                                   bool validate_only = false,
                                   bool*indeterminate = nullptr,
                                   z3_t1_cached_plan_t*capture = nullptr)
{
      if (indeterminate) *indeterminate = false;
      for (const auto&br : spec.branches)
	    if (br.weight && br.value_width > 64)
		  return z3_resolve_dist_exact_wide(ctx, base, opt, spec, rng,
						    chosen, require_complete_ranges,
						    validate_only, indeterminate);
      static const uint64_t RANGE_EXPAND_CAP = 512;
      auto candidate_pin = [&](uint64_t v, unsigned vw,
			       bool comparison_signed) -> Z3_ast {
	      // Match the same self-determined sizing used by the hard branch
	      // clauses above. Pinning at the subject width would truncate an
	      // impossible unsized value (for example 2 for a one-bit Boolean
	      // subject) and leak that branch's weight into a different feasible
	      // value. The parser supplies the branch comparison width so typed
	      // narrow negatives and signed ranges retain their extension.
	    Z3_ast sx = spec.subject;
	    Z3_sort subject_sort = Z3_get_sort(ctx, sx);
	    unsigned physical_width = Z3_get_bv_sort_size(ctx, subject_sort);
	    if (physical_width > vw)
		  sx = Z3_mk_extract(ctx, vw - 1, 0, sx);
	    else if (physical_width < vw) {
		  unsigned extension = vw - physical_width;
		  sx = comparison_signed
			? Z3_mk_sign_ext(ctx, extension, sx)
			: Z3_mk_zero_ext(ctx, extension, sx);
	    }
	    Z3_ast cv = Z3_mk_unsigned_int64(ctx, v,
				       Z3_mk_bv_sort(ctx, vw));
	    return Z3_mk_eq(ctx, sx, cv);
      };

      if (spec.requires_large_exact) {
            /* Set once the subject is known; tried the first time the exact
               interval/coupled paths give up. See rejection_draw below. */
            std::function<bool()> rejection_draw;
            bool rejection_tried = false;
            const bool has_legacy_range_weight = spec.legacy_range_weights
                  && any_of(spec.branches.begin(), spec.branches.end(),
                        [](const Z3Builder::DistBranch&br) {
                              return br.is_range;
                        });
            auto unsupported = [&]() -> bool {
                  if (rejection_draw && !rejection_tried) {
                        rejection_tried = true;
                        if (rejection_draw()) return true;
                  }
                  if (indeterminate) *indeterminate = true;
                  return false;
            };
            if (!spec.exact_supported || spec.width == 0 || spec.width > 64)
                  return unsupported();
            Z3_lbool full = Z3_solver_check(ctx, base);
            if (full == Z3_L_UNDEF) return unsupported();
            if (full == Z3_L_FALSE) return false;

            Z3_ast sampling_subject = spec.subject;
            Z3_ast factor = nullptr;
            bool coupled_projection = false;
            if (z3_direct_constant_(ctx, spec.subject)) {
                  if (!z3_isolated_subject_factor_(ctx, base, spec.subject,
                                                   factor))
                        coupled_projection = true;
            } else {
                  Z3_sort subject_sort = Z3_get_sort(ctx, spec.subject);
                  if (Z3_get_sort_kind(ctx, subject_sort) != Z3_BV_SORT
                      || Z3_get_bv_sort_size(ctx, subject_sort) > 64)
                        return unsupported();
                  Z3_model model = Z3_solver_get_model(ctx, base);
                  Z3_model_inc_ref(ctx, model);
                  uint64_t singleton_value = 0;
                  bool value_ok = z3_eval_uint64(ctx, model, spec.subject,
                                                 singleton_value);
                  Z3_model_dec_ref(ctx, model);
                  if (!value_ok) return unsupported();
                  Z3_ast value = Z3_mk_unsigned_int64(ctx, singleton_value,
                                                      subject_sort);
                  Z3_ast different = Z3_mk_not(ctx,
                        Z3_mk_eq(ctx, spec.subject, value));
                  Z3_solver_push(ctx, base);
                  Z3_solver_assert(ctx, base, different);
                  Z3_lbool another = Z3_solver_check(ctx, base);
                  Z3_solver_pop(ctx, base, 1);
                  if (another != Z3_L_FALSE) return unsupported();

                  sampling_subject = Z3_mk_fresh_const(ctx,
                        "dist_singleton_subject", subject_sort);
                  factor = Z3_mk_eq(ctx, sampling_subject, value);
            }

            Z3_solver positive = nullptr;
            Z3_solver negative = nullptr;
            if (!coupled_projection) {
                  positive = Z3_mk_simple_solver(ctx);
                  Z3_solver_inc_ref(ctx, positive);
                  negative = Z3_mk_simple_solver(ctx);
                  Z3_solver_inc_ref(ctx, negative);
                  Z3_solver_assert(ctx, positive, factor);
                  Z3_solver_assert(ctx, negative, Z3_mk_not(ctx, factor));
            }
            unsigned physical_width = Z3_get_bv_sort_size(ctx,
                  Z3_get_sort(ctx, sampling_subject));
            auto finish = [&](bool result) -> bool {
                  if (negative) Z3_solver_dec_ref(ctx, negative);
                  if (positive) Z3_solver_dec_ref(ctx, positive);
                  return result;
            };
            /* Large ranges (`base_addr dist { [0:15] :/ 1,
               [16:32'hfffffff0] :/ 2, ... }' with `!base_addr[0]'): choose
               an item by its declared weight among the items that still
               contain a feasible value, then draw a value uniformly inside it
               until one is jointly feasible. This is the same item-then-value
               semantics as the small-span path below, without enumerating the
               item. Giving up after a run of misses (sparse feasible set)
               falls through to the bounded exact paths. */
            rejection_draw = [&]() -> bool {
                  if (validate_only || require_complete_ranges) return false;
                  struct DrawItem {
                        const Z3Builder::DistBranch* branch;
                        uint64_t first;
                        uint64_t last;
                        uint64_t sample_first;
                        dist_wide_uint_t declared_span;
                        dist_wide_uint_t weight;
                  };
                  vector<DrawItem> draws;
                  for (const auto&br : spec.branches) {
                        if (!br.weight) continue;
                        if (br.value_width == 0 || br.value_width > 64
                            || physical_width > br.value_width
                            || br.comparison_signed) return false;
                        dist_wide_uint_t span = dist_wide_uint_t::from_u64(1);
                        uint64_t first = br.lo;
                        uint64_t last = br.is_range ? br.hi : br.lo;
                        if (br.is_range) {
                              if (br.hi < br.lo) continue;
                              span = dist_wide_uint_t::add(
                                    dist_wide_uint_t::from_u64(br.hi - br.lo),
                                    dist_wide_uint_t::from_u64(1));
                        }
                        uint64_t sample_first = first;
                        dist_wide_uint_t declared_span = span;
                        dist_wide_uint_t weight =
                              dist_wide_uint_t::from_u64(br.weight);
                        if (br.range_weight_per_value) {
                              weight = dist_wide_uint_t::mul_small(
                                    span, br.weight);
                        }
                        uint64_t image_hi = physical_width == 64 ? UINT64_MAX
                              : (((uint64_t)1 << physical_width) - 1);
                        if (last > image_hi) last = image_hi;
                        if (first > last) continue;
                        draws.push_back({&br, first, last, sample_first,
                                         declared_span, weight});
                  }
                  auto range_feasible = [&](const DrawItem&item) -> Z3_lbool {
                        Z3_sort sort = Z3_mk_bv_sort(ctx,
                              item.branch->value_width);
                        Z3_ast sx = spec.subject;
                        unsigned sw = Z3_get_bv_sort_size(ctx,
                              Z3_get_sort(ctx, sx));
                        if (sw < item.branch->value_width)
                              sx = Z3_mk_zero_ext(ctx,
                                    item.branch->value_width - sw, sx);
                        Z3_ast bounds[2] = {
                              Z3_mk_bvuge(ctx, sx,
                                    Z3_mk_unsigned_int64(ctx, item.first, sort)),
                              Z3_mk_bvule(ctx, sx,
                                    Z3_mk_unsigned_int64(ctx, item.last, sort))};
                        Z3_ast range = Z3_mk_and(ctx, 2, bounds);
                        return Z3_solver_check_assumptions(ctx, base, 1, &range);
                  };
                  static const unsigned DRAW_TRIALS = 256;
                  unsigned legacy_rejected_trials = 0;
                  while (!draws.empty()) {
                        dist_wide_uint_t total;
                        for (const auto&item : draws)
                              total = dist_wide_uint_t::add(total, item.weight);
                        dist_wide_uint_t ticket =
                              dist_wide_uint_t::uniform_below(rng, total);
                        size_t idx = draws.size() - 1;
                        for (size_t i = 0; i < draws.size(); ++i) {
                              if (dist_wide_uint_t::cmp(
                                      ticket, draws[i].weight) < 0) {
                                    idx = i;
                                    break;
                              }
                              ticket = dist_wide_uint_t::sub(
                                    ticket, draws[i].weight);
                        }
                        const DrawItem item = draws[idx];
                        Z3_lbool any = range_feasible(item);
                        if (any == Z3_L_UNDEF) return false;
                        if (any == Z3_L_FALSE) {
                              draws.erase(draws.begin() + idx);
                              continue;
                        }
                        uint64_t sample_first = has_legacy_range_weight
                              ? item.sample_first : item.first;
                        dist_wide_uint_t span = has_legacy_range_weight
                              ? item.declared_span
                              : dist_wide_uint_t::add(
                                    dist_wide_uint_t::from_u64(
                                          item.last - item.first),
                                    dist_wide_uint_t::from_u64(1));
                        unsigned item_trials = has_legacy_range_weight
                              ? 1 : DRAW_TRIALS;
                        for (unsigned trial = 0; trial < item_trials; ++trial) {
                              dist_wide_uint_t offset = span.bit_length() <= 1
                                    ? dist_wide_uint_t()
                                    : dist_wide_uint_t::uniform_below(rng, span);
                              dist_wide_uint_t coordinate_wide =
                                    dist_wide_uint_t::add(
                                          dist_wide_uint_t::from_u64(sample_first),
                                          offset);
                              uint64_t image_hi = physical_width == 64
                                    ? UINT64_MAX
                                    : (((uint64_t)1 << physical_width) - 1);
                              if (has_legacy_range_weight
                                  && dist_wide_uint_t::cmp(coordinate_wide,
                                        dist_wide_uint_t::from_u64(image_hi)) > 0)
                                    continue;
                              uint64_t coordinate = coordinate_wide.low64();
                              Z3_ast pin = candidate_pin(coordinate,
                                    item.branch->value_width, false);
                              Z3_lbool feasible = Z3_solver_check_assumptions(
                                    ctx, base, 1, &pin);
                              if (feasible == Z3_L_UNDEF) return false;
                              if (feasible != Z3_L_TRUE) continue;
                              Z3_solver_assert(ctx, base, pin);
                              Z3_optimize_assert(ctx, opt, pin);
                              chosen = coordinate;
                              return true;
                        }
                        if (has_legacy_range_weight) {
                              if (++legacy_rejected_trials >= DRAW_TRIALS)
                                    return false;
                              continue;
                        }
                        return false;
                  }
                  return false;
            };

            /* Cheapest first: unless the feasible set is sparse, a few draws
               succeed, where the interval search below spends hundreds of
               solver calls per sample. */
            rejection_tried = true;
            if (rejection_draw()) return finish(true);
            auto subject_coordinate = [&](const Z3Builder::DistBranch&br)
                  -> Z3_ast {
                  Z3_ast sx = sampling_subject;
                  if (physical_width < br.value_width)
                        sx = br.comparison_signed
                              ? Z3_mk_sign_ext(ctx,
                                    br.value_width - physical_width, sx)
                              : Z3_mk_zero_ext(ctx,
                                    br.value_width - physical_width, sx);
                  if (br.comparison_signed) {
                        uint64_t sign = (uint64_t)1 << (br.value_width - 1);
                        Z3_ast sign_ast = Z3_mk_unsigned_int64(ctx, sign,
                              Z3_mk_bv_sort(ctx, br.value_width));
                        sx = Z3_mk_bvxor(ctx, sx, sign_ast);
                  }
                  return sx;
            };
            auto exists_in = [&](Z3_solver solver,
                                 const Z3Builder::DistBranch&br,
                                 uint64_t lo, uint64_t hi) -> Z3_lbool {
                  if (lo > hi) return Z3_L_FALSE;
                  Z3_ast sx = subject_coordinate(br);
                  Z3_sort sort = Z3_mk_bv_sort(ctx, br.value_width);
                  Z3_ast low = Z3_mk_unsigned_int64(ctx, lo, sort);
                  Z3_ast high = Z3_mk_unsigned_int64(ctx, hi, sort);
                  Z3_ast bounds[2] = {Z3_mk_bvuge(ctx, sx, low),
                                      Z3_mk_bvule(ctx, sx, high)};
                  Z3_ast range = Z3_mk_and(ctx, 2, bounds);
                  Z3_solver_push(ctx, solver);
                  Z3_solver_assert(ctx, solver, range);
                  Z3_lbool result = Z3_solver_check(ctx, solver);
                  Z3_solver_pop(ctx, solver, 1);
                  return result;
            };

            // For large coupled ranges, select an item among the remaining
            // positive-weight branches, prove its range is feasible, then
            // rejection-sample uniformly within that item. Remove only items
            // proven infeasible and redraw by aggregate weight; this is
            // equivalent to choosing among feasible items by weight. A
            // bounded sampling miss enumerates only the selected item, so it
            // preserves that ticket and exactness. This path is limited to
            // unsigned direct subjects and ranges that the exhaustive
            // coupled path can already represent.
            static const uint64_t COUPLED_DIST_ENUM_CAP = 16384;
            if (coupled_projection && !validate_only
                && !require_complete_ranges) {
                  struct FastItem {
                        const Z3Builder::DistBranch* branch;
                        uint64_t first;
                        uint64_t last;
                        uint64_t aggregate_weight;
                  };
                  vector<FastItem> fast_items;
                  uint64_t fast_weight_bound = 0;
                  uint64_t fast_total_span = 0;
                  bool fast_eligible = true;
                  for (const auto&fast_branch : spec.branches) {
                        if (!fast_branch.weight) continue;
                        if (fast_branch.value_width == 0
                            || fast_branch.value_width > 64
                            || physical_width > fast_branch.value_width
                            || fast_branch.comparison_signed) {
                              fast_eligible = false;
                              break;
                        }
                        uint64_t declared_span = 1;
                        if (fast_branch.is_range) {
                              if (fast_branch.hi < fast_branch.lo) continue;
                              declared_span = fast_branch.hi
                                    - fast_branch.lo + 1;
                              if (!declared_span) {
                                    fast_eligible = false;
                                    break;
                              }
                        }
                        uint64_t fast_weight =
                              (uint64_t)fast_branch.weight;
                        if (fast_branch.range_weight_per_value) {
                              if (declared_span
                                  > UINT64_MAX / fast_weight) {
                                    fast_eligible = false;
                                    break;
                              }
                              fast_weight *= declared_span;
                        }
                        uint64_t first = fast_branch.lo;
                        uint64_t last = fast_branch.is_range
                              ? fast_branch.hi : fast_branch.lo;
                        uint64_t image_hi = physical_width == 64
                              ? UINT64_MAX
                              : (((uint64_t)1 << physical_width) - 1);
                        if (last > image_hi) last = image_hi;
                        if (first > last) continue;
                        uint64_t span = last - first + 1;
                        if (!span || span > COUPLED_DIST_ENUM_CAP
                            - fast_total_span) {
                              fast_eligible = false;
                              break;
                        }
                        fast_total_span += span;
                        if (fast_weight_bound
                            > UINT64_MAX - fast_weight) {
                              fast_eligible = false;
                              break;
                        }
                        fast_items.push_back({&fast_branch, first, last,
                                              fast_weight});
                        fast_weight_bound += fast_weight;
                  }
                  if (has_legacy_range_weight) fast_eligible = false;
                  if (fast_eligible && !fast_items.empty()
                      && fast_weight_bound) {
                        while (!fast_items.empty()) {
                              uint64_t fast_total_weight = 0;
                              for (const auto&fast_item : fast_items)
                                    fast_total_weight +=
                                          fast_item.aggregate_weight;
                              uint64_t item_ticket =
                                    rng.uniform_u64(fast_total_weight);
                              size_t selected_index = fast_items.size() - 1;
                              for (size_t i = 0; i < fast_items.size(); ++i) {
                                    if (item_ticket
                                        < fast_items[i].aggregate_weight) {
                                          selected_index = i;
                                          break;
                                    }
                                    item_ticket -=
                                          fast_items[i].aggregate_weight;
                              }
                              FastItem fast_selected =
                                    fast_items[selected_index];
                              Z3_lbool fast_active = exists_in(base,
                                    *fast_selected.branch,
                                    fast_selected.first, fast_selected.last);
                              if (fast_active == Z3_L_UNDEF) {
                                    fast_eligible = false;
                                    break;
                              }
                              if (fast_active == Z3_L_FALSE) {
                                    fast_items.erase(fast_items.begin()
                                          + selected_index);
                                    continue;
                              }

                              uint64_t fast_span = fast_selected.last
                                    - fast_selected.first + 1;
                              for (unsigned attempt = 0; attempt < 32;
                                   ++attempt) {
                                    uint64_t coordinate = fast_span == 1
                                          ? fast_selected.first
                                          : fast_selected.first
                                                + rng.uniform_u64(fast_span);
                                    Z3_ast pin = candidate_pin(coordinate,
                                          fast_selected.branch->value_width,
                                          false);
                                    Z3_lbool feasible =
                                          Z3_solver_check_assumptions(
                                                ctx, base, 1, &pin);
                                    if (feasible == Z3_L_UNDEF)
                                          return finish(unsupported());
                                    if (feasible != Z3_L_TRUE) continue;
                                    Z3_solver_assert(ctx, base, pin);
                                    Z3_optimize_assert(ctx, opt, pin);
                                    chosen = coordinate;
                                    return finish(true);
                              }

                              // Keep the same item ticket for exact fallback.
                              vector<uint64_t> fast_values;
                              for (uint64_t coordinate = fast_selected.first;;
                                   ++coordinate) {
                                    Z3_ast pin = candidate_pin(coordinate,
                                          fast_selected.branch->value_width,
                                          false);
                                    Z3_lbool feasible =
                                          Z3_solver_check_assumptions(
                                                ctx, base, 1, &pin);
                                    if (feasible == Z3_L_UNDEF)
                                          return finish(unsupported());
                                    if (feasible == Z3_L_TRUE)
                                          fast_values.push_back(coordinate);
                                    if (coordinate == fast_selected.last) break;
                              }
                              if (!fast_values.empty()) {
                                    uint64_t coordinate =
                                          fast_values.size() == 1
                                                ? fast_values.front()
                                                : fast_values[rng.uniform_index(
                                                      fast_values.size())];
                                    Z3_ast pin = candidate_pin(coordinate,
                                          fast_selected.branch->value_width,
                                          false);
                                    Z3_solver_assert(ctx, base, pin);
                                    Z3_optimize_assert(ctx, opt, pin);
                                    chosen = coordinate;
                                    return finish(true);
                              }
                              fast_eligible = false;
                              break;
                        }
                        if (fast_eligible && fast_items.empty())
                              return finish(false);
                  }
            }

            struct ExactInterval { uint64_t lo, hi; };
            struct ExactItem {
                  uint64_t aggregate_weight;
                  uint64_t specified_weight;
                  uint64_t declared_span;
                  uint64_t feasible_count;
                  bool is_range;
                  bool range_weight_per_value;
                  unsigned value_width;
                  bool comparison_signed;
                  vector<ExactInterval> intervals;
            };
            vector<ExactItem> items;
            static const unsigned MAX_EXACT_INTERVALS = 64;
            // With other random fields free, a subject value is feasible if
            // some assignment to those fields completes the whole hard
            // constraint set. Probe that existential projection directly
            // with equality assumptions. Keep this exact path bounded;
            // larger coupled ranges still fail instead of falling back to a
            // biased approximation.
            uint64_t coupled_probe_budget = COUPLED_DIST_ENUM_CAP;
            for (const auto&br : spec.branches) {
                  if (br.value_width == 0 || br.value_width > 64)
                        return finish(unsupported());
                  if (!br.weight) continue;
                  if (physical_width > br.value_width)
                        return finish(unsupported());
                  uint64_t declared_span = 1;
                  if (br.is_range) {
                        if (br.hi < br.lo) continue;
                        declared_span = br.hi - br.lo + 1;
                        if (declared_span == 0) return finish(unsupported());
                  }
                  ExactItem item = {};
                  item.aggregate_weight = (uint64_t)br.weight;
                  item.specified_weight = (uint64_t)br.weight;
                  item.declared_span = declared_span;
                  item.is_range = br.is_range;
                  item.range_weight_per_value = br.range_weight_per_value;
                  item.value_width = br.value_width;
                  item.comparison_signed = br.comparison_signed;
                  if (br.range_weight_per_value && item.aggregate_weight) {
                        if (declared_span
                            > UINT64_MAX / item.aggregate_weight) {
                              if (!spec.legacy_range_weights)
                                    return finish(unsupported());
                        } else {
                              item.aggregate_weight *= declared_span;
                        }
                  }

                  uint64_t first = br.lo;
                  if (!br.is_range && br.comparison_signed)
                        first ^= (uint64_t)1 << (br.value_width - 1);
                  uint64_t image_lo = 0;
                  uint64_t image_hi;
                  if (br.comparison_signed) {
                        uint64_t center = (uint64_t)1
                              << (br.value_width - 1);
                        uint64_t half = (uint64_t)1
                              << (physical_width - 1);
                        image_lo = center - half;
                        image_hi = center + half - 1;
                  } else {
                        image_hi = physical_width == 64 ? UINT64_MAX
                              : ((uint64_t)1 << physical_width) - 1;
                  }
                  uint64_t last = br.is_range ? br.hi : first;
                  if (first < image_lo) first = image_lo;
                  if (last > image_hi) last = image_hi;
                  if (first > last) continue;
                  if (coupled_projection) {
                        // This projection path covers unsigned direct
                        // properties. candidate_pin() applies the branch's
                        // normal zero-extension when an unsized range is
                        // wider than its subject; signed mappings stay on the
                        // proven isolated path.
                        if (br.comparison_signed)
                              return finish(unsupported());
                        uint64_t span = last - first + 1;
                        if (span == 0 || span > coupled_probe_budget)
                              return finish(unsupported());
                        coupled_probe_budget -= span;
                        bool in_run = false;
                        uint64_t run_start = 0;
                        for (uint64_t coordinate = first;; ++coordinate) {
                              Z3_ast pin = candidate_pin(coordinate,
                                    br.value_width, br.comparison_signed);
                              Z3_lbool feasible = Z3_solver_check_assumptions(
                                    ctx, base, 1, &pin);
                              if (feasible == Z3_L_UNDEF)
                                    return finish(unsupported());
                              if (feasible == Z3_L_TRUE) {
                                    if (!in_run) {
                                          run_start = coordinate;
                                          in_run = true;
                                    }
                                    ++item.feasible_count;
                              } else if (in_run) {
                                    item.intervals.push_back(
                                          {run_start, coordinate - 1});
                                    in_run = false;
                              }
                              if (coordinate == last) break;
                        }
                        if (in_run)
                              item.intervals.push_back({run_start, last});
                        if (require_complete_ranges && br.is_range
                            && item.feasible_count != declared_span)
                              return finish(false);
                        if (item.feasible_count && item.aggregate_weight)
                              items.push_back(std::move(item));
                        continue;
                  }
                  uint64_t cur = first;
                  for (;;) {
                        Z3_lbool any = exists_in(positive, br, cur, last);
                        if (any == Z3_L_UNDEF) return finish(unsupported());
                        if (any == Z3_L_FALSE) break;

                        uint64_t left = cur, right = last;
                        while (left < right) {
                              uint64_t mid = left + (right - left) / 2;
                              Z3_lbool found = exists_in(positive, br, cur, mid);
                              if (found == Z3_L_UNDEF) return finish(unsupported());
                              if (found == Z3_L_TRUE) right = mid;
                              else left = mid + 1;
                        }
                        uint64_t start = left;
                        uint64_t end = last;
                        Z3_lbool gap = exists_in(negative, br, start, last);
                        if (gap == Z3_L_UNDEF) return finish(unsupported());
                        if (gap == Z3_L_TRUE) {
                              left = start;
                              right = last;
                              while (left < right) {
                                    uint64_t mid = left + (right - left) / 2;
                                    Z3_lbool found = exists_in(negative, br,
                                                                start, mid);
                                    if (found == Z3_L_UNDEF)
                                          return finish(unsupported());
                                    if (found == Z3_L_TRUE) right = mid;
                                    else left = mid + 1;
                              }
                              if (left == start) return finish(unsupported());
                              end = left - 1;
                        }
                        if (item.intervals.size() == MAX_EXACT_INTERVALS)
                              return finish(unsupported());
                        uint64_t count = end - start + 1;
                        if (count == 0
                            || item.feasible_count > UINT64_MAX - count)
                              return finish(unsupported());
                        item.intervals.push_back({start, end});
                        item.feasible_count += count;
                        if (end == last) break;
                        cur = end + 1;
                  }
                  if (require_complete_ranges && br.is_range
                      && item.feasible_count != declared_span)
                        return finish(false);
                  if (item.feasible_count && item.aggregate_weight)
                        items.push_back(std::move(item));
            }
            if (items.empty()) return finish(false);

            vector<dist_wide_uint_t> weights;
            bool legacy_reweight = false;
            if (spec.legacy_range_weights) {
                  vector<z3_legacy_dist_item_t> legacy_items;
                  legacy_items.reserve(items.size());
                  for (const auto&item : items)
                        legacy_items.push_back({item.specified_weight,
                              item.feasible_count, item.declared_span,
                              item.is_range, item.range_weight_per_value});
                  legacy_reweight = z3_legacy_dist_weights(legacy_items,
                                                           weights);
            }
            size_t selected_index = items.size() - 1;
            if (legacy_reweight) {
                  dist_wide_uint_t total_weight;
                  for (const auto&weight : weights)
                        total_weight = dist_wide_uint_t::add(total_weight,
                                                             weight);
                  if (total_weight.zero()) return finish(false);
                  if (validate_only) return finish(true);

                  dist_wide_uint_t item_ticket =
                        dist_wide_uint_t::uniform_below(rng, total_weight);
                  for (size_t i = 0; i < items.size(); ++i) {
                        if (dist_wide_uint_t::cmp(item_ticket, weights[i]) < 0) {
                              selected_index = i;
                              break;
                        }
                        item_ticket = dist_wide_uint_t::sub(item_ticket,
                                                            weights[i]);
                  }
            } else {
                  uint64_t total_weight = 0;
                  for (const auto&item : items) {
                        if (total_weight > UINT64_MAX - item.aggregate_weight)
                              return finish(unsupported());
                        total_weight += item.aggregate_weight;
                  }
                  if (!total_weight) return finish(false);
                  if (validate_only) return finish(true);

                  uint64_t item_ticket = rng.uniform_u64(total_weight);
                  for (size_t i = 0; i < items.size(); ++i) {
                        if (item_ticket < items[i].aggregate_weight) {
                              selected_index = i;
                              break;
                        }
                        item_ticket -= items[i].aggregate_weight;
                  }
            }
            const ExactItem*selected = &items[selected_index];
            uint64_t value_ticket = selected->feasible_count == 1
                  ? 0 : rng.uniform_u64(selected->feasible_count);
            uint64_t coordinate = selected->intervals.back().hi;
            for (const auto&interval : selected->intervals) {
                  uint64_t count = interval.hi - interval.lo + 1;
                  if (value_ticket < count) {
                        coordinate = interval.lo + value_ticket;
                        break;
                  }
                  value_ticket -= count;
            }
            uint64_t value = coordinate;
            if (selected->comparison_signed)
                  value ^= (uint64_t)1 << (selected->value_width - 1);
            if (selected->value_width < 64)
                  value &= ((uint64_t)1 << selected->value_width) - 1;
            Z3_ast pin = candidate_pin(value, selected->value_width,
                                       selected->comparison_signed);
            Z3_solver_assert(ctx, base, pin);
            Z3_optimize_assert(ctx, opt, pin);
            chosen = value;
            return finish(true);
      }

      struct FeasibleItem {
	    uint64_t aggregate_weight;
	    uint64_t specified_weight;
	    uint64_t declared_span;
	    bool is_range;
	    bool range_weight_per_value;
	    unsigned value_width;
	    bool comparison_signed;
	    vector<uint64_t> values;
      };
      vector<FeasibleItem> items;
      for (const auto& br : spec.branches) {
	    uint64_t span = 1;
	    if (br.is_range) {
		  if (br.hi < br.lo) continue;
		  span = br.hi - br.lo + 1;
		  if (span == 0 || span > RANGE_EXPAND_CAP) {
			static bool warned_expand_cap = false;
			if (!warned_expand_cap) {
			      fprintf(stderr, "Warning: dist range exceeds the "
				      "%llu-member exact-sampling cap; using the "
				      "weighted-soft fallback (further similar "
				      "warnings suppressed).\n",
				      (unsigned long long)RANGE_EXPAND_CAP);
			      warned_expand_cap = true;
			}
                        if (indeterminate) *indeterminate = true;
			return false;
		  }
	    }

	    FeasibleItem item;
	    item.aggregate_weight = (uint64_t)br.weight;
	    item.specified_weight = (uint64_t)br.weight;
	    item.declared_span = span;
	    item.is_range = br.is_range;
	    item.range_weight_per_value = br.range_weight_per_value;
	    item.value_width = br.value_width;
	    item.comparison_signed = br.comparison_signed;
	    if (br.is_range && br.range_weight_per_value) {
		  if (!spec.legacy_range_weights)
			item.aggregate_weight *= span;
		  else if (item.aggregate_weight
			   && span <= UINT64_MAX / item.aggregate_weight)
			item.aggregate_weight *= span;
	    }

	    uint64_t first = br.lo;
	    uint64_t last = br.is_range ? br.hi : br.lo;
	    for (uint64_t coord = first ; coord <= last ; coord += 1) {
		  uint64_t v = coord;
		  if (br.is_range && br.comparison_signed)
			v ^= (uint64_t)1 << (br.value_width - 1);
		  if (br.value_width < 64)
			v &= ((uint64_t)1 << br.value_width) - 1;
		  Z3_ast eq = candidate_pin(v, br.value_width,
					    br.comparison_signed);
		  Z3_solver_push(ctx, base);
		  Z3_solver_assert(ctx, base, eq);
		  Z3_lbool feasible = Z3_solver_check(ctx, base);
		  Z3_solver_pop(ctx, base, 1);
		    /* UNKNOWN is not evidence that this candidate is infeasible.
		     * Continuing would sample a solver-dependent partial feasible
		     * set when another candidate returned SAT. Abandon the exact
		     * enumeration transactionally and let the caller use its
		     * documented fallback instead. */
		  if (feasible == Z3_L_UNDEF) {
                        if (indeterminate) *indeterminate = true;
			return false;
                  }
		  if (feasible == Z3_L_TRUE)
			item.values.push_back(v);
		  if (coord == UINT64_MAX) break;
	    }
            // 2023 18.5.3 explicitly retains the complete range weight after
            // exclusion; 2017 18.5.4 lacks that clarification. The new shared
            // joint subset admits only fully feasible positive-weight ranges.
            if (require_complete_ranges && br.is_range && item.values.size() != span)
                  return false;
	    if (!item.values.empty() && item.aggregate_weight > 0)
		  items.push_back(item);
      }
      if (items.empty()) return false;

      vector<dist_wide_uint_t> weights;
      bool legacy_reweight = false;
      if (spec.legacy_range_weights) {
            vector<z3_legacy_dist_item_t> legacy_items;
            legacy_items.reserve(items.size());
            for (const auto&item : items)
                  legacy_items.push_back({item.specified_weight,
                        (uint64_t)item.values.size(), item.declared_span,
                        item.is_range, item.range_weight_per_value});
            legacy_reweight = z3_legacy_dist_weights(legacy_items, weights);
      }
      size_t item_idx = items.size() - 1;
      if (legacy_reweight) {
            dist_wide_uint_t total = {};
            for (const auto&weight : weights)
                  total = dist_wide_uint_t::add(total, weight);
            if (total.zero()) return false;
            if (capture) {
                  const dist_wide_uint_t max_weight =
                        dist_wide_uint_t::from_u64(UINT64_MAX);
                  bool cacheable = dist_wide_uint_t::cmp(total, max_weight) <= 0;
                  for (const auto&weight : weights)
                        cacheable = cacheable
                              && dist_wide_uint_t::cmp(weight, max_weight) <= 0;
                  capture->weighted = cacheable;
                  capture->total_weight = cacheable ? total.low64() : 0;
                  capture->items.clear();
                  if (cacheable)
                        for (size_t i = 0; i < items.size(); ++i) {
                              z3_t1_weighted_item_t saved;
                              saved.weight = weights[i].low64();
                              saved.values = items[i].values;
                              capture->items.push_back(std::move(saved));
                        }
            }
            if (validate_only) return true;
            dist_wide_uint_t ticket = dist_wide_uint_t::uniform_below(rng, total);
            for (size_t i = 0; i < items.size(); ++i) {
                  if (dist_wide_uint_t::cmp(ticket, weights[i]) < 0) {
                        item_idx = i;
                        break;
                  }
                  ticket = dist_wide_uint_t::sub(ticket, weights[i]);
            }
      } else {
            uint64_t total = 0;
            for (const auto&item : items) {
                  if (item.aggregate_weight > UINT64_MAX - total) {
                        static bool warned_total_overflow = false;
                        if (!warned_total_overflow) {
                              fprintf(stderr, "Warning: dist aggregate item weights exceed "
                                      "the runtime uint64 representation; using the "
                                      "weighted-soft fallback (further similar warnings "
                                      "suppressed).\n");
                              warned_total_overflow = true;
                        }
                        if (indeterminate) *indeterminate = true;
                        return false;
                  }
                  total += item.aggregate_weight;
            }
            if (!total) return false;
            if (capture) {
                  capture->weighted = true;
                  capture->total_weight = total;
                  capture->items.clear();
                  for (const auto&item : items) {
                        z3_t1_weighted_item_t saved;
                        saved.weight = item.aggregate_weight;
                        saved.values = item.values;
                        capture->items.push_back(std::move(saved));
                  }
            }
            if (validate_only) return true;
            uint64_t ticket = rng.uniform_u64(total);
            for (size_t i = 0; i < items.size(); ++i) {
                  if (ticket < items[i].aggregate_weight) {
                        item_idx = i;
                        break;
                  }
                  ticket -= items[i].aggregate_weight;
            }
      }

      const FeasibleItem& item = items[item_idx];
      size_t value_idx = item.values.size() == 1
            ? 0 : rng.uniform_index(item.values.size());
      uint64_t v = item.values[value_idx];
      Z3_ast eq = candidate_pin(v, item.value_width,
                              item.comparison_signed);
      Z3_solver_assert(ctx, base, eq);
      Z3_optimize_assert(ctx, opt, eq);
      chosen = v;
      return true;
}

static bool z3_resolve_dist_exact(Z3_context ctx, Z3_solver base,
                                   Z3_optimize opt,
                                   const Z3Builder::DistSpec& spec,
			   z3_rng_stream_t& rng,
                                   uint64_t& chosen,
                                   bool require_complete_ranges = false,
                                   bool validate_only = false,
                                   bool*indeterminate = nullptr,
                                   z3_t1_cached_plan_t*capture = nullptr)
{
      const Z3Builder::DistBranch*default_branch = nullptr;
      for (const auto&branch : spec.branches)
	    if (branch.is_default) default_branch = &branch;
      if (!default_branch)
	    return z3_resolve_dist_exact_core(ctx, base, opt, spec, rng,
					      chosen, require_complete_ranges,
                                              validate_only, indeterminate,
                                              capture);
      if (capture) return false;
      if (indeterminate) *indeterminate = false;
      if (!spec.exact_supported || !default_branch->default_condition) {
	    if (indeterminate) *indeterminate = true;
	    return false;
      }

      typedef dist_wide_uint_t big;
      struct Candidate {
	    const Z3Builder::DistBranch* branch;
	    big weight;
      };
      auto needs_large_exact = [](const Z3Builder::DistBranch&branch) {
	    if (branch.value_width > 64) return true;
	    if (!branch.is_range) return false;
	    uint64_t span = branch.hi - branch.lo + 1;
	    return span == 0 || span > 512;
      };
      vector<Candidate> candidates;
      big total;
      bool uncertain = false;
      for (const auto&branch : spec.branches) {
	    if (!branch.weight) continue;
	    if (branch.value_width == 0) {
		  uncertain = true;
		  break;
	    }
	    big first, last;
	    if (branch.value_width > 64) {
		  if (!big::from_numeral(ctx, branch.wide_lo, first)
		      || !big::from_numeral(ctx, branch.wide_hi, last)) {
			uncertain = true;
			break;
		  }
	    } else {
		  first = big::from_u64(branch.lo);
		  last = big::from_u64(branch.is_range ? branch.hi : branch.lo);
	    }
	    if (big::cmp(last, first) < 0) continue;
	    big weight = big::from_u64(branch.weight);
	    if (branch.is_range && branch.range_weight_per_value)
		  weight = big::mul_small(
			big::add(big::sub(last, first), big::from_u64(1)),
			branch.weight);

	    Z3_solver_push(ctx, base);
	    if (branch.is_default)
		  Z3_solver_assert(ctx, base, branch.default_condition);
	    Z3Builder::DistSpec one = spec;
	    one.branches.clear();
	    one.branches.push_back(branch);
	    one.requires_large_exact = needs_large_exact(branch);
	    uint64_t ignored = 0;
	    bool branch_indeterminate = false;
	    bool feasible = z3_resolve_dist_exact_core(
		  ctx, base, opt, one, rng, ignored, require_complete_ranges,
		  true, &branch_indeterminate);
	    Z3_solver_pop(ctx, base, 1);
	    if (branch_indeterminate) break;
	    if (!feasible || weight.zero()) continue;
	    candidates.push_back({&branch, weight});
	    total = big::add(total, weight);
      }
      if (uncertain) {
	    if (indeterminate) *indeterminate = true;
	    return false;
      }
      if (candidates.empty() || total.zero()) return false;
      if (validate_only) return true;

      big ticket = big::uniform_below(rng, total);
      const Z3Builder::DistBranch*selected = candidates.back().branch;
      for (const auto&candidate : candidates) {
	    if (big::cmp(ticket, candidate.weight) < 0) {
		  selected = candidate.branch;
		  break;
	    }
	    ticket = big::sub(ticket, candidate.weight);
      }
      if (selected->is_default)
	    Z3_solver_assert(ctx, base, selected->default_condition);
      Z3Builder::DistSpec one = spec;
      one.branches.clear();
      one.branches.push_back(*selected);
	      one.requires_large_exact = needs_large_exact(*selected);
      return z3_resolve_dist_exact_core(ctx, base, opt, one, rng,
					chosen, require_complete_ranges,
					false, indeterminate);
}

static bool z3_resolve_real_dist_points(Z3_context ctx, Z3_solver base,
					 Z3_optimize opt,
					 const Z3Builder::DistSpec&spec,
					 z3_rng_stream_t&rng)
{
      if (!spec.real_subject || !spec.real_points_supported
	  || (spec.real_points.empty() && spec.real_ranges.empty()))
	return false;

      struct candidate_t {
	    bool is_range;
	    const Z3Builder::RealDistPoint*point;
	    const Z3Builder::RealDistRange*range;
	    Z3_ast pin;
	    unsigned weight;
      };
      vector<candidate_t> feasible;
      uint64_t total_weight = 0;
      Z3_sort real_sort = Z3_mk_fpa_sort_double(ctx);
      Z3_ast subject = Z3_mk_fpa_to_fp_bv(ctx, spec.subject, real_sort);
      auto add_candidate = [&](const candidate_t&candidate) -> bool {
	    if (UINT64_MAX - total_weight < candidate.weight)
		  return false;
	    feasible.push_back(candidate);
	    total_weight += candidate.weight;
	    return true;
      };
      for (const auto&point : spec.real_points) {
	    if (!point.weight) continue;
	    // Real equality treats +0 and -0 as equal, unlike their bit patterns.
	    Z3_ast point_value = Z3_mk_fpa_to_fp_bv(ctx, point.value, real_sort);
	    Z3_ast pin = Z3_mk_fpa_eq(ctx, subject, point_value);
	    Z3_solver_push(ctx, base);
	    Z3_solver_assert(ctx, base, pin);
	    Z3_lbool result = Z3_solver_check(ctx, base);
	    Z3_solver_pop(ctx, base, 1);
	    if (result == Z3_L_UNDEF) return false;
	    if (result != Z3_L_TRUE) continue;
	    candidate_t candidate = {false, &point, nullptr, pin, point.weight};
	    if (!add_candidate(candidate)) return false;
      }
      for (const auto&range : spec.real_ranges) {
	    if (!range.weight) continue;
	    Z3_ast lower = Z3_mk_fpa_numeral_double(ctx, range.lower, real_sort);
	    Z3_ast upper = Z3_mk_fpa_numeral_double(ctx, range.upper, real_sort);
	    Z3_ast bounds[2] = {
		  Z3_mk_fpa_geq(ctx, subject, lower),
		  Z3_mk_fpa_leq(ctx, subject, upper)
	    };
	    Z3_ast in_range = Z3_mk_and(ctx, 2, bounds);
	    Z3_solver_push(ctx, base);
	    Z3_solver_assert(ctx, base, in_range);
	    Z3_lbool result = Z3_solver_check(ctx, base);
	    Z3_solver_pop(ctx, base, 1);
	    if (result == Z3_L_UNDEF) return false;
	    if (result != Z3_L_TRUE) continue;
	    candidate_t candidate = {true, nullptr, &range, nullptr, range.weight};
	    if (!add_candidate(candidate)) return false;
      }
      if (feasible.empty() || !total_weight) return false;

      uint64_t ticket = rng.uniform_u64(total_weight);
      for (const auto&candidate : feasible) {
	    if (ticket >= candidate.weight) {
		  ticket -= candidate.weight;
		  continue;
	    }
	    if (!candidate.is_range) {
		  Z3_solver_assert(ctx, base, candidate.pin);
		  Z3_optimize_assert(ctx, opt, candidate.pin);
		  return true;
	    }
	    const Z3Builder::RealDistRange&range = *candidate.range;
	    uint64_t bits = 0;
	    bool found = false;
	    for (unsigned attempt = 0; attempt < 64 && !found; ++attempt) {
		  double value = z3_draw_real_interval_(
			      range.lower, range.upper, rng);
		  if (!isfinite(value)) continue;
		  uint64_t candidate_bits = z3_real_bits_(value);
		  Z3_ast value_ast = Z3_mk_unsigned_int64(
			      ctx, candidate_bits, Z3_get_sort(ctx, spec.subject));
		  Z3_ast pin = Z3_mk_eq(ctx, spec.subject, value_ast);
		  Z3_solver_push(ctx, base);
		  Z3_solver_assert(ctx, base, pin);
		  Z3_lbool feasible_value = Z3_solver_check(ctx, base);
		  Z3_solver_pop(ctx, base, 1);
		  if (feasible_value == Z3_L_UNDEF) return false;
		  if (feasible_value == Z3_L_TRUE) {
			bits = candidate_bits;
			found = true;
		  }
	    }
	    if (!found) {
		  // A range narrowed by another constraint (for example an
		  // equality) can have a feasible point that rejection sampling
		  // will not hit. Take a feasible model inside the range.
		  Z3_ast lower = Z3_mk_fpa_numeral_double(
			      ctx, range.lower, real_sort);
		  Z3_ast upper = Z3_mk_fpa_numeral_double(
			      ctx, range.upper, real_sort);
		  Z3_ast bounds[2] = {
			Z3_mk_fpa_geq(ctx, subject, lower),
			Z3_mk_fpa_leq(ctx, subject, upper)
		  };
		  Z3_ast in_range = Z3_mk_and(ctx, 2, bounds);
		  Z3_solver_push(ctx, base);
		  Z3_solver_assert(ctx, base, in_range);
		  Z3_lbool result = Z3_solver_check(ctx, base);
		  if (result == Z3_L_TRUE) {
			Z3_model model = Z3_solver_get_model(ctx, base);
			if (model) {
			      Z3_model_inc_ref(ctx, model);
			      Z3_ast value = nullptr;
			      bool ok = Z3_model_eval(ctx, model, spec.subject,
						      true, &value) && value;
			      if (ok) value = Z3_simplify(ctx, value);
			      uint64_t model_bits = 0;
			      if (ok && z3_ground_uint64(ctx, value, model_bits)) {
				    double model_value = 0.0;
				    memcpy(&model_value, &model_bits,
					   sizeof model_value);
				    if (isfinite(model_value)) {
					  bits = model_bits;
					  found = true;
				    }
			      }
			      Z3_model_dec_ref(ctx, model);
			}
		  }
		  Z3_solver_pop(ctx, base, 1);
		  if (result == Z3_L_UNDEF) return false;
	    }
	    if (!found) return false;
	    Z3_ast value_ast = Z3_mk_unsigned_int64(
			ctx, bits, Z3_get_sort(ctx, spec.subject));
	    Z3_ast pin = Z3_mk_eq(ctx, spec.subject, value_ast);
	    Z3_solver_assert(ctx, base, pin);
	    Z3_optimize_assert(ctx, opt, pin);
	    return true;
      }
      return false;
}

/* IEEE 1800-2017 18.5.10 / 1800-2023 18.5.9: sample complete legal
 * combinations, not independently uniform conditional projections. Block
 * only semantic variables, so auxiliary model assignments are not counted.
 * The direct-scalar path below counts the complete finite projection and uses
 * reservoir sampling, so tuple cardinality does not require storing the set. */
static Z3_lbool z3_enumerate_joint_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&variables, size_t cap,
      vector<vector<uint64_t> >&tuples, const char*&reason)
{
      tuples.clear();
      reason = nullptr;
      for (Z3_ast var : variables) {
            Z3_sort sort = Z3_get_sort(ctx, var);
            if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT
                || Z3_get_bv_sort_size(ctx, sort) > 64) {
                  reason = "a joint variable exceeds the supported 64-bit width";
                  return Z3_L_UNDEF;
            }
      }
      Z3_solver_push(ctx, base);
      Z3_lbool result;
      for (;;) {
            result = Z3_solver_check(ctx, base);
            if (result != Z3_L_TRUE) {
                  if (result == Z3_L_UNDEF) reason = "the solver returned UNKNOWN";
                  break;
            }
            if (tuples.size() == cap) {
                  reason = "the complete joint solution set exceeds the enumeration limit";
                  result = Z3_L_UNDEF;
                  break;
            }
            Z3_model model = Z3_solver_get_model(ctx, base);
            Z3_model_inc_ref(ctx, model);
            vector<uint64_t> tuple;
            vector<Z3_ast> different;
            for (Z3_ast var : variables) {
                  uint64_t bits = 0;
                  if (!z3_eval_uint64(ctx, model, var, bits)) {
                        reason = "a joint model value could not be extracted";
                        result = Z3_L_UNDEF;
                        break;
                  }
                  tuple.push_back(bits);
                  Z3_ast value = Z3_mk_unsigned_int64(ctx, bits, Z3_get_sort(ctx, var));
                  different.push_back(Z3_mk_not(ctx, Z3_mk_eq(ctx, var, value)));
            }
            Z3_model_dec_ref(ctx, model);
            if (result != Z3_L_TRUE) break;
            tuples.push_back(std::move(tuple));
            Z3_solver_assert(ctx, base, different.empty() ? Z3_mk_false(ctx)
                  : Z3_mk_or(ctx, (unsigned)different.size(), different.data()));
      }
      Z3_solver_pop(ctx, base, 1);
      if (result == Z3_L_UNDEF) tuples.clear();
      if (result == Z3_L_FALSE && !tuples.empty()) {
            sort(tuples.begin(), tuples.end());
            return Z3_L_TRUE;
      }
      return result;
}

/* A product-domain bound avoids enumerating thousands of complete tuples
 * before selecting the exact rejection sampler for a large ordinary
 * component. Small products retain the established exact-table path. */
static bool z3_joint_domain_exceeds_cap_(Z3_context ctx,
      const vector<Z3_ast>&variables, uint64_t cap)
{
      uint64_t product = 1;
      for (Z3_ast var : variables) {
            Z3_sort sort = Z3_get_sort(ctx, var);
            if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT) return false;
            unsigned width = Z3_get_bv_sort_size(ctx, sort);
            if (width >= 64 || product > (cap >> width)) return true;
            product <<= width;
      }
      return product > cap;
}

/* Find exact unsigned bounds for a bit-vector's values in BASE. Bounds
 * shrink the rejection proposal box when the declared width is much wider
 * than the constrained values. Wider-than-64-bit variables retain their
 * full bit-vector proposal. */
static Z3_lbool z3_joint_value_bounds_(Z3_context ctx, Z3_solver base,
      Z3_ast var, bool&bounded, uint64_t&minimum, uint64_t&maximum)
{
      bounded = false;
      Z3_sort sort = Z3_get_sort(ctx, var);
      if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT) return Z3_L_UNDEF;
      unsigned width = Z3_get_bv_sort_size(ctx, sort);
      if (width == 0) return Z3_L_UNDEF;
      if (width > 64) return Z3_L_TRUE;

      uint64_t domain_max = width == 64 ? UINT64_MAX
            : ((UINT64_C(1) << width) - 1);
      uint64_t low = 0, high = domain_max;
      while (low < high) {
            uint64_t mid = low + (high - low) / 2;
            Z3_ast limit = Z3_mk_unsigned_int64(ctx, mid, sort);
            Z3_ast assumption = Z3_mk_bvule(ctx, var, limit);
            Z3_lbool feasible = Z3_solver_check_assumptions(ctx, base, 1,
                  &assumption);
            if (feasible == Z3_L_UNDEF) return feasible;
            if (feasible == Z3_L_TRUE) high = mid;
            else low = mid + 1;
      }
      minimum = low;

      low = 0;
      high = domain_max;
      while (low < high) {
            uint64_t diff = high - low;
            uint64_t mid = low + diff / 2 + diff % 2;
            Z3_ast limit = Z3_mk_unsigned_int64(ctx, mid, sort);
            Z3_ast assumption = Z3_mk_bvuge(ctx, var, limit);
            Z3_lbool feasible = Z3_solver_check_assumptions(ctx, base, 1,
                  &assumption);
            if (feasible == Z3_L_UNDEF) return feasible;
            if (feasible == Z3_L_TRUE) low = mid;
            else high = mid - 1;
      }
      maximum = low;
      bounded = true;
      return Z3_L_TRUE;
}

/* Exact uniform sampling over a finite projected component. Blocking each
 * complete projection makes every legal tuple appear once; reservoir
 * sampling keeps only the selected tuple in host memory. Solver blocking
 * state grows with the solution count. */
// shortcut: cap wide sparse components at 1,024 tuples; over-cap sets keep the
// documented fallback until exact counting is practical.
static const size_t SPARSE_JOINT_TUPLE_CAP = 1024;

static Z3_lbool z3_sample_joint_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&variables, z3_rng_stream_t&rng,
      vector<Z3_ast>&selected, const char*&reason,
      size_t max_tuples = 0, bool*limit_exceeded = nullptr)
{
      selected.clear();
      reason = nullptr;
      if (limit_exceeded) *limit_exceeded = false;
      if (variables.empty()) {
            reason = "joint sampling requires at least one projection variable";
            return Z3_L_UNDEF;
      }
      bool bounded = max_tuples != 0;
      uint64_t total_width = 0;
      for (Z3_ast var : variables) {
            Z3_sort sort = Z3_get_sort(ctx, var);
            if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT
                || Z3_get_bv_sort_size(ctx, sort) == 0) {
                  reason = "a joint variable is not a non-empty bit-vector";
                  return Z3_L_UNDEF;
            }
            unsigned width = Z3_get_bv_sort_size(ctx, sort);
            if (!bounded && width > 64) {
                  reason = "an unbounded joint projection exceeds the supported 64-bit width";
                  return Z3_L_UNDEF;
            }
            if (!bounded && total_width > UINT_MAX - width) {
                  reason = "the joint projection is too wide to bound exactly";
                  return Z3_L_UNDEF;
            }
            if (!bounded) total_width += width;
      }

      dist_wide_uint_t universe;
      if (!bounded) universe.set_bit((unsigned)total_width);
      const dist_wide_uint_t one = dist_wide_uint_t::from_u64(1);
      dist_wide_uint_t count;
      Z3_solver_push(ctx, base);
      Z3_lbool result = Z3_L_FALSE;
      while (bounded || dist_wide_uint_t::cmp(count, universe) < 0) {
            result = Z3_solver_check(ctx, base);
            if (result == Z3_L_TRUE && max_tuples
                  && dist_wide_uint_t::cmp(count,
                        dist_wide_uint_t::from_u64((uint64_t)max_tuples)) >= 0) {
                  if (limit_exceeded) *limit_exceeded = true;
                  reason = "the complete joint solution set exceeds the preflight limit";
                  result = Z3_L_UNDEF;
                  break;
            }
            if (result != Z3_L_TRUE) {
                  if (result == Z3_L_UNDEF)
                        reason = "the solver returned UNKNOWN during joint sampling";
                  break;
            }

            Z3_model model = Z3_solver_get_model(ctx, base);
            Z3_model_inc_ref(ctx, model);
            vector<Z3_ast> tuple;
            vector<Z3_ast> different;
            for (Z3_ast var : variables) {
                  unsigned width = Z3_get_bv_sort_size(ctx, Z3_get_sort(ctx, var));
                  Z3_ast value = nullptr;
                  if (width <= 64) {
                        uint64_t bits = 0;
                        if (!z3_eval_uint64(ctx, model, var, bits)) {
                              reason = "a joint model value could not be extracted";
                              result = Z3_L_UNDEF;
                              break;
                        }
                        value = Z3_mk_unsigned_int64(ctx, bits, Z3_get_sort(ctx, var));
                  } else if (!Z3_model_eval(ctx, model, var, true, &value)
                        || !value || !Z3_is_numeral_ast(ctx, value)) {
                        reason = "a joint model value could not be extracted";
                        result = Z3_L_UNDEF;
                        break;
                  }
                  tuple.push_back(value);
                  different.push_back(Z3_mk_not(ctx, Z3_mk_eq(ctx, var, value)));
            }
            Z3_model_dec_ref(ctx, model);
            if (result != Z3_L_TRUE) break;

            count = dist_wide_uint_t::add(count, one);
            if (dist_wide_uint_t::uniform_below(rng, count).zero())
                  selected.swap(tuple);
            if (!bounded && dist_wide_uint_t::cmp(count, universe) == 0) {
                  result = Z3_L_TRUE;
                  break;
            }
            Z3_solver_assert(ctx, base, Z3_mk_or(ctx,
                  (unsigned)different.size(), different.data()));
      }
      Z3_solver_pop(ctx, base, 1);
      if (result == Z3_L_UNDEF) selected.clear();
      if (result == Z3_L_FALSE && !selected.empty()) return Z3_L_TRUE;
      if (result == Z3_L_TRUE && !selected.empty()) return Z3_L_TRUE;
      return result;
}

/* Find a wide projected block that can flip while every other bit stays fixed. */
static bool z3_joint_has_free_block_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&variables, unsigned block_width)
{
      if (block_width == 0 || block_width >= 64
          || Z3_solver_check(ctx, base) != Z3_L_TRUE) return false;
      vector<uint64_t> model_values(variables.size());
      Z3_model model = Z3_solver_get_model(ctx, base);
      Z3_model_inc_ref(ctx, model);
      for (size_t i = 0; i < variables.size(); ++i) {
            Z3_sort sort = Z3_get_sort(ctx, variables[i]);
            if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT
                || Z3_get_bv_sort_size(ctx, sort) > 64
                || !z3_eval_uint64(ctx, model, variables[i], model_values[i])) {
                  Z3_model_dec_ref(ctx, model);
                  return false;
            }
      }
      Z3_model_dec_ref(ctx, model);

      for (size_t i = 0; i < variables.size(); ++i) {
            Z3_ast var = variables[i];
            Z3_sort sort = Z3_get_sort(ctx, var);
            unsigned width = Z3_get_bv_sort_size(ctx, sort);
            for (unsigned high = width; high >= block_width;
                 high -= block_width) {
                  unsigned low = high - block_width;
                  uint64_t bit_mask = ((UINT64_C(1) << block_width) - 1) << low;
                  uint64_t keep_mask = ~bit_mask;
                  vector<Z3_ast> assumptions;
                  assumptions.reserve(variables.size() + 2);
                  for (size_t j = 0; j < variables.size(); ++j) {
                        if (j != i) {
                              assumptions.push_back(Z3_mk_eq(ctx, variables[j],
                                    Z3_mk_unsigned_int64(ctx, model_values[j],
                                          Z3_get_sort(ctx, variables[j]))));
                        }
                  }
                  assumptions.push_back(Z3_mk_eq(ctx,
                        Z3_mk_bvand(ctx, var,
                              Z3_mk_unsigned_int64(ctx, keep_mask, sort)),
                        Z3_mk_unsigned_int64(ctx, model_values[i] & keep_mask,
                              sort)));
                  assumptions.push_back(Z3_mk_eq(ctx,
                        Z3_mk_bvand(ctx, var,
                              Z3_mk_unsigned_int64(ctx, bit_mask, sort)),
                        Z3_mk_unsigned_int64(ctx, model_values[i] ^ bit_mask,
                              sort)));
                  if (Z3_solver_check_assumptions(ctx, base,
                        (unsigned)assumptions.size(), assumptions.data()) == Z3_L_TRUE)
                        return true;
            }
      }
      return false;
}

/* Prove that `dependent` has one value for each assignment to `projection`.
 * Clone every other free constant so auxiliary witnesses cannot mask a second
 * legal dependent value. */
static bool z3_joint_unique_projection_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&projection, Z3_ast dependent)
{
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      vector<Z3_ast> clauses;
      set<Z3_ast> constants;
      for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i) {
            Z3_ast clause = Z3_ast_vector_get(ctx, assertions, i);
            if (!z3_collect_constants_(ctx, clause, constants)) {
                  Z3_ast_vector_dec_ref(ctx, assertions);
                  return false;
            }
            clauses.push_back(clause);
      }
      Z3_ast_vector_dec_ref(ctx, assertions);

      vector<Z3_ast> from;
      vector<Z3_ast> to;
      Z3_ast dependent_copy = nullptr;
      for (Z3_ast constant : constants) {
            if (find(projection.begin(), projection.end(), constant)
                  != projection.end())
                  continue;
            Z3_ast copy = Z3_mk_fresh_const(ctx, "joint_copy",
                                           Z3_get_sort(ctx, constant));
            from.push_back(constant);
            to.push_back(copy);
            if (constant == dependent) dependent_copy = copy;
      }
      if (!dependent_copy) return false;

      Z3_solver proof = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, proof);
      static const unsigned unique_projection_timeout_ms = 1000;
      Z3_params params = Z3_mk_params(ctx);
      Z3_params_inc_ref(ctx, params);
      Z3_params_set_uint(ctx, params, Z3_mk_string_symbol(ctx, "timeout"),
                         unique_projection_timeout_ms);
      Z3_solver_set_params(ctx, proof, params);
      Z3_params_dec_ref(ctx, params);
      for (Z3_ast clause : clauses) {
            Z3_solver_assert(ctx, proof, clause);
            Z3_solver_assert(ctx, proof, Z3_substitute(ctx, clause,
                  (unsigned)from.size(), from.data(), to.data()));
      }
      Z3_ast distinct = Z3_mk_not(ctx,
            Z3_mk_eq(ctx, dependent, dependent_copy));
      Z3_solver_assert(ctx, proof, distinct);
      Z3_lbool result = Z3_solver_check(ctx, proof);
      Z3_solver_dec_ref(ctx, proof);
      return result == Z3_L_FALSE;
}

/* Remove variables that are uniquely determined by the remaining projection.
 * A single dependent variable is not enough for a chain such as
 *   x == v + 100; y == x + 1; w == x + 1
 * because projecting x, y, and w still includes two mutually dependent
 * values. Repeatedly shrink the projection until every removed variable is
 * functionally determined by it. Sampling the remaining projection uniformly
 * and asking the solver for the unique completion is then uniform over the
 * complete satisfying tuples. */
static vector<Z3_ast> z3_joint_free_projection_(Z3_context ctx,
      Z3_solver base, const vector<Z3_ast>&variables)
{
      vector<Z3_ast> projection = variables;
      bool changed;
      do {
            changed = false;
            for (size_t i = 0; i < projection.size();) {
                  vector<Z3_ast> others = projection;
                  Z3_ast dependent = others[i];
                  others.erase(others.begin() + i);
                  if (z3_joint_unique_projection_(ctx, base, others,
                                                  dependent)) {
                        projection.swap(others);
                        changed = true;
                  } else {
                        ++i;
                  }
            }
      } while (changed);
      return projection;
}

/* Prove that a one-variable factor admits exactly [0, 2^bits).  This
 * narrowly replaces complete tuple enumeration for bounded nested fields
 * whose entire legal set is a power-of-two prefix.  The proof is semantic:
 * isolate clauses containing `var`, find their greatest feasible value,
 * then prove there is no hole below it.  Coupled/auxiliary factors and
 * non-power-of-two sets are deliberately left to the exact enumerator. */
static bool z3_full_power_two_domain_(Z3_context ctx, Z3_solver base,
                                     Z3_ast var, unsigned&bits)
{
      bits = 0;
      Z3_sort sort = Z3_get_sort(ctx, var);
      if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT
          || Z3_get_bv_sort_size(ctx, sort) == 0
          || Z3_get_bv_sort_size(ctx, sort) > 64)
            return false;
      unsigned width = Z3_get_bv_sort_size(ctx, sort);
      Z3_ast factor = nullptr;
      if (!z3_isolated_subject_factor_(ctx, base, var, factor)) return false;

      Z3_solver proof = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, proof);
      Z3_solver_assert(ctx, proof, factor);
      if (Z3_solver_check(ctx, proof) != Z3_L_TRUE) {
            Z3_solver_dec_ref(ctx, proof);
            return false;
      }

      const uint64_t domain_max = width == 64 ? UINT64_MAX
            : (((uint64_t)1 << width) - 1);
      auto exists_at_or_above = [&](uint64_t lower, Z3_lbool&result) {
            Z3_ast value = Z3_mk_unsigned_int64(ctx, lower, sort);
            Z3_solver_push(ctx, proof);
            Z3_solver_assert(ctx, proof, Z3_mk_bvuge(ctx, var, value));
            result = Z3_solver_check(ctx, proof);
            Z3_solver_pop(ctx, proof, 1);
      };
      uint64_t low = 0, high = domain_max;
      while (low < high) {
            uint64_t diff = high - low;
            uint64_t mid = low + diff / 2 + diff % 2;
            Z3_lbool result;
            exists_at_or_above(mid, result);
            if (result == Z3_L_TRUE) low = mid;
            else if (result == Z3_L_FALSE) high = mid - 1;
            else {
                  Z3_solver_dec_ref(ctx, proof);
                  return false;
            }
      }

      uint64_t cardinality = 0;
      if (low == UINT64_MAX) {
            bits = 64;
      } else {
            cardinality = low + 1;
            if (cardinality & (cardinality - 1)) {
                  Z3_solver_dec_ref(ctx, proof);
                  return false;
            }
            while (cardinality > 1) {
                  ++bits;
                  cardinality >>= 1;
            }
      }

      Z3_ast maximum = Z3_mk_unsigned_int64(ctx, low, sort);
      Z3_ast in_prefix = Z3_mk_bvule(ctx, var, maximum);
      Z3_solver holes = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, holes);
      Z3_solver_assert(ctx, holes, Z3_mk_not(ctx, factor));
      Z3_solver_assert(ctx, holes, in_prefix);
      Z3_lbool hole = Z3_solver_check(ctx, holes);
      Z3_solver_dec_ref(ctx, holes);
      Z3_solver_dec_ref(ctx, proof);
      return hole == Z3_L_FALSE;
}

/* Prove that every value of one bit-vector projection has a completion in
 * BASE. Unlike z3_full_power_two_domain_, this keeps coupled residual
 * variables and asks Z3 to prove the projection property symbolically. */
static bool z3_full_power_two_projection_(Z3_context ctx, Z3_solver base,
      Z3_ast var, unsigned&bits)
{
      bits = 0;
      Z3_sort sort = Z3_get_sort(ctx, var);
      if (Z3_get_sort_kind(ctx, sort) != Z3_BV_SORT
          || Z3_get_bv_sort_size(ctx, sort) == 0
          || Z3_get_bv_sort_size(ctx, sort) > 64)
            return false;

      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      vector<Z3_ast> clauses;
      set<Z3_ast> constants;
      for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i) {
            Z3_ast clause = Z3_ast_vector_get(ctx, assertions, i);
            clauses.push_back(clause);
            if (!z3_collect_constants_(ctx, clause, constants)) {
                  Z3_ast_vector_dec_ref(ctx, assertions);
                  return false;
            }
      }
      Z3_ast_vector_dec_ref(ctx, assertions);
      vector<Z3_app> existential;
      for (Z3_ast constant : constants)
            if (constant != var) existential.push_back(Z3_to_app(ctx, constant));
      Z3_ast body = clauses.empty() ? Z3_mk_true(ctx)
            : clauses.size() == 1 ? clauses.front()
            : Z3_mk_and(ctx, (unsigned)clauses.size(), clauses.data());
      if (!existential.empty())
            body = Z3_mk_exists_const(ctx, 0,
                  (unsigned)existential.size(), existential.data(), 0, nullptr,
                  body);
      Z3_app universal = Z3_to_app(ctx, var);
      Z3_ast projection = Z3_mk_forall_const(ctx, 0, 1, &universal, 0,
            nullptr, body);
      /* Prove with the quantified bit-vector (BV) logic strategy first:
       * Z3 4.8.x's default solver (Ubuntu 22.04/24.04 packages) takes about
       * 100 s on even an 8-bit projection here, while the BV strategy
       * decides it at once on every version. The default solver remains
       * the fallback for formulas that strategy cannot decide. */
      Z3_lbool result = Z3_L_UNDEF;
      for (int pass = 0; pass < 2 && result == Z3_L_UNDEF; ++pass) {
            Z3_solver proof = pass ? Z3_mk_solver(ctx)
                  : Z3_mk_solver_for_logic(ctx, Z3_mk_string_symbol(ctx, "BV"));
            Z3_solver_inc_ref(ctx, proof);
            Z3_solver_assert(ctx, proof, projection);
            result = Z3_solver_check(ctx, proof);
            Z3_solver_dec_ref(ctx, proof);
      }
      if (result != Z3_L_TRUE) return false;
      bits = Z3_get_bv_sort_size(ctx, sort);
      return true;
}

/* Constant distribution weights cannot make a legal constraint solution
 * fail (IEEE 1800-2017 18.5.4 / 2023 18.5.3). */
static bool z3_constant_dist_weights_(const Z3Builder::DistSpec&spec)
{
      return !spec.disableable
            && all_of(spec.branches.begin(), spec.branches.end(),
                  [](const Z3Builder::DistBranch&branch) {
                        return !branch.weight_expression;
                  });
}

/* IEEE 1800-2017 18.5.9/18.5.10; IEEE 1800-2023 18.5.8/18.5.9:
 * independent factors have a Cartesian product of legal projected tuples.
 * Split only conjunctions. Include every symbolic constant, even state and
 * auxiliary bindings, so indirect dependencies cannot disappear from a factor.
 * Keep the shared solver for feasibility; this partitions sampling, not solving. */
static bool z3_joint_components_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&variables, vector<vector<Z3_ast> >&components,
      const vector<pair<Z3_ast,Z3_ast> >&preference_edges = {},
      const set<Z3_ast>*pinned = nullptr)
{
      map<Z3_ast, Z3_ast> parent;
      auto root = [&](Z3_ast var) {
            if (!parent.count(var)) parent[var] = var;
            Z3_ast node = var;
            while (parent[node] != node) node = parent[node];
            while (parent[var] != var) {
                  Z3_ast next = parent[var];
                  parent[var] = node;
                  var = next;
            }
            return node;
      };
      vector<Z3_ast> clauses;
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i)
            clauses.push_back(Z3_ast_vector_get(ctx, assertions, i));
      Z3_ast_vector_dec_ref(ctx, assertions);
      while (!clauses.empty()) {
            Z3_ast clause = clauses.back();
            clauses.pop_back();
            if (Z3_get_ast_kind(ctx, clause) == Z3_APP_AST) {
                  Z3_app app = Z3_to_app(ctx, clause);
                  if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) == Z3_OP_AND) {
                        for (unsigned i = 0; i < Z3_get_app_num_args(ctx, app); ++i)
                              clauses.push_back(Z3_get_app_arg(ctx, app, i));
                        continue;
                  }
            }
            vector<Z3_ast> pending(1, clause);
            set<Z3_ast> visited;
            Z3_ast first = nullptr;
            while (!pending.empty()) {
                  Z3_ast node = pending.back();
                  pending.pop_back();
                  if (!visited.insert(node).second) continue;
                  Z3_ast_kind kind = Z3_get_ast_kind(ctx, node);
                  if (kind == Z3_NUMERAL_AST) continue;
                  if (kind != Z3_APP_AST) return false;
                  Z3_app app = Z3_to_app(ctx, node);
                  unsigned count = Z3_get_app_num_args(ctx, app);
                  if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) == Z3_OP_UNINTERPRETED) {
                        if (count) return false;
                          /* A proved single-valued constant is a fixed
                             parameter of the factors that mention it. */
                        if (pinned && pinned->count(node)) continue;
                        if (!first) first = node;
                        parent[root(node)] = root(first);
                  }
                  for (unsigned i = 0; i < count; ++i)
                        pending.push_back(Z3_get_app_arg(ctx, app, i));
            }
      }
      for (const auto&edge : preference_edges)
            parent[root(edge.first)] = root(edge.second);
      // Preserve first semantic occurrence order, independent of AST addresses.
      map<Z3_ast, size_t> positions;
      components.clear();
      for (Z3_ast var : variables) {
            Z3_ast representative = root(var);
            auto inserted = positions.emplace(representative, components.size());
            if (inserted.second) components.emplace_back();
            components[inserted.first->second].push_back(var);
      }
      return true;
}

static bool z3_t2_scalar_property_(const class_type*type, unsigned pid,
                                   unsigned width)
{
      if (!type || pid >= type->property_count()
          || !type->property_is_rand(pid)
          || type->property_is_randc(pid) || type->property_is_static(pid)
          || type->property_is_void(pid)
          || type->property_declared_class_type(pid)
          || !type->property_dimensions(pid).empty()
          || type->property_array_size(pid) != 1
          || type->property_vec4_width(pid) != width || width == 0
          || width > 64) return false;
      const string&base = type->property_base_type(pid);
      size_t pos = !base.empty() && base[0] == 's' ? 1 : 0;
      return pos < base.size() && base[pos] == 'b';
}

static bool z3_t2_zero_compare_slot_(Z3_context ctx, Z3_ast expr,
                                    Z3_decl_kind op,
                                    const vector<Z3_ast>&vars,
                                    unsigned&slot)
{
      if (!expr || Z3_get_ast_kind(ctx, expr) != Z3_APP_AST) return false;
      Z3_app app = Z3_to_app(ctx, expr);
      if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app)) != op
          || Z3_get_app_num_args(ctx, app) != 2) return false;
      Z3_ast variable = nullptr;
      for (unsigned idx = 0; idx < 2; ++idx) {
            Z3_ast arg = Z3_get_app_arg(ctx, app, idx);
            if (Z3_get_ast_kind(ctx, arg) == Z3_NUMERAL_AST) {
                  uint64_t value = 1;
                  if (!Z3_get_numeral_uint64(ctx, arg, &value) || value != 0)
                        return false;
            } else if (find(vars.begin(), vars.end(), arg) != vars.end()) {
                  if (variable) return false;
                  variable = arg;
            } else return false;
      }
      if (!variable || Z3_get_sort_kind(ctx, Z3_get_sort(ctx, variable))
            != Z3_BV_SORT) return false;
      slot = find(vars.begin(), vars.end(), variable) - vars.begin();
      return true;
}

static bool z3_t2_nonzero_guard_slot_(Z3_context ctx, Z3_ast expr,
                                     const vector<Z3_ast>&vars,
                                     unsigned&slot)
{
      if (!expr || Z3_get_ast_kind(ctx, expr) != Z3_APP_AST) return false;
      Z3_app app = Z3_to_app(ctx, expr);
      Z3_decl_kind op = Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app));
      if (op == Z3_OP_DISTINCT)
            return z3_t2_zero_compare_slot_(ctx, expr, Z3_OP_DISTINCT,
                                            vars, slot);
      if (op != Z3_OP_NOT || Z3_get_app_num_args(ctx, app) != 1) return false;
      return z3_t2_zero_compare_slot_(ctx, Z3_get_app_arg(ctx, app, 0),
                                      Z3_OP_EQ, vars, slot);
}

// shortcut: one guard-to-zero formula, generalize after exact AST evaluation.
static bool z3_t2_simple_zero_implication_(Z3_context ctx, Z3_solver base,
      const vector<Z3_ast>&vars, const map<Z3_ast, unsigned>&widths,
      unsigned&guard_slot, unsigned&zero_slot)
{
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      bool match = false;
      if (Z3_ast_vector_size(ctx, assertions) == 1) {
            Z3_ast formula = Z3_ast_vector_get(ctx, assertions, 0);
            if (Z3_get_ast_kind(ctx, formula) == Z3_APP_AST) {
                  Z3_app app = Z3_to_app(ctx, formula);
                  if (Z3_get_decl_kind(ctx, Z3_get_app_decl(ctx, app))
                        == Z3_OP_IMPLIES
                      && Z3_get_app_num_args(ctx, app) == 2
                      && z3_t2_nonzero_guard_slot_(ctx,
                            Z3_get_app_arg(ctx, app, 0), vars, guard_slot)
                      && z3_t2_zero_compare_slot_(ctx,
                            Z3_get_app_arg(ctx, app, 1), Z3_OP_EQ,
                            vars, zero_slot)
                      && guard_slot != zero_slot) {
                        auto guard_width = widths.find(vars[guard_slot]);
                        auto zero_width = widths.find(vars[zero_slot]);
                        match = guard_width != widths.end()
                              && zero_width != widths.end()
                              && guard_width->second == 1
                              && zero_width->second > 0
                              && zero_width->second <= 64;
                  }
            }
      }
      Z3_ast_vector_dec_ref(ctx, assertions);
      return match;
}

static void z3_t2_cache_joint_plan_(Z3_context ctx, Z3_solver base,
      const class_type*defn, vvp_cobject*cobj, z3_object_graph_t*graph,
      const vector<string>&extra_ir, const vector<uint64_t>&slot_vals,
      const vector<bool>*prop_active, bool include_class_constraints,
      const vector<vvp_object_t>*object_vals,
      const vector<vvp_vector4_t>*class_slot_vals, bool row_pass,
      bool dyn_sizes_present, bool exact_joint, bool eligible,
      const Z3Builder&builder, const vector<Z3_ast>&active_uniform_vars,
      const vector<vector<Z3_ast> >&components,
      const map<Z3_ast, unsigned>&property_index,
      const map<Z3_ast, unsigned>&variable_width,
      const set<Z3_ast>&direct_scalars)
{
      string key;
      if (!eligible || !defn || defn->runtime_super()
          || components.empty() || active_uniform_vars.size() < 2
          || !z3_t2_graph_eligible_(graph, defn, cobj) || row_pass
          || dyn_sizes_present
          || !z3_t1_call_key_(defn, cobj, extra_ir, slot_vals, prop_active,
                              include_class_constraints, object_vals,
                              class_slot_vals, key)) return;
      auto owner = z3_t2_cached_plans.find(defn);
      if (owner != z3_t2_cached_plans.end()
          && owner->second.find(key) != owner->second.end()) return;

      // A cached integral plan skips this solve pass. Fixed real uniqueness
      // must run again even when a state guard currently hides the group.
      for (size_t i = 0; i < defn->constraint_count(); ++i)
            if (cobj->constraint_mode(i)
                && defn->constraint_ir(i).find("(real-unique-ne ") != string::npos)
                  return;

      z3_t2_cached_plan_t plan;
      plan.classified = true;
      bool supported = eligible && !exact_joint
            && builder.pending_soft.empty() && builder.order_pairs.empty()
            && builder.dist_specs.empty() && !builder.any_soft_kw_assert()
            && builder.dyn_foreach.empty() && builder.state_checks.empty()
            && builder.absent_elems.empty() && builder.real_bounds.empty()
            && builder.real_elem_vars.empty()
            && builder.member_vars.empty() && builder.member_elem_vars.empty()
            && builder.elem_vars.empty() && builder.size_vars.empty()
            && builder.qelem_vars.empty()
            && builder.prop_vars.size() == active_uniform_vars.size()
            && active_uniform_vars.size() <= 4 && !active_uniform_vars.empty()
            && components.size() <= active_uniform_vars.size();
      for (const auto&pv : builder.prop_vars) {
            if (!rand_scalar_active_(builder, prop_active, pv.idx)
                || pv.is_real
                || !z3_t2_scalar_property_(builder.type(pv.idx),
                        builder.local_index(pv.idx), pv.width)) {
                  supported = false;
                  break;
            }
      }
      bool simple_relation = false;
      if (supported && active_uniform_vars.size() == 2
          && components.size() == 1
          && components.front().size() == 2) {
            const auto&component = components.front();
            z3_t2_component_plan_t saved;
            bool direct = true;
            for (Z3_ast var : component) {
                  auto property = property_index.find(var);
                  auto width = variable_width.find(var);
                  if (!direct_scalars.count(var)
                      || property == property_index.end()
                      || width == variable_width.end()) {
                        direct = false;
                        break;
                  }
                  saved.properties.push_back(
                        builder.local_index(property->second));
                  saved.widths.push_back(width->second);
            }
            unsigned guard_slot = UINT_MAX;
            unsigned zero_slot = UINT_MAX;
            if (direct && z3_t2_simple_zero_implication_(ctx, base,
                        component, variable_width, guard_slot, zero_slot)) {
                  saved.guarded_zero = true;
                  saved.guard_slot = guard_slot;
                  saved.zero_slot = zero_slot;
                  plan.components.push_back(std::move(saved));
                  plan.eligible = true;
                  simple_relation = true;
            }
      }
      size_t covered = 0;
      if (!simple_relation) for (const auto&component : components) {
            if (!supported) break;
            if (component.size() < 2 || component.size() > 4) {
                  supported = false;
                  break;
            }
            z3_t2_component_plan_t saved;
            unsigned total_width = 0;
            for (Z3_ast var : component) {
                  auto property = property_index.find(var);
                  auto width = variable_width.find(var);
                  if (!direct_scalars.count(var)
                      || property == property_index.end()
                      || width == variable_width.end()
                      || width->second > 16
                      || total_width > 16 - width->second) {
                        supported = false;
                        break;
                  }
                  total_width += width->second;
                  saved.properties.push_back(
                        builder.local_index(property->second));
                  saved.widths.push_back(width->second);
            }
            if (!supported) break;
            const char*reason = nullptr;
            if (z3_enumerate_joint_(ctx, base, component,
                                    Z3_T2_TUPLE_LIMIT, saved.tuples,
                                    reason) != Z3_L_TRUE
                || saved.tuples.empty()) {
                  supported = false;
                  break;
            }
            covered += component.size();
            plan.components.push_back(std::move(saved));
      }
      if (!simple_relation && covered != active_uniform_vars.size())
            supported = false;
      if (!simple_relation)
            plan.eligible = supported && !plan.components.empty();
      if (!plan.eligible) plan.components.clear();
      if (z3_t2_cached_plan_count >= Z3_FAST_PATH_CACHE_LIMIT) {
            z3_t2_cached_plans.clear();
            z3_t2_cached_plan_count = 0;
      }
      z3_t2_cached_plans[defn][key] = std::move(plan);
      ++z3_t2_cached_plan_count;
}


struct z3_context_cache_entry_t {
      Z3_context context = nullptr;
      Z3_solver solver = nullptr;
      unsigned uses = 0;
      unsigned active = 0;
      std::set<z3_isolated_count_cache_key_t> positive_counts;
      std::map<z3_isolated_count_cache_key_t, z3_t1_hull_plan_t> hull_plans;
};

static void z3_context_cache_entry_destroy_(z3_context_cache_entry_t&entry)
{
      if (entry.solver) Z3_solver_dec_ref(entry.context, entry.solver);
      if (entry.context) Z3_del_context(entry.context);
}

struct z3_context_cache_t {
      std::map<const class_type*, z3_context_cache_entry_t,
               std::less<const class_type*> > entries;
      ~z3_context_cache_t()
      {
            for (auto&entry : entries)
                  z3_context_cache_entry_destroy_(entry.second);
      }
};

static z3_context_cache_t z3_context_cache;
// shortcut: cap positive-count and hull plans at 512/context; use LRU if churn evicts hot entries.
static const size_t Z3_CONTEXT_POSITIVE_COUNT_CACHE_LIMIT = 512;

static z3_context_cache_entry_t* z3_context_cache_entry_(Z3_context ctx)
{
      for (auto&entry : z3_context_cache.entries)
            if (entry.second.context == ctx) return &entry.second;
      return nullptr;
}

static bool z3_t1_hull_cache_lookup_(Z3_context ctx, Z3_ast subject,
      Z3_ast factor, unsigned width, z3_t1_hull_plan_t&plan)
{
      if (!subject || !factor || width == 0 || width > 32) return false;
      z3_context_cache_entry_t*entry = z3_context_cache_entry_(ctx);
      if (!entry) return false;
      z3_isolated_count_cache_key_t key;
      key.first = make_pair(Z3_get_ast_id(ctx, subject),
                            Z3_get_ast_id(ctx, factor));
      key.second = make_pair(width, (size_t)0);
      auto found = entry->hull_plans.find(key);
      if (found == entry->hull_plans.end() || !found->second.valid)
            return false;
      plan = found->second;
      return true;
}

static void z3_t1_hull_cache_store_(Z3_context ctx, Z3_ast subject,
      Z3_ast factor, unsigned width, const z3_t1_hull_plan_t&plan)
{
      if (!plan.valid || !subject || !factor || width == 0 || width > 32)
            return;
      z3_context_cache_entry_t*entry = z3_context_cache_entry_(ctx);
      if (!entry) return;
      z3_isolated_count_cache_key_t key;
      key.first = make_pair(Z3_get_ast_id(ctx, subject),
                            Z3_get_ast_id(ctx, factor));
      key.second = make_pair(width, (size_t)0);
      if (entry->hull_plans.size() >= Z3_CONTEXT_POSITIVE_COUNT_CACHE_LIMIT)
            entry->hull_plans.clear();
      entry->hull_plans[key] = plan;
}

static bool z3_isolated_count_cache_lookup_(Z3_context ctx, Z3_ast subject,
      Z3_ast factor, unsigned width, size_t cap,
      z3_isolated_count_cache_key_t&key, bool&cacheable)
{
      cacheable = false;
      for (auto&entry : z3_context_cache.entries) {
            if (entry.second.context != ctx) continue;
            cacheable = true;
            key.first = make_pair(Z3_get_ast_id(ctx, subject),
                                  Z3_get_ast_id(ctx, factor));
            key.second = make_pair(width, cap);
            auto found = entry.second.positive_counts.find(key);
            if (found == entry.second.positive_counts.end()) return false;
            return true;
      }
      return false;
}

static void z3_isolated_count_cache_store_(Z3_context ctx,
      const z3_isolated_count_cache_key_t&key)
{
      for (auto&entry : z3_context_cache.entries) {
            if (entry.second.context != ctx) continue;
            if (entry.second.positive_counts.size()
                  >= Z3_CONTEXT_POSITIVE_COUNT_CACHE_LIMIT)
                  entry.second.positive_counts.clear();
            entry.second.positive_counts.insert(key);
            return;
      }
}

// shortcut: rotate small scalar sessions after 16 uses; raise after RSS measurements.
static const unsigned Z3_CONTEXT_REUSE_LIMIT = 16;
static const size_t Z3_CONTEXT_CACHE_LIMIT = 8;

static Z3_context z3_create_context_()
{
      Z3_config cfg = Z3_mk_config();
      Z3_set_param_value(cfg, "model", "true");
      Z3_context ctx = Z3_mk_context(cfg);
      Z3_del_config(cfg);
      return ctx;
}

static bool z3_context_reuse_eligible_(const class_type*defn,
      vvp_cobject*cobj, const z3_object_graph_t*graph,
      const vector<string>&extra_ir, const vector<uint64_t>&slot_vals,
      const vector<bool>*prop_active, bool include_class_constraints,
      const vector<vvp_vector4_t>&class_slot_vals,
      const std::map<std::pair<unsigned,unsigned>,uint64_t>*dyn_sizes,
      bool row_pass, const vector<vvp_object_t>*object_vals)
{
      if (!defn || !cobj || defn != cobj->get_defn()
          || defn->is_struct_type() || defn->runtime_super()
          || defn->property_count() > 8 || defn->constraint_count() > 64
          || !include_class_constraints || !extra_ir.empty()
          || !slot_vals.empty() || prop_active || !class_slot_vals.empty()
          || dyn_sizes || row_pass
          || (object_vals && !object_vals->empty())) return false;
      if (graph && (graph->objects.size() != 1
            || !z3_t1_single_object_scope_(graph->objects.front())
            || graph->objects.front().object != cobj)) return false;
      for (size_t pid = 0; pid < defn->property_count(); ++pid)
            if (defn->property_is_randc(pid) || defn->property_is_static(pid)
                || defn->property_is_void(pid)
                || defn->property_declared_class_type(pid)
                || !defn->property_dimensions(pid).empty()
                || defn->property_array_size(pid) != 1
                || defn->property_vec4_width(pid) == 0
                || defn->property_vec4_width(pid) > 64) return false;
      return true;
}

class z3_context_lease_t {
public:
      z3_context_lease_t(const class_type*defn, bool reusable)
            : defn_(defn)
      {
            auto&entries = z3_context_cache.entries;
            if (reusable) {
                  auto found = entries.find(defn_);
                  if (found != entries.end()
                      && found->second.uses >= Z3_CONTEXT_REUSE_LIMIT
                      && found->second.active == 0) {
                        z3_context_cache_entry_destroy_(found->second);
                        entries.erase(found);
                        found = entries.end();
                  }
                  if (found != entries.end()) {
                        context_ = found->second.context;
                        ++found->second.uses;
                        ++found->second.active;
                        cached_ = true;
                        return;
                  }
                  if (entries.size() >= Z3_CONTEXT_CACHE_LIMIT) {
                        auto victim = entries.begin();
                        while (victim != entries.end()
                               && victim->second.active != 0) ++victim;
                        if (victim != entries.end()) {
                              z3_context_cache_entry_destroy_(victim->second);
                              entries.erase(victim);
                        }
                  }
                  if (entries.size() < Z3_CONTEXT_CACHE_LIMIT) {
                        context_ = z3_create_context_();
                        z3_context_cache_entry_t entry;
                        entry.context = context_;
                        entry.uses = 1;
                        entry.active = 1;
                        entries.emplace(defn_, entry);
                        cached_ = true;
                        return;
                  }
            }
            context_ = z3_create_context_();
      }

      ~z3_context_lease_t()
      {
            if (!context_) return;
            if (!cached_) {
                  Z3_del_context(context_);
                  return;
            }
            auto found = z3_context_cache.entries.find(defn_);
            if (found == z3_context_cache.entries.end()
                || found->second.context != context_) {
                  Z3_del_context(context_);
                  return;
            }
            if (found->second.active > 0) --found->second.active;
            if (found->second.active == 0
                && found->second.uses >= Z3_CONTEXT_REUSE_LIMIT) {
                  z3_context_cache_entry_destroy_(found->second);
                  z3_context_cache.entries.erase(found);
            }
      }

      Z3_context get() const { return context_; }

      Z3_solver cached_solver()
      {
            if (!cached_) return nullptr;
            auto found = z3_context_cache.entries.find(defn_);
            if (found == z3_context_cache.entries.end()
                || found->second.context != context_
                || found->second.active != 1) return nullptr;
            if (!found->second.solver) {
                  found->second.solver = Z3_mk_simple_solver(context_);
                  Z3_solver_inc_ref(context_, found->second.solver);
            }
            return found->second.solver;
      }

      z3_context_lease_t(const z3_context_lease_t&) = delete;
      z3_context_lease_t& operator=(const z3_context_lease_t&) = delete;

private:
      const class_type*defn_;
      Z3_context context_ = nullptr;
      bool cached_ = false;
};

class z3_solver_lease_t {
public:
      z3_solver_lease_t(Z3_context ctx, Z3_solver cached)
            : ctx_(ctx), solver_(cached), cached_(cached != nullptr)
      {
            if (!solver_) {
                  solver_ = Z3_mk_simple_solver(ctx_);
                  Z3_solver_inc_ref(ctx_, solver_);
            }
            initial_scopes_ = Z3_solver_get_num_scopes(ctx_, solver_);
            Z3_solver_push(ctx_, solver_);
      }

      ~z3_solver_lease_t()
      {
            while (Z3_solver_get_num_scopes(ctx_, solver_) > initial_scopes_)
                  Z3_solver_pop(ctx_, solver_, 1);
            if (!cached_) Z3_solver_dec_ref(ctx_, solver_);
      }

      Z3_solver get() const { return solver_; }

      z3_solver_lease_t(const z3_solver_lease_t&) = delete;
      z3_solver_lease_t& operator=(const z3_solver_lease_t&) = delete;

private:
      Z3_context ctx_;
      Z3_solver solver_;
      unsigned initial_scopes_ = 0;
      bool cached_;
};

/* IEEE 1800-2023 18.5.9: a feasible projection can have more legal
 * completions than another projection. Sample the Cartesian product and
 * test its entire tuple, so rejection conditions the product on legality. */
static Z3_lbool z3_sample_real_uniqueness_(Z3_context ctx,
      Z3_solver base, Z3_optimize opt, const vector<vector<Z3_ast> >&components,
      map<Z3_ast, z3_real_axis_t>&domains,
      const function<z3_rng_stream_t&(Z3_ast)>&axis_rng,
      map<Z3_ast, uint64_t>&samples, const char*&error)
{
      z3_solver_lease_t trial_lease(ctx, nullptr);
      Z3_solver trial = trial_lease.get();
      Z3_params params = Z3_mk_params(ctx);
      Z3_params_inc_ref(ctx, params);
      Z3_params_set_uint(ctx, params, Z3_mk_string_symbol(ctx, "timeout"), 1000);
      Z3_solver_set_params(ctx, trial, params);
      Z3_params_dec_ref(ctx, params);
      Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
      Z3_ast_vector_inc_ref(ctx, assertions);
      for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i)
	    Z3_solver_assert(ctx, trial, Z3_ast_vector_get(ctx, assertions, i));
      Z3_ast_vector_dec_ref(ctx, assertions);

      Z3_ast all_ones = Z3_mk_unsigned_int64(ctx, 0x7ff, Z3_mk_bv_sort(ctx, 11));
      for (const auto&component : components)
	    for (Z3_ast var : component) {
		  Z3_ast exponent = Z3_mk_extract(ctx, 62, 52, var);
		  Z3_solver_assert(ctx, trial, Z3_mk_not(ctx, Z3_mk_eq(ctx, exponent, all_ones)));
	    }
      const auto deadline = chrono::steady_clock::now() + chrono::seconds(5);
      Z3_lbool feasible = Z3_solver_check(ctx, trial);
      if (feasible != Z3_L_TRUE) {
	    if (feasible == Z3_L_UNDEF)
		  error = "the solver returned UNKNOWN before fixed real uniqueness sampling";
	    return feasible;
      }

      static const unsigned attempt_cap = 4096;
      for (const auto&component : components) {
	    vector<pair<double, double> > intervals;
	    uint64_t product = 1;
	    for (Z3_ast var : component) {
		  auto&axis = domains[var];
		  double lower, upper;
		  if (!z3_real_interval_endpoints_(axis.bounds, lower, upper))
			return Z3_L_FALSE;
		  intervals.emplace_back(lower, upper);
		  if (!axis.has_points && lower == upper) {
			axis.points.push_back(lower);
			axis.has_points = true;
		  }
		  if (axis.has_points) {
			auto first = lower_bound(axis.points.begin(), axis.points.end(), lower);
			auto last = upper_bound(first, axis.points.end(), upper);
			vector<double> points(first, last);
			axis.points.swap(points);
			if (axis.points.empty()) return Z3_L_FALSE;
		  }
		  if (axis.has_points && product <= ENUM_DOMAIN_CAP / axis.points.size())
			product *= axis.points.size();
		  else
			product = 0;
	    }

	    vector<uint64_t> bits(component.size());
	    vector<Z3_ast> pins(component.size());
	    auto form_tuple = [&](bool enumerate, uint64_t ordinal) {
		  for (size_t i = 0; i < component.size(); ++i) {
			Z3_ast var = component[i];
			const auto&axis = domains.at(var);
			double value;
			if (axis.has_points) {
			      uint64_t index = 0;
			      if (enumerate) {
				    index = ordinal % axis.points.size();
				    ordinal /= axis.points.size();
			      } else if (!axis_rng(var).try_uniform_u64(axis.points.size(), index)) {
				    return false;
			      }
			      value = axis.points[index];
			} else {
			      value = z3_draw_real_interval_(intervals[i].first, intervals[i].second,
							     axis_rng(var));
			}
			bits[i] = z3_real_bits_(value == 0.0 ? 0.0 : value);
			pins[i] = Z3_mk_eq(ctx, var,
			      Z3_mk_unsigned_int64(ctx, bits[i], Z3_get_sort(ctx, var)));
		  }
		  return true;
	    };

	    const bool enumerate = product != 0;
	    vector<uint64_t> legal;
	    bool drawn = false;
	    const uint64_t attempts = enumerate ? product : attempt_cap;
	    uint64_t attempt = 0;
	    for (; attempt < attempts; ++attempt) {
		  if (chrono::steady_clock::now() >= deadline) break;
		  if (!form_tuple(enumerate, attempt)) {
			error = "fixed real uniqueness exhausted its unbiased RNG draw budget";
			return Z3_L_UNDEF;
		  }
		  feasible = Z3_solver_check_assumptions(ctx, trial, pins.size(), pins.data());
		  if (feasible == Z3_L_UNDEF) {
			error = "the solver returned UNKNOWN during fixed real uniqueness sampling";
			return feasible;
		  }
		  if (feasible == Z3_L_FALSE) continue;
		  if (enumerate) {
			legal.push_back(attempt);
		  } else {
			drawn = true;
			break;
		  }
	    }
	    if (enumerate && attempt == product) {
		  if (legal.empty()) return Z3_L_FALSE;
		  uint64_t index;
		  if (!axis_rng(component.front()).try_uniform_u64(legal.size(), index)) {
			error = "fixed real uniqueness exhausted its unbiased RNG draw budget";
			return Z3_L_UNDEF;
		  }
		  drawn = form_tuple(true, legal[index]);
	    }
	    if (!drawn) {
		  error = "fixed real uniqueness exhausted its tuple sampling budget";
		  return Z3_L_UNDEF;
	    }
	    for (size_t i = 0; i < component.size(); ++i) {
		  Z3_solver_assert(ctx, trial, pins[i]);
		  Z3_solver_assert(ctx, base, pins[i]);
		  Z3_optimize_assert(ctx, opt, pins[i]);
		  samples.emplace(component[i], bits[i]);
	    }
      }
      return Z3_L_TRUE;
}

static int z3_solve_pass_(const class_type* defn, vvp_cobject* cobj,
			      z3_rng_stream_t& root_rng,
                      const vector<string>& extra_ir,
                      const vector<uint64_t>& slot_vals,
                      const vector<vvp_vector4_t>& class_slot_vals,
                      const std::map<std::pair<unsigned,unsigned>,uint64_t>* dyn_sizes,
                      std::vector<Z3Builder::DynForeach>* dyn_out,
                      const std::vector<bool>* prop_active,
                      bool include_class_constraints,
                      z3_object_graph_t*graph = nullptr,
                      map<vvp_cobject*, unique_ptr<z3_rng_stream_t> >*streams = nullptr,
                      const vector<vvp_object_t>*object_vals = nullptr,
                      bool row_pass = false,
                      vector<map<pair<unsigned,unsigned>,uint64_t> >*
			    size_candidates_out = nullptr,
                      bool size_candidates_only = false,
                      bool hard_probe_only = false,
                      uint64_t*completion_count_out = nullptr)
{
      if (z3_solve_trace(defn)) {
	    fprintf(stderr,
		    "trace z3-solve: begin class=%s props=%zu constraints=%zu extra=%zu slots=%zu dyn=%d\n",
		    defn ? defn->class_name().c_str() : "<scope>",
		    defn ? defn->property_count() : 0,
		    defn ? defn->constraint_count() : 0, extra_ir.size(), slot_vals.size(),
		    dyn_sizes ? 1 : 0);
	    for (size_t i = 0; i < extra_ir.size(); ++i)
		  fprintf(stderr, "trace z3-solve: extra[%zu]=%s\n",
			  i, extra_ir[i].c_str());
	    for (size_t i = 0; i < slot_vals.size(); ++i)
		  fprintf(stderr, "trace z3-solve: slot[%zu]=0x%llx\n",
			  i, (unsigned long long)slot_vals[i]);
	    fflush(stderr);
      }
      bool reuse_context = z3_context_reuse_eligible_(defn, cobj, graph,
            extra_ir, slot_vals, prop_active, include_class_constraints,
            class_slot_vals, dyn_sizes, row_pass, object_vals);
      z3_context_lease_t context_lease(defn, reuse_context);
      Z3_context ctx = context_lease.get();

      Z3Builder builder(ctx, defn, cobj, graph);
      builder.object_vals = object_vals;
      builder.prop_active = prop_active;
      builder.dyn_sizes = dyn_sizes;
      builder.row_pass = row_pass;
	  auto add_compact_wide_randc = [&](const class_type*type, unsigned pid,
					 unsigned idx) {
		unsigned width = type->property_vec4_width(pid);
		if (type->property_is_randc(pid)
		    && !type->property_is_static(pid)
		    && type->property_dimensions(pid).empty()
		    && width > 20 && width <= 32)
		      builder.get_prop_var(idx, width);
	  };
	  if (graph) {
		for (unsigned idx = 0; idx < graph->properties.size(); ++idx) {
		      const auto&property = graph->properties[idx];
		      add_compact_wide_randc(property.object->get_defn(),
			    property.pid, idx);
		}
	  } else if (defn && cobj) {
		for (unsigned pid = 0; pid < defn->property_count(); ++pid)
		      add_compact_wide_randc(defn, pid, pid);
	  }
      map<pair<unsigned,unsigned>, uint64_t> uniform_fixed_array_sizes;
      bool uniform_fixed_array_elements_ready = false;
      if (graph) {
            /* A staged leaf may be unconstrained by IR. Materialized dynamic
             * ELEM selections still need solver variables so this stage owns
             * their diversity and exactly one randc history event. */
            for (const auto&scope : graph->objects)
                  if (scope.staged_selection)
                        for (const auto&ref : scope.staged_active) {
                              if (ref.kind != vvp_z3_ref_s::ELEM) continue;
                              unsigned idx = graph->intern(scope.object,
                                                          ref.property);
                              const string&type = scope.object->get_defn()
                                    ->property_base_type(ref.property);
                              if (type.empty()
                                  || (type[0] != 'D' && type[0] != 'Q'))
                                    continue;
                              vvp_object_t container;
                              scope.object->get_object(ref.property,
                                                       container, 0);
                              vvp_darray*array = container.peek<vvp_darray>();
                              if (!array || ref.leaf >= array->get_size())
                                    continue;
                              vvp_vector4_t word;
                              array->get_word(ref.leaf, word);
                              if (word.size())
                                    builder.get_elem_var(idx, word.size(),
                                                         ref.leaf);
                        }
      }
      auto owner_rng = [&](vvp_cobject*owner) -> z3_rng_stream_t& {
            if (!streams || !owner || owner == cobj) return root_rng;
            auto&stream = (*streams)[owner];
            if (!stream) stream.reset(new z3_rng_stream_t(owner));
            return *stream;
      };
      auto property_rng = [&](unsigned idx) -> z3_rng_stream_t& {
            return owner_rng(graph ? graph->properties.at(idx).rng_owner : cobj);
      };


      // Use Z3 optimize so we can add soft "match random target" constraints
      // to guide solutions toward varied values.
      Z3_optimize opt = Z3_mk_optimize(ctx);
      Z3_optimize_inc_ref(ctx, opt);
      builder.opt = opt; // C7: collect dist soft asserts during build

      // RANDOM-DIST fixes #1/#2/#4: a plain solver mirroring every HARD
      // assertion made on `opt` below (constraints, pins, caps -- never
      // the soft/diversity objectives), so exact feasible-set enumeration
      // and exact weighted dist sampling can ask "is this candidate value
      // jointly feasible" without the overhead/semantics of `opt`'s
      // optimization objectives. Z3_mk_simple_solver (not Z3_mk_solver):
      // measured ~7-8ms cheaper per randomize() call -- the tactic-
      // combinator setup Z3_mk_solver does is unneeded overhead for a
      // quantifier-free bitvector check like every one of these.
      z3_solver_lease_t base_lease(ctx, context_lease.cached_solver());
      Z3_solver base = base_lease.get();
      auto fail_joint = [&](const char*reason) -> int {
            if (reason) fprintf(stderr, "ERROR: global constraint sampling failed: %s.\n", reason);

            Z3_optimize_dec_ref(ctx, opt);
            return Z3PASS_FAILED;
      };
      unsigned class_owners = 0;
      if (graph)
            for (const auto&owner : graph->objects)
                  if (!owner.object->get_defn()->is_struct_type()) ++class_owners;
      const bool exact_joint = class_owners > 1;

      auto parse_owner = [&](const class_type*owner_type, vvp_cobject*owner,
                             const vector<string>&inherited,
                             const vector<string>&extras,
                             const vector<string>&planned_class,
                             const vector<uint64_t>&slots,
                             const vector<vvp_vector4_t>&class_slots,
                             bool use_class, Z3_solver solver, bool optimize,
                             const vvp_z3_object_s*source) {
            builder.defn = owner_type;
            builder.cobj = owner;
            auto add = [&](const string&ir) {
                  if (ir.empty()) return;
                  Z3_ast assertion = parse_constraint_ir(ir, builder);
                  Z3_solver_assert(ctx, solver, assertion);
                  if (optimize) Z3_optimize_assert(ctx, opt, assertion);
            };
            for (const string&ir : inherited) add(ir);
            for (size_t ci = 0; use_class && ci < owner_type->constraint_count(); ++ci)
                  if (!owner || owner->constraint_mode(ci)) {
                        string ir;
                        string error;
                        if (!substitute_class_slots_(owner_type->constraint_ir(ci),
                                                    class_slots, ir, error)) {
                              builder.state_errors.push_back(error);
                              return false;
                        }
                        add(ir);
                  }
            for (const string&source_ir : planned_class) {
                  string ir;
                  string error;
                  if (!substitute_class_slots_(source_ir, class_slots, ir, error)) {
                        builder.state_errors.push_back(error);
                        return false;
                  }
                  add(ir);
            }
            for (const string&source_ir : extras) {
		  string ir;
		  string error;
		  if (!substitute_function_slots_(source_ir,
			  source ? source->slot_words : class_slots, ir, error)) {
			builder.state_errors.push_back(error);
			return false;
		  }
                  if (source && ir.find("(qforeach ") != string::npos) {
                        string expanded;
                        if (!expand_state_foreach_(ir, source->slot_words,
                            source->object_vals, owner, source->selection(),
                            expanded, graph)) return false;
                        add(expanded);
                  } else add(substitute_slots(ir, slots));
            }
            return true;
      };
      vector<const vvp_z3_object_s*> priorities;
      if (graph) {
            for (const auto&owner : graph->objects) priorities.push_back(&owner);
            stable_sort(priorities.begin(), priorities.end(),
                  [](const vvp_z3_object_s*a, const vvp_z3_object_s*b) {
                        size_t n = min(a->priority.size(), b->priority.size());
                        for (size_t i = 0; i < n; ++i)
                              if (a->priority[i] != b->priority[i])
                                    return a->priority[i] < b->priority[i];
                        return a->priority.size() > b->priority.size();
                  });
      }
      auto parse_problem = [&](Z3_solver solver, bool optimize) {
            if (graph) {
                  for (const auto*owner : priorities)
                  {
                        builder.object_vals = &owner->object_vals;
                        if (!parse_owner(owner->object->get_defn(), owner->object,
                              owner->inherited_ir, owner->extra_ir,
                              owner->planned_class_ir, owner->slot_vals,
                              owner->class_slot_vals,
                              owner->include_class_constraints, solver, optimize, owner))
                              return false;
                  }
            } else {
                  if (!parse_owner(defn, cobj, {}, extra_ir, {}, slot_vals,
                                   class_slot_vals, include_class_constraints,
                                   solver, optimize, nullptr))
                        return false;
            }
            builder.defn = defn;
            builder.cobj = cobj;
            return true;
      };
      if (!parse_problem(base, true)) {
            if (!builder.state_errors.empty() && !hard_probe_only)
                  fprintf(stderr, "ERROR: constraint state read: %s.\n",
                          builder.state_errors.front().c_str());
            return fail_joint(nullptr);
      }
      if (!builder.state_errors.empty()) {
            if (!hard_probe_only)
                  fprintf(stderr, "ERROR: constraint state read: %s.\n",
                          builder.state_errors.front().c_str());
            return fail_joint(nullptr);
      }
      bool active_real_property = any_of(builder.prop_vars.begin(),
	    builder.prop_vars.end(), [&](const Z3Builder::PropVar&pv) {
		  return pv.is_real && rand_scalar_active_(builder, prop_active, pv.idx);
	    });
      if (exact_joint && active_real_property)
	    return fail_joint("joint class-graph randomization with rand real is not yet supported");
      if (builder.size_vars.empty() && !builder.elem_vars.empty()) {
	    bool eligible = true;
	    map<pair<unsigned,unsigned>, uint64_t> sizes;
	    // Fixed unpacked ranks share flat class storage and solver element IDs.
	    for (const auto&ev : builder.elem_vars) {
		  if (ev.nested || ev.leaf != 0) {
			eligible = false;
			break;
		  }
		  const class_type*type = builder.type(ev.idx);
		  unsigned pid = builder.local_index(ev.idx);
		  const string&base_type = type->property_base_type(pid);
		  uint64_t size = type->property_array_size(pid);
		  random_container_desc_t desc = random_container_desc_(base_type);
		  pair<unsigned,unsigned> id = make_pair(ev.idx, 0u);
		  if (type->property_dimensions(pid).empty()
		      || type->property_is_dyn2(pid) || base_type.empty()
		      || base_type[0] == 'D' || base_type[0] == 'Q'
		      || base_type[0] == 'M'
		      || (!desc.elem_integral && !type->property_is_enum(pid))
		      || size == 0 || ev.elem >= size) {
			eligible = false;
			break;
		  }
		  vvp_cobject*owner = builder.object(ev.idx);
		  vvp_vector4_t current;
		  if (!owner) {
			eligible = false;
			break;
		  }
		  owner->get_vec4(pid, current, ev.elem);
		  if (current.size() != ev.width) {
			eligible = false;
			break;
		  }
		  sizes[id] = size;
	    }
	    if (eligible && !sizes.empty()) {
		  // Unreferenced leaves are independent free factors: randomize_cobject_
		  // has already prefilled them, and no constraint expression can couple
		  // them to the referenced solver variables without materializing a
		  // corresponding ElemVar. Do not expand a large fixed array just to pin
		  // those unrelated leaves into the joint sample.
			uniform_fixed_array_sizes = std::move(sizes);
			uniform_fixed_array_elements_ready = true;
	    }
      }
      if (graph && !graph->valid) {
            fprintf(stderr, "ERROR: global constraint references invalid object storage.\n");

            Z3_optimize_dec_ref(ctx, opt);
            return Z3PASS_FAILED;
      }
      if (dyn_out)
	    *dyn_out = builder.dyn_foreach;
      const bool defer_joint = exact_joint && !dyn_sizes && !builder.dyn_foreach.empty();

      const bool defer_nested_elements = (!dyn_sizes || builder.row_pass)
	    && any_of(builder.dyn_foreach.begin(), builder.dyn_foreach.end(),
		  [](const Z3Builder::DynForeach&loop) { return loop.rows; });

      // STATE VARIABLES (IEEE 1800-2017 18.3). Every class property the
      // constraints mention became a solver variable while the IR was
      // parsed, whether or not this call randomizes it. Pin the ones it
      // does not — a plain non-rand property, a property frozen with
      // rand_mode(0) (18.8), or one left out of randomize(a, b) (18.11)
      // — to the value it holds right now, so the solver reads it as a
      // constant instead of choosing it. The pins go on before the
      // objectives below, which then skip the same properties: an
      // inactive variable gets no diversity target and no write-back.
      for (auto& pv : builder.prop_vars) {
	    if (rand_scalar_active_(builder, prop_active, pv.idx)) continue;
	    Z3_sort sort = Z3_mk_bv_sort(ctx, pv.width);
	    Z3_ast cv = Z3_mk_unsigned_int64(ctx,
		  pv.is_real
			? cobj_prop_real_bits_(builder.object(pv.idx),
					   builder.local_index(pv.idx))
			: cobj_prop_bits(builder.object(pv.idx),
					 builder.local_index(pv.idx)), sort);
	    Z3_ast eq = Z3_mk_eq(ctx, pv.var, cv);
	    Z3_optimize_assert(ctx, opt, eq);
	    Z3_solver_assert(ctx, base, eq);
      }
	// Legacy state-only object-element reads retain their current values.
	// Active graph references have already become canonical PropVars.
      for (auto& qv : builder.qelem_vars) {
	    Z3_sort qs = Z3_mk_bv_sort(ctx, qv.width);
	    Z3_ast qcv = Z3_mk_unsigned_int64(ctx,
		  cobj_qelem_member_bits(builder.object(qv.qprop), builder.local_index(qv.qprop), qv.elem, qv.member), qs);
	    Z3_ast qeq = Z3_mk_eq(ctx, qv.var, qcv);
	    Z3_optimize_assert(ctx, opt, qeq);
	    Z3_solver_assert(ctx, base, qeq);
      }
      for (auto& mv : builder.member_vars) {
	    if (rand_member_active_(builder, prop_active,
				    mv.outer, mv.member))
		  continue;
	    Z3_sort sort = Z3_mk_bv_sort(ctx, mv.width);
	    Z3_ast cv = Z3_mk_unsigned_int64(ctx,
		  cobj_member_bits(builder.object(mv.outer), builder.local_index(mv.outer), mv.member), sort);
	    Z3_ast eq = Z3_mk_eq(ctx, mv.var, cv);
	    Z3_optimize_assert(ctx, opt, eq);
	    Z3_solver_assert(ctx, base, eq);
      }
      for (auto&av : builder.member_elem_vars) {
	    if (rand_member_elem_active_(builder, prop_active, av.outer,
					av.member, av.elem))
		  continue;
	    Z3_sort sort = Z3_mk_bv_sort(ctx, av.width);
	    vvp_vector4_t value;
	    Z3_ast cv = cobj_member_elem_vec4_(builder.object(av.outer),
		  builder.local_index(av.outer), av.member, av.elem, value)
		  ? z3_vec4_constant_(ctx, value, av.width) : nullptr;
	    if (!cv) cv = Z3_mk_unsigned_int64(ctx, 0, sort);
	    Z3_ast eq = Z3_mk_eq(ctx, av.var, cv);
	    Z3_optimize_assert(ctx, opt, eq);
	    Z3_solver_assert(ctx, base, eq);
      }
      for (auto& ev : builder.elem_vars) {
	    if (rand_elem_var_active_(builder, prop_active, ev))
		  continue;
	    Z3_sort sort = Z3_mk_bv_sort(ctx, ev.width);
	    vvp_vector4_t value;
	    Z3_ast cv = cobj_elem_vec4_(builder.object(ev.idx),
	          builder.local_index(ev.idx), ev.elem, value,
	          ev.nested ? ev.leaf : 0)
	          ? z3_vec4_constant_(ctx, value, ev.width) : nullptr;
	    // A selected X/Z state leaf is rejected by the guarded state check.
	    // Keep a typed placeholder for unselected leaves so they do not lose
	    // their identity while the selector is solved.
	    if (!cv) cv = Z3_mk_unsigned_int64(ctx, 0, sort);
	    Z3_ast eq = Z3_mk_eq(ctx, ev.var, cv);
	    Z3_optimize_assert(ctx, opt, eq);
	    Z3_solver_assert(ctx, base, eq);
      }
      for (auto& sv : builder.size_vars) {
	      // Row-size pass: only the row sizes are free; the outer size (and
	      // every other array) keeps the size the first pass produced.
	    bool pin_in_row_pass = builder.row_pass
		  && !(sv.leaf > 0 && builder.type(sv.idx)->property_is_dyn2(
			builder.local_index(sv.idx)));
	    if (!pin_in_row_pass
		&& rand_size_active_(builder, prop_active, sv.idx, sv.leaf)) continue;
	    Z3_sort s32 = Z3_mk_bv_sort(ctx, 32);
	    Z3_ast cv = Z3_mk_unsigned_int64(ctx,
		  cobj_darray_size(builder.object(sv.idx),
			builder.local_index(sv.idx), sv.leaf), s32);
	    Z3_ast eq = Z3_mk_eq(ctx, sv.var, cv);
	    Z3_optimize_assert(ctx, opt, eq);
	    Z3_solver_assert(ctx, base, eq);
      }

      // IEEE 1800-2017/2023 18.4: randomized enum values belong to the
      // declared literal set, whether reached directly, through a struct, or
      // as an active dynamic-array element.
      vector<Z3_ast> enum_domains;
      auto enum_domain_for = [&](const class_type*type, unsigned pid,
                                 unsigned width, Z3_ast variable) -> Z3_ast {
            if (!type || !type->property_is_enum(pid)) return nullptr;
            vector<Z3_ast> literals;
            for (const auto&value : type->property_enum_values(pid)) {
                  Z3_ast literal;
                  if (!vec4_to_bv_const_(ctx, value, width, literal)) continue;
                  literals.push_back(Z3_mk_eq(ctx, variable, literal));
            }
            return literals.empty() ? Z3_mk_false(ctx)
                  : literals.size() == 1 ? literals.front()
                  : Z3_mk_or(ctx, (unsigned)literals.size(), literals.data());
      };
      auto add_enum_domain = [&](const class_type*type, unsigned pid,
                                 unsigned width, Z3_ast variable) {
            Z3_ast domain = enum_domain_for(type, pid, width, variable);
            if (!domain) return;
            enum_domains.push_back(domain);
            Z3_optimize_assert(ctx, opt, domain);
            Z3_solver_assert(ctx, base, domain);
      };
      // This includes a non-rand enum made random by an argument list or by
      // scope randomization (IEEE 18.11, 18.12).
      for (const auto&pv : builder.prop_vars)
	    if (!pv.is_real && rand_scalar_active_(builder, prop_active, pv.idx))
		  add_enum_domain(builder.type(pv.idx), builder.local_index(pv.idx),
                                  pv.width, pv.var);
      for (const auto&ev : builder.elem_vars)
            if (rand_elem_var_active_(builder, prop_active, ev))
                  add_enum_domain(builder.type(ev.idx), builder.local_index(ev.idx),
                                  ev.width, ev.var);
      for (const auto&mv : builder.member_vars) {
            if (!rand_member_active_(builder, prop_active, mv.outer, mv.member)) continue;
            vvp_cobject*owner = cobj_struct_prop(builder.object(mv.outer),
                                                builder.local_index(mv.outer));
            add_enum_domain(owner ? owner->get_defn() : nullptr,
                            mv.member, mv.width, mv.var);
      }

      // Dynamic-container size variables are bounded by a pragmatic hard cap
      // so an under-constrained `.size() > k` cannot demand a huge
      // allocation. A bounded queue additionally carries its declared
      // maximum count in the Q descriptor; violating that bound is UNSAT.
      for (auto& sv : builder.size_vars) {
	    Z3_sort s32 = Z3_mk_bv_sort(ctx, 32);
	    uint64_t cap_value = random_container_size_cap_(sv.container_type);
            if (exact_joint) {
                  // Keep only the declared queue bound in the solution space.
                  // A practical allocation limit must fail, not bias sizes.
                  random_container_desc_t desc = random_container_desc_(sv.container_type);
                  if (!desc.is_queue || !desc.max_size) continue;
                  cap_value = desc.max_size;
            }
	    Z3_ast cap = Z3_mk_unsigned_int64(ctx, cap_value, s32);
	    Z3_ast le = Z3_mk_bvule(ctx, sv.var, cap);
	    Z3_optimize_assert(ctx, opt, le);
	    Z3_solver_assert(ctx, base, le);
      }
	/* If the selected size makes a deferred dynamic foreach infeasible,
	 * retry only sizes that satisfy the size-only constraints. Keep this
	 * enumeration lazy: the first expanded solve is still the common path. */
      if (size_candidates_only) {
	    if (size_candidates_out) size_candidates_out->clear();
	    bool eligible = !builder.row_pass && !builder.dyn_foreach.empty();
	    vector<pair<unsigned,unsigned> > ids_for_enum;
	    vector<Z3_ast> size_vars_for_enum;
	    for (const auto&loop : builder.dyn_foreach) {
		  if (loop.nested || loop.rows) { eligible = false; break; }
		  pair<unsigned,unsigned> id = make_pair(loop.pidx, loop.leaf);
		  if (find(ids_for_enum.begin(), ids_for_enum.end(), id)
		      != ids_for_enum.end()) continue;
		  const Z3Builder::SizeVar*selected = nullptr;
		  for (const auto&sv : builder.size_vars)
			if (sv.idx == id.first && sv.leaf == id.second) {
			      selected = &sv;
			      break;
			}
		  if (!selected) { eligible = false; break; }
		  ids_for_enum.push_back(id);
		  size_vars_for_enum.push_back(selected->var);
	    }
	    const char*reason = nullptr;
	    if (eligible && !size_vars_for_enum.empty() && size_candidates_out) {
		  vector<vector<uint64_t> > values;
		  size_t cap = size_vars_for_enum.size() == 1
			? (size_t)RANDOM_CONTAINER_SIZE_CAP + 1
			: (size_t)ENUM_DOMAIN_CAP;
		  Z3_lbool result = z3_enumerate_joint_(ctx, base,
			size_vars_for_enum, cap, values, reason);
		  if (result == Z3_L_TRUE) {
			for (const vector<uint64_t>&tuple : values) {
			      map<pair<unsigned,unsigned>,uint64_t> candidate;
			      for (size_t i = 0; i < ids_for_enum.size(); ++i)
				    candidate[ids_for_enum[i]] = tuple[i];
			      size_candidates_out->push_back(candidate);
			}
		  } else if (result == Z3_L_UNDEF) {
			fprintf(stderr, "ERROR: dynamic size candidate enumeration "
			      "is indeterminate%s%s.\n", reason ? ": " : "",
			      reason ? reason : "");
		  }
	    }
	    bool have_candidates = size_candidates_out
		  && !size_candidates_out->empty();
	    Z3_optimize_dec_ref(ctx, opt);
	    return have_candidates ? Z3PASS_SAT_CURRENT : Z3PASS_FAILED;
      }
      // Element pass: sizes were solved (and written back) in the size
      // pass — pin them so the re-solve cannot move them.
      map<pair<unsigned,unsigned>, uint64_t> uniform_dynamic_sizes;
      bool uniform_dynamic_size_domains_ready = false;
      map<pair<unsigned,unsigned>, vector<uint64_t> > uniform_dynamic_size_domains;
      map<pair<unsigned,unsigned>, uint64_t> uniform_dynamic_size_minimum;
      map<pair<unsigned,unsigned>, uint64_t> uniform_dynamic_size_maximum;
      map<pair<unsigned,unsigned>, pair<unsigned,uint64_t> >
	    uniform_dynamic_size_element_weights;
      set<Z3_ast> uniform_dynamic_padding_vars;
      bool uniform_dynamic_size_unique = dyn_sizes && !builder.row_pass
	    && cobj && !exact_joint && builder.order_pairs.empty()
	    && builder.dist_specs.empty()
	    && (builder.pending_soft.empty() || builder.any_soft_kw_assert())
	    && builder.member_vars.empty() && builder.member_elem_vars.empty()
	    && builder.qelem_vars.empty() && builder.dyn_foreach.empty()
	    && builder.state_checks.empty() && builder.absent_elems.empty();
      for (const auto&pv : builder.prop_vars)
	    if (rand_scalar_active_(builder, prop_active, pv.idx)
		&& (pv.is_real || pv.width == 0 || pv.width > 64
		    || builder.type(pv.idx)->property_is_randc(
			  builder.local_index(pv.idx))))
		  uniform_dynamic_size_unique = false;
      vector<Z3_ast> uniform_size_vars;
      vector<pair<unsigned,unsigned> > uniform_size_ids;
      if (uniform_dynamic_size_unique) {
	    for (const auto&sv : builder.size_vars) {
		  if (!rand_size_active_(builder, prop_active, sv.idx, sv.leaf))
			continue;
		  const class_type*type = builder.type(sv.idx);
		  unsigned pid = builder.local_index(sv.idx);
		  const string&base_type = type->property_base_type(pid);
		  random_container_desc_t desc = random_container_desc_(sv.container_type);
		  if (sv.leaf != 0 || type->property_is_dyn2(pid)
		      || !type->property_dimensions(pid).empty()
		      || base_type.empty() || base_type[0] != 'D'
		      || !desc.elem_integral || desc.elem_width == 0
		      || desc.elem_width > 64 || type->property_is_randc(pid)) {
			uniform_dynamic_size_unique = false;
			break;
		  }
		  uniform_size_vars.push_back(sv.var);
		  uniform_size_ids.push_back(make_pair(sv.idx, sv.leaf));
	    }
	    if (uniform_size_vars.empty()) uniform_dynamic_size_unique = false;
	    if (uniform_dynamic_size_unique) {
		  vector<vector<uint64_t> > values;
		  const char*reason = nullptr;
		  Z3_lbool fixed = z3_enumerate_joint_(ctx, base, uniform_size_vars,
			ENUM_DOMAIN_CAP, values, reason);
		  uniform_dynamic_size_unique = fixed == Z3_L_TRUE
			&& values.size() == 1;
		  if (uniform_dynamic_size_unique) {
			for (size_t i = 0; i < uniform_size_ids.size(); ++i) {
			      auto selected = dyn_sizes->find(uniform_size_ids[i]);
			      if (selected == dyn_sizes->end()
				  || selected->second != values[0][i]) {
				    uniform_dynamic_size_unique = false;
				    uniform_dynamic_sizes.clear();
				    break;
			      }
			      uniform_dynamic_sizes[uniform_size_ids[i]] = values[0][i];
			}
		  }
	    }
      }
      if (dyn_sizes) {
	    for (auto& sv : builder.size_vars) {
		    // In the row-size pass the row sizes are the unknowns.
		  if (builder.row_pass && sv.leaf > 0
		      && builder.type(sv.idx)->property_is_dyn2(
			    builder.local_index(sv.idx))) continue;
		  Z3_sort s32 = Z3_mk_bv_sort(ctx, 32);
		  auto selected_size = dyn_sizes->find(make_pair(sv.idx, sv.leaf));
		  uint64_t value = selected_size != dyn_sizes->end()
			? selected_size->second
			: cobj_darray_size(builder.object(sv.idx),
			      builder.local_index(sv.idx), sv.leaf);
		  Z3_ast cur = Z3_mk_unsigned_int64(ctx, value, s32);
		  Z3_ast eq = Z3_mk_eq(ctx, sv.var, cur);
		  Z3_optimize_assert(ctx, opt, eq);
		  Z3_solver_assert(ctx, base, eq);
	    }
      }

      // Canonical zero padding gives every complete tuple a unique solver
      // representation across correlated direct dynamic arrays. Keep the
      // solver model bounded; arrays with no constrained element leaves are
      // weighted by their independent element cardinality instead.
      const uint64_t uniform_dynamic_array_elem_cap = 512;
      if (!dyn_sizes && !builder.row_pass && cobj && !exact_joint
	  && !builder.size_vars.empty()
	  && builder.order_pairs.empty() && builder.dist_specs.empty()
	  && (builder.pending_soft.empty() || builder.any_soft_kw_assert())
	  && builder.member_vars.empty()
	  && builder.member_elem_vars.empty() && builder.qelem_vars.empty()
	  && builder.dyn_foreach.empty() && builder.state_checks.empty()
	  && builder.absent_elems.empty()) {
	    bool eligible = true;
	    bool has_variable_size = false;
	    uint64_t total_elements = 0;
	    map<pair<unsigned,unsigned>, vector<uint64_t> > domains;
	    map<pair<unsigned,unsigned>, uint64_t> minima, maxima;
	    map<pair<unsigned,unsigned>, unsigned> widths;
	    map<pair<unsigned,unsigned>, pair<unsigned,uint64_t> > element_weights;
	    auto find_size_range = [&](Z3_ast var, uint64_t upper,
		  uint64_t&minimum, uint64_t&maximum, bool&variable) -> bool {
		  if (Z3_solver_check(ctx, base) != Z3_L_TRUE) return false;
		  Z3_sort sort = Z3_mk_bv_sort(ctx, 32);
		  Z3_ast cap = Z3_mk_unsigned_int64(ctx, upper, sort);
		  Z3_ast within_cap = Z3_mk_bvule(ctx, var, cap);
		  if (Z3_solver_check_assumptions(ctx, base, 1, &within_cap)
		      != Z3_L_TRUE) return false;
		  uint64_t low = 0, high = upper;
		  while (low < high) {
			uint64_t middle = low + (high - low) / 2;
			Z3_ast bound = Z3_mk_unsigned_int64(ctx, middle, sort);
			Z3_ast at_most = Z3_mk_bvule(ctx, var, bound);
			Z3_lbool result = Z3_solver_check_assumptions(ctx, base, 1,
			      &at_most);
			if (result == Z3_L_UNDEF) return false;
			if (result == Z3_L_TRUE) high = middle;
			else low = middle + 1;
		  }
		  minimum = low;
		  low = minimum;
		  high = upper;
		  while (low < high) {
			uint64_t middle = low + (high - low + 1) / 2;
			Z3_ast bound = Z3_mk_unsigned_int64(ctx, middle, sort);
			Z3_ast at_least = Z3_mk_bvuge(ctx, var, bound);
			Z3_lbool result = Z3_solver_check_assumptions(ctx, base, 1,
			      &at_least);
			if (result == Z3_L_UNDEF) return false;
			if (result == Z3_L_TRUE) low = middle;
			else high = middle - 1;
		  }
		  maximum = low;
		  variable = minimum < maximum;
		  return true;
	    };
      for (const auto&pv : builder.prop_vars)
	    if (rand_scalar_active_(builder, prop_active, pv.idx)
		&& (pv.is_real || pv.width == 0 || pv.width > 64
		    || builder.type(pv.idx)->property_is_randc(
				builder.local_index(pv.idx))))
			eligible = false;
	    for (const auto&sv : builder.size_vars) {
		  const class_type*type = builder.type(sv.idx);
		  unsigned pid = builder.local_index(sv.idx);
		  const string&base_type = type->property_base_type(pid);
		  random_container_desc_t desc = random_container_desc_(sv.container_type);
		  if (!rand_size_active_(builder, prop_active, sv.idx, sv.leaf)
		      || sv.leaf != 0 || type->property_is_dyn2(pid)
		      || !type->property_dimensions(pid).empty()
		      || base_type.empty() || base_type[0] != 'D'
		      || !desc.elem_integral || desc.elem_width == 0
		      || desc.elem_width > 64
		      || type->property_is_randc(pid)) {
			eligible = false;
			break;
		  }
		  pair<unsigned,unsigned> id = make_pair(sv.idx, sv.leaf);
		  bool has_element_vars = false;
		  for (const auto&ev : builder.elem_vars)
			if (ev.idx == sv.idx && ev.leaf == sv.leaf
			    && !ev.nested
			    && rand_elem_var_active_(builder, prop_active, ev)) {
			      has_element_vars = true;
			      break;
			}
		  vector<uint64_t> domain;
		  uint64_t minimum = 0, maximum = 0;
		  bool size_varies = false;
		  if (has_element_vars) {
			vector<vector<uint64_t> > values;
			const char*reason = nullptr;
			Z3_lbool enumerated = z3_enumerate_joint_(ctx, base,
			      vector<Z3_ast>(1, sv.var), ENUM_DOMAIN_CAP, values, reason);
			if (enumerated != Z3_L_TRUE || values.empty()) {
			      eligible = false;
			      break;
			}
			for (const auto&tuple : values) domain.push_back(tuple[0]);
			sort(domain.begin(), domain.end());
			domain.erase(unique(domain.begin(), domain.end()), domain.end());
			minimum = domain.front();
			maximum = domain.back();
			size_varies = domain.size() > 1;
			if (maximum > uniform_dynamic_array_elem_cap - total_elements) {
			      eligible = false;
			      break;
			}
			total_elements += maximum;
		  } else {
			uint64_t enum_cardinality = 0;
			if (type->property_is_enum(pid)) {
			      vector<uint64_t> literals;
			      for (const auto&value : type->property_enum_values(pid)) {
				    Z3_ast literal;
				    uint64_t bits;
				    if (vec4_to_bv_const_(ctx, value, desc.elem_width,
					  literal)
					&& Z3_get_numeral_uint64(ctx, literal, &bits))
					  literals.push_back(bits);
			      }
			      sort(literals.begin(), literals.end());
			      literals.erase(unique(literals.begin(), literals.end()),
				    literals.end());
			      enum_cardinality = literals.size();
			      if (enum_cardinality == 0
				  || enum_cardinality > UINT32_MAX) {
				    eligible = false;
				    break;
			      }
			}
			if (!find_size_range(sv.var,
			      random_container_size_cap_(sv.container_type),
			      minimum, maximum, size_varies)) {
			      eligible = false;
			      break;
			}
			element_weights[id] =
			      make_pair(desc.elem_width, enum_cardinality);
		  }
		  has_variable_size |= size_varies;
		  if (!domain.empty()) domains[id] = std::move(domain);
		  minima[id] = minimum;
		  maxima[id] = maximum;
		  widths[id] = desc.elem_width;
	    }
	    for (const auto&ev : builder.elem_vars) {
		  if (!rand_elem_var_active_(builder, prop_active, ev)) continue;
		  pair<unsigned,unsigned> id = make_pair(ev.idx, ev.leaf);
		  auto width = widths.find(id);
		  auto minimum = minima.find(id);
		  if (width == widths.end() || minimum == minima.end()
		      || ev.nested || ev.width != width->second
		      || ev.elem >= minimum->second)
			eligible = false;
	    }
	    for (const auto&entry : maxima)
		  if (!element_weights.count(entry.first))
			for (uint64_t elem = 0; eligible && elem < entry.second; ++elem)
			      if (!rand_elem_active_(builder, prop_active,
				    entry.first.first, (unsigned)elem)) eligible = false;
	    // Fixed-size dynamic arrays can still couple element choices. Their
	    // referenced elements use the same bounded joint model as variable sizes.
	    if (eligible && (has_variable_size || total_elements > 0)) {
		  Z3_sort size_sort = Z3_mk_bv_sort(ctx, 32);
		  for (const auto&sv : builder.size_vars) {
			pair<unsigned,unsigned> id = make_pair(sv.idx, sv.leaf);
			if (element_weights.count(id)) continue;
			unsigned width = widths.at(id);
			uint64_t minimum = minima.at(id);
			uint64_t maximum = maxima.at(id);
			const class_type*type = builder.type(sv.idx);
			unsigned pid = builder.local_index(sv.idx);
			for (uint64_t elem = 0; elem < maximum; ++elem) {
			      Z3_ast value = builder.get_elem_var(sv.idx, width,
				    (unsigned)elem);
			      Z3_ast index = Z3_mk_unsigned_int64(ctx, elem, size_sort);
			      Z3_ast active = Z3_mk_bvugt(ctx, sv.var, index);
			      if (elem >= minimum) {
				    Z3_ast zero = Z3_mk_unsigned_int64(ctx, 0,
					  Z3_mk_bv_sort(ctx, width));
				    Z3_ast canonical_terms[2] = {
					  active, Z3_mk_eq(ctx, value, zero)
				    };
				    Z3_ast canonical = Z3_mk_or(ctx, 2, canonical_terms);
				    Z3_solver_assert(ctx, base, canonical);
				    Z3_optimize_assert(ctx, opt, canonical);
				    uniform_dynamic_padding_vars.insert(value);
			      }
			      Z3_ast enum_domain = enum_domain_for(type, pid, width,
				    value);
			      if (enum_domain) {
				    if (elem >= minimum)
					  enum_domain = Z3_mk_implies(ctx, active,
						enum_domain);
				    enum_domains.push_back(enum_domain);
				    Z3_solver_assert(ctx, base, enum_domain);
				    Z3_optimize_assert(ctx, opt, enum_domain);
			      }
				}
		  }
	  uniform_dynamic_size_domains = std::move(domains);
	  uniform_dynamic_size_minimum = std::move(minima);
	  uniform_dynamic_size_maximum = std::move(maxima);
	  uniform_dynamic_size_element_weights = std::move(element_weights);
	  uniform_dynamic_size_domains_ready = true;
	    }
      }

      bool state_check_scope = false;
      Z3_ast any_state_error = nullptr;
      if (!builder.state_checks.empty()) {
            any_state_error = constraint_state_error_disjunction_(
                  builder, 0, builder.state_checks.size());
            Z3_ast no_state_error = Z3_mk_not(ctx, any_state_error);
            // Keep a relaxed copy of the hard problem below this scope. It
            // is used only when the legal solve is UNSAT, to distinguish a
            // selected evaluation error from an ordinary contradiction.
            Z3_solver_push(ctx, base);
            state_check_scope = true;
            Z3_solver_assert(ctx, base, no_state_error);
            Z3_optimize_assert(ctx, opt, no_state_error);
            // Diagnose selected invalid reads before distribution sampling,
            // which otherwise may fail while materializing a dynamic weight.
            if (builder.nonground_weight_state_checks
                && Z3_solver_check(ctx, base) == Z3_L_FALSE) {
                  Z3_solver_pop(ctx, base, 1);
                  Z3_solver_assert(ctx, base, any_state_error);
                  if (Z3_solver_check(ctx, base) == Z3_L_TRUE) {
                        Z3_model model = Z3_solver_get_model(ctx, base);
                        Z3_model_inc_ref(ctx, model);
                        for (const auto&check : builder.state_checks) {
                              Z3_ast value = nullptr;
                              if (Z3_model_eval(ctx, model, check.error, 1, &value)
                                  && value && Z3_get_bool_value(ctx, Z3_simplify(ctx, value)) == Z3_L_TRUE) {
                                    fprintf(stderr, "ERROR: constraint state read: %s.\n", check.message.c_str());
                                    break;
                              }
                        }
                        Z3_model_dec_ref(ctx, model);
                  }
                  Z3_optimize_dec_ref(ctx, opt);
                  return Z3PASS_FAILED;
            }
      }

      if (hard_probe_only) {
            Z3_lbool feasible = Z3_solver_check(ctx, base);
            if (feasible == Z3_L_TRUE && completion_count_out) {
                  *completion_count_out = 0;
                  vector<Z3_ast> semantic_vars;
                  bool real_unsupported = active_real_property
                        || !builder.real_elem_vars.empty();
                  for (const auto&pv : builder.prop_vars)
                        if (!pv.is_real
                            && rand_scalar_active_(builder, prop_active, pv.idx))
                              semantic_vars.push_back(pv.var);
                  for (const auto&ev : builder.elem_vars)
                        if (rand_elem_var_active_(builder, prop_active, ev))
                              semantic_vars.push_back(ev.var);
                  for (const auto&mv : builder.member_vars)
                        if (rand_member_active_(builder, prop_active,
                                               mv.outer, mv.member))
                              semantic_vars.push_back(mv.var);
                  for (const auto&av : builder.member_elem_vars)
                        if (rand_member_elem_active_(builder, prop_active,
                              av.outer, av.member, av.elem))
                              semantic_vars.push_back(av.var);
                  if (!real_unsupported) {
                        if (semantic_vars.empty()) {
                              *completion_count_out = 1;
                        } else {
                              vector<vector<Z3_ast> > stages(1, semantic_vars);
                              uint64_t count = 0;
                              if (z3_bdd_pin_stages_(ctx, base, opt, stages,
                                    nullptr, &count) == Z3_L_TRUE
                                  && count > 0)
                                    *completion_count_out = count;
                        }
                  }
            }
            Z3_optimize_dec_ref(ctx, opt);
            if (feasible == Z3_L_TRUE) return Z3PASS_SAT_CURRENT;
            if (feasible == Z3_L_UNDEF)
                  fprintf(stderr, "ERROR: expanded dynamic size candidate "
                        "proof returned UNKNOWN.\n");
            return Z3PASS_FAILED;
      }

      // Apply queued explicit soft assertions. Dist preferences are retained
      // as structural groups and scheduled below at their solve-before rank.
      auto soft_dropped = [&](const Z3Builder::SoftAssert& sa) -> bool {
	    // A disable affects only preferences below it in priority.
	    if (builder.disabled_soft_refs.empty()) return false;
	    for (const Z3Builder::VarRef&ref : sa.refs)
		  if (builder.soft_ref_disabled(ref, sa.priority)) return true;
	    return false;
      };

      map<pair<unsigned,unsigned>, uint64_t> real_elem_samples;
      set<Z3_ast> sampled_real_vars;
      const bool defer_real_to_element_pass = !dyn_sizes
	    && (!builder.size_vars.empty() || !builder.dyn_foreach.empty());
      if ((!builder.real_elem_vars.empty() || !builder.real_unique_atoms.empty())
	  && !defer_real_to_element_pass) {
	    map<Z3_ast, z3_real_axis_t> domains;
	    vector<vector<Z3_ast> > components;
	    bool staged = !builder.dyn_foreach.empty() || builder.row_pass
		  || (graph && any_of(graph->objects.begin(), graph->objects.end(),
			[](const vvp_z3_object_s&owner) { return owner.staged_selection; }));
	    const bool dynamic_real_element_pass = dyn_sizes && !builder.row_pass
		  && !builder.dynamic_real_elems.empty();
	    if (!z3_fixed_real_domains_(builder, opt, domains, components)
		|| (!dynamic_real_element_pass && staged
		    && (!builder.real_elem_vars.empty() || !components.empty())))
		  return fail_joint(builder.real_unique_atoms.empty()
			? "active fixed real-array leaves require independent hard finite intervals"
			: "fixed real uniqueness is coupled to an unsupported constraint or sampling mode");
	    map<Z3_ast, uint64_t> tuple_samples;
	    if (!components.empty()) {
		  map<Z3_ast, unsigned> owners;
		  for (const auto&leaf : builder.real_elem_vars)
			owners.emplace(leaf.second, leaf.first.first);
		  for (const auto&pv : builder.prop_vars)
			if (pv.is_real) owners.emplace(pv.var, pv.idx);
		  auto axis_rng = [&](Z3_ast var) -> z3_rng_stream_t& {
			return property_rng(owners.at(var));
		  };
		  const char*error = nullptr;
		  if (z3_sample_real_uniqueness_(ctx, base, opt, components, domains,
						 axis_rng, tuple_samples, error) != Z3_L_TRUE)
			return fail_joint(error);
		  for (const auto&sample : tuple_samples)
			sampled_real_vars.insert(sample.first);
	    }
	    // An inactive leaf can make the problem infeasible. Keep that an
	    // ordinary randomize failure and leave the transaction to roll back.
	    if (components.empty() && !builder.real_elem_vars.empty()) {
		  Z3_lbool feasible = Z3_solver_check(ctx, base);
		  if (feasible != Z3_L_TRUE)
			return fail_joint(feasible == Z3_L_FALSE ? nullptr
			      : "the solver returned UNKNOWN before fixed real-array interval sampling");
	    }
	    for (const auto&leaf : builder.real_elem_vars) {
		  Z3_ast var = leaf.second;
		  auto sampled = tuple_samples.find(var);
		  if (sampled != tuple_samples.end()) {
			real_elem_samples.emplace(leaf.first, sampled->second);
			continue;
		  }
		  uint64_t bits = 0;
		  unsigned idx = leaf.first.first;
		  auto domain = domains.find(var);
		  if (domain == domains.end()) {
			// No live constraint uses this leaf. Pin the prefill.
			bits = z3_real_bits_(builder.object(idx)->get_real(
			      builder.local_index(idx), leaf.first.second));
		  } else if (!z3_sample_real_candidate_(ctx, base, var, domain->second.bounds,
							property_rng(idx), bits))
			return fail_joint("could not sample the fixed real-array interval");
		  Z3_ast value = Z3_mk_unsigned_int64(ctx, bits, Z3_get_sort(ctx, var));
		  Z3_ast pin = Z3_mk_eq(ctx, var, value);
		  Z3_solver_assert(ctx, base, pin);
		  Z3_optimize_assert(ctx, opt, pin);
		  real_elem_samples.emplace(leaf.first, bits);
	    }
      }

	// Explicit `soft' constraints are PRIORITISED, not weighted
	// (IEEE 1800-2017 18.5.14.1): when two of them conflict, the one
	// declared later wins outright — no combination of earlier soft
	// constraints can outvote it. Z3 optimises separate soft groups
	// lexicographically in the order the groups are created, so each
	// gets its own group and they are applied in REVERSE declaration
	// order: last declared becomes the first, highest-priority
	// objective. Summing them into one weighted group instead (what
	// this used to do) let `soft v == 3; soft v == 200;' settle on
	// v == 3, silently.
      for (size_t si = builder.pending_soft.size() ; si-- > 0 ; ) {
	    const auto& sa = builder.pending_soft[si];
	    if (!sa.from_soft_kw || soft_dropped(sa)) continue;
	    char w_str[32];
	    snprintf(w_str, sizeof(w_str), "%u", sa.weight);
	    char gname[32];
	    snprintf(gname, sizeof(gname), "soft%u", (unsigned)si);
	    Z3_symbol grp = Z3_mk_string_symbol(ctx, gname);
	    Z3_optimize_assert_soft(ctx, opt, sa.a, w_str, grp);
      }

      // A connected component of direct scalar rand properties is one
      // semantic choice. Direct integral dynamic-array elements join it after
      // proving fixed sizes or canonicalizing a bounded variable-size domain.
      // accept-current fast path mixed with per-property sampling can bias
      // legal tuples, so draw complete component tuples until the resolved
      // constraint solver accepts one. Rejection sampling is uniform over
      // legal tuples, including satisfiable explicit soft preferences.
      // ponytail: exact rejection sampling costs inverse solution density;
      // use exact counting/hash sampling if sparse coupled spaces need bounded
      // runtime.
      vector<vector<Z3_ast> > uniform_joint_components;
      map<Z3_ast, unsigned> uniform_joint_property;
      map<Z3_ast, unsigned> uniform_joint_width;
      set<Z3_ast> uniform_joint_direct_scalars;
      map<Z3_ast, vector<uint64_t> > uniform_joint_domains;
      map<Z3_ast, pair<unsigned,uint64_t> > uniform_joint_dynamic_size_weights;
      map<Z3_ast, uint64_t> uniform_joint_dynamic_size_minimum;
      map<Z3_ast, uint64_t> uniform_joint_dynamic_size_maximum;
      map<Z3_ast, vector<Z3_ast> > uniform_joint_wide_domains;
      bool uniform_joint_eligible = cobj && !exact_joint
	    && builder.order_pairs.empty() && builder.dist_specs.empty()
	    && !active_real_property
	    && (builder.pending_soft.empty() || builder.any_soft_kw_assert())
	    && ((builder.elem_vars.empty() && builder.size_vars.empty())
		|| uniform_dynamic_size_unique
		|| uniform_dynamic_size_domains_ready
		|| uniform_fixed_array_elements_ready)
	    && builder.member_vars.empty() && builder.member_elem_vars.empty()
	    && builder.qelem_vars.empty()
	    && builder.dyn_foreach.empty() && builder.state_checks.empty();
      vector<Z3_ast> active_uniform_vars;
      for (const auto&pv : builder.prop_vars) {
	    if (!rand_scalar_active_(builder, prop_active, pv.idx)) continue;
	    if (pv.width == 0
		|| builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))) {
		  uniform_joint_eligible = false;
		  break;
	    }
	    active_uniform_vars.push_back(pv.var);
	    uniform_joint_property[pv.var] = pv.idx;
	    uniform_joint_width[pv.var] = pv.width;
	    uniform_joint_direct_scalars.insert(pv.var);
      }
      if (uniform_joint_eligible) {
	    for (const auto&ev : builder.elem_vars) {
		  if (!rand_elem_var_active_(builder, prop_active, ev)) continue;
		  pair<unsigned,unsigned> id = make_pair(ev.idx, ev.leaf);
		  const class_type*type = builder.type(ev.idx);
		  unsigned pid = builder.local_index(ev.idx);
		  bool known_size = uniform_dynamic_size_unique
			? uniform_dynamic_sizes.count(id) != 0
			: uniform_dynamic_size_domains_ready
			    && uniform_dynamic_size_domains.count(id) != 0;
		  known_size |= uniform_fixed_array_elements_ready
			&& uniform_fixed_array_sizes.count(id) != 0;
		  bool in_size_range = uniform_dynamic_size_domains_ready
			? (uniform_dynamic_size_maximum.count(id) != 0
			   && ev.elem < uniform_dynamic_size_maximum.at(id))
			: uniform_fixed_array_elements_ready
			? (uniform_fixed_array_sizes.count(id) != 0
			   && ev.elem < uniform_fixed_array_sizes.at(id))
			: true;
		  if ((!uniform_dynamic_size_unique
		       && !uniform_dynamic_size_domains_ready
		       && !uniform_fixed_array_elements_ready)
		      || ev.nested || ev.leaf != 0 || !known_size
		      || !in_size_range || ev.width == 0
		      || type->property_is_randc(pid)) {
			uniform_joint_eligible = false;
			break;
		  }
		  active_uniform_vars.push_back(ev.var);
		  uniform_joint_property[ev.var] = ev.idx;
		  uniform_joint_width[ev.var] = ev.width;
	    }
	    for (const auto&entry : uniform_dynamic_sizes) {
		  const auto&id = entry.first;
		  uint64_t size = entry.second;
		  if (size > UINT_MAX) {
			uniform_joint_eligible = false;
			break;
		  }
		  set<unsigned> expected;
		  set<unsigned> present;
		  for (unsigned elem = 0; elem < size; ++elem)
			if (rand_elem_active_(builder, prop_active, id.first, elem))
			      expected.insert(elem);
		  for (const auto&ev : builder.elem_vars)
			if (ev.idx == id.first && ev.leaf == id.second
			    && !ev.nested
			    && rand_elem_var_active_(builder, prop_active, ev))
			      present.insert(ev.elem);
		  if (expected != present) {
			uniform_joint_eligible = false;
			break;
		  }
	    }
	    if (uniform_dynamic_size_domains_ready) {
		  for (const auto&entry : uniform_dynamic_size_maximum) {
			const auto&id = entry.first;
			if (uniform_dynamic_size_element_weights.count(id)) continue;
			if (entry.second > UINT_MAX) {
			      uniform_joint_eligible = false;
			      break;
			}
			set<unsigned> expected;
			set<unsigned> present;
			for (unsigned elem = 0; elem < entry.second; ++elem)
			      expected.insert(elem);
			for (const auto&ev : builder.elem_vars)
			      if (ev.idx == id.first && ev.leaf == id.second
				  && !ev.nested
				  && rand_elem_var_active_(builder, prop_active, ev))
				    present.insert(ev.elem);
			if (expected != present) {
			      uniform_joint_eligible = false;
			      break;
			}
		  }
		  for (const auto&sv : builder.size_vars) {
			pair<unsigned,unsigned> id = make_pair(sv.idx, sv.leaf);
			auto domain = uniform_dynamic_size_domains.find(id);
			auto weight = uniform_dynamic_size_element_weights.find(id);
			if ((domain == uniform_dynamic_size_domains.end()
			     && weight == uniform_dynamic_size_element_weights.end())
			    || !rand_size_active_(builder, prop_active,
				  sv.idx, sv.leaf)) {
			      uniform_joint_eligible = false;
			      break;
			}
			active_uniform_vars.push_back(sv.var);
			uniform_joint_property[sv.var] = sv.idx;
			uniform_joint_width[sv.var] = 32;
			if (domain != uniform_dynamic_size_domains.end())
			      uniform_joint_domains[sv.var] = domain->second;
			if (weight != uniform_dynamic_size_element_weights.end())
			      uniform_joint_dynamic_size_weights[sv.var] = weight->second;
			if (weight != uniform_dynamic_size_element_weights.end()) {
			      uniform_joint_dynamic_size_minimum[sv.var] =
				    uniform_dynamic_size_minimum.at(id);
			      uniform_joint_dynamic_size_maximum[sv.var] =
				    uniform_dynamic_size_maximum.at(id);
			}
		  }
	    }
      }

      bool has_weighted_dynamic_size =
	    !uniform_joint_dynamic_size_weights.empty();
      if (uniform_joint_eligible
	  && (active_uniform_vars.size() > 1 || has_weighted_dynamic_size)) {
	    vector<vector<Z3_ast> > components;
	    bool include_soft_dependencies = builder.any_soft_kw_assert();
	    if (include_soft_dependencies) Z3_solver_push(ctx, base);
	    if (include_soft_dependencies)
		  for (const auto&sa : builder.pending_soft)
			if (sa.from_soft_kw && !soft_dropped(sa))
			      Z3_solver_assert(ctx, base, sa.a);
	    bool components_found = z3_joint_components_(ctx, base,
		  active_uniform_vars, components);
	    if (include_soft_dependencies) Z3_solver_pop(ctx, base, 1);
	    if (!components_found)
		  components.push_back(active_uniform_vars);
	    for (const auto&component : components) {
		  if (component.size() <= 1
		      && (component.empty()
			  || !uniform_joint_dynamic_size_weights.count(component.front())))
			continue;
		  // Enumerate a small complete unary domain when cheap. Otherwise the
		  // sampler draws from the full bit-vector domain and rejects the whole
		  // tuple against the hard constraints; both proposals are uniform.
		  vector<pair<Z3_ast, vector<Z3_ast> > > wide_domains;
		  for (Z3_ast var : component) {
			if (uniform_joint_width.at(var) <= 64) continue;
			vector<Z3_ast> values;
			if (z3_enumerate_wide_values_(ctx, base, var, values))
			      wide_domains.push_back(make_pair(var, std::move(values)));
		  }
		  for (auto&domain : wide_domains)
			uniform_joint_wide_domains[domain.first] =
			      std::move(domain.second);
		  uniform_joint_components.push_back(component);
	    }
      }
      set<Z3_ast> uniform_sampled_vars;

      z3_t2_cache_joint_plan_(ctx, base, defn, cobj, graph, extra_ir,
            slot_vals, prop_active, include_class_constraints, object_vals,
            &class_slot_vals, row_pass, dyn_sizes != nullptr, exact_joint,
            uniform_joint_eligible, builder, active_uniform_vars,
            uniform_joint_components, uniform_joint_property,
            uniform_joint_width, uniform_joint_direct_scalars);

      string t1_key;
      bool t1_keyable = z3_t1_graph_eligible_(graph, defn, cobj)
            && !row_pass && !dyn_sizes
            && z3_t1_call_key_(defn, cobj, extra_ir, slot_vals, prop_active,
                               include_class_constraints, object_vals,
                               &class_slot_vals, t1_key);
      bool t1_cached = false;
      if (t1_keyable) {
            auto owner = z3_t1_cached_plans.find(defn);
            if (owner != z3_t1_cached_plans.end()) {
                  auto old = owner->second.find(t1_key);
                  t1_cached = old != owner->second.end()
                        && old->second.classified;
            }
      }
      if (t1_keyable && !t1_cached) {
            z3_t1_cached_plan_t plan;
            plan.classified = true;
            bool scalar = z3_t1_scalar_class_(defn, cobj)
                  && builder.prop_vars.size() == 1
                  && builder.prop_vars.front().idx == 0
                  && !builder.prop_vars.front().is_real
                  && builder.prop_vars.front().width
                        == defn->property_vec4_width(0)
                  && rand_scalar_active_(builder, prop_active, 0)
                  && builder.member_vars.empty()
                  && builder.member_elem_vars.empty()
                  && builder.elem_vars.empty()
                  && builder.size_vars.empty()
                  && builder.qelem_vars.empty()
                  && builder.dyn_foreach.empty()
                  && builder.absent_elems.empty()
                  && builder.state_checks.empty()
                  && builder.real_bounds.empty()
                  && builder.pending_soft.empty()
                  && builder.order_pairs.empty()
                  && builder.dist_specs.size() <= 1
                  && !active_real_property;
            if (scalar) {
                  const auto&pv = builder.prop_vars.front();
                  plan.width = pv.width;
                  if (builder.dist_specs.empty()) {
                        if (!z3_enumerate_domain(ctx, base, pv.var,
                              pv.width, plan.values))
                              plan.values.clear();
                  } else {
                        const auto&spec = builder.dist_specs.front();
                        // The soft fallback is unused when exact resolution succeeds.
                        // Only cache literal weights; state-only weights can change between calls.
                        bool dist_ok = spec.exact_supported
                              && !spec.requires_large_exact
                              && spec.state_weights && !spec.weight_state_refs
                              && !spec.disableable
                              && !spec.real_subject && spec.guards.empty()
                              && spec.subject == pv.var;
                        size_t span_total = 0;
                        for (const auto&branch : spec.branches) {
                              if (!branch.weight) continue;
                              if (branch.is_default || branch.weight_expression
                                  || branch.value_width == 0
                                  || branch.value_width > 64) {
                                    dist_ok = false;
                                    break;
                              }
                              uint64_t span = 1;
                              if (branch.is_range) {
                                    if (branch.hi < branch.lo) continue;
                                    span = branch.hi - branch.lo + 1;
                                    if (span == 0 || span > 512) {
                                          dist_ok = false;
                                          break;
                                    }
                              }
                              if (span > 1024 - span_total) {
                                    dist_ok = false;
                                    break;
                              }
                              span_total += (size_t)span;
                        }
                        if (dist_ok) {
                              z3_rng_stream_t unused_rng(cobj);
                              uint64_t ignored = 0;
                              bool indeterminate = false;
                              bool exact = z3_resolve_dist_exact(ctx, base,
                                    opt, spec, unused_rng, ignored, false,
                                    true, &indeterminate, &plan);
                              if (!exact || !plan.weighted
                                  || plan.items.empty()) {
                                    plan.weighted = false;
                                    plan.total_weight = 0;
                                    plan.items.clear();
                              }
                        }
                  }
            }
            if (z3_t1_cached_plan_count >= Z3_FAST_PATH_CACHE_LIMIT) {
                  z3_t1_cached_plans.clear();
                  z3_t1_cached_plan_count = 0;
            }
            z3_t1_cached_plans[defn][t1_key] = std::move(plan);
            ++z3_t1_cached_plan_count;
      }

      // Check if the already-randomized values satisfy all hard constraints.
      // Use a temporary solver for this fast-path check (opt is slow for pure
      // feasibility when we already have a candidate). RANDOM-DIST
      // performance fix: Z3_mk_simple_solver skips the tactic-combinator
      // setup Z3_mk_solver does (irrelevant for this quantifier-free
      // bitvector check) -- measured ~7-8ms cheaper per randomize() call.
      if (!exact_joint && !active_real_property && builder.real_elem_vars.empty()) {
	    Z3_solver chk = Z3_mk_simple_solver(ctx);
	    Z3_solver_inc_ref(ctx, chk);
	      // If the current candidate satisfies every active explicit soft
	      // constraint as well as the hard set, no other model can improve
	      // the lexicographic soft objective.  Treat the soft expressions as
	      // hard only in this candidate check; conflicting or unsatisfied soft
	      // constraints still fall through to the normal Optimize solve.
	      // This preserves 18.5.14.1 priority semantics while avoiding an
	      // expensive Optimize context for the common UVM case where callers
	      // pre-fill all of a transaction's preferred default values.
	    const size_t precheck_soft_count = builder.pending_soft.size();
	    for (size_t si = 0; si < precheck_soft_count; ++si) {
		  const auto& sa = builder.pending_soft[si];
		  if (!sa.from_soft_kw || soft_dropped(sa)) continue;
		  /* `chk' is independent of the main hard solver, so it does not
		   * inherit the alias==raw clauses that preserve signed constant
		   * occurrence metadata. Ground those aliases in the soft expression
		   * itself; otherwise chk can choose an alias equal to the random
		   * prefill and incorrectly take the accept-current fast path. */
		  Z3_solver_assert(ctx, chk,
				   builder.resolve_constant_aliases(sa.a));
	    }
	    bool saved_collect_preferences = builder.collect_preferences;
	    builder.collect_preferences = false;
	    if (!parse_problem(chk, false)) {
                  Z3_solver_dec_ref(ctx, chk);
                  return fail_joint(nullptr);
            }
	    builder.collect_preferences = saved_collect_preferences;
	    for (auto& pv : builder.prop_vars) {
		  uint64_t bits = pv.is_real
			? cobj_prop_real_bits_(builder.object(pv.idx),
					   builder.local_index(pv.idx))
			: cobj_prop_bits(builder.object(pv.idx),
					 builder.local_index(pv.idx));
		  Z3_sort sort = Z3_mk_bv_sort(ctx, pv.width);
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, bits, sort);
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, pv.var, cv));
	    }
	    for (auto& qv : builder.qelem_vars) {
		  uint64_t qb = cobj_qelem_member_bits(builder.object(qv.qprop), builder.local_index(qv.qprop),
						       qv.elem, qv.member);
		  Z3_sort qs = Z3_mk_bv_sort(ctx, qv.width);
		  Z3_ast qcv = Z3_mk_unsigned_int64(ctx, qb, qs);
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, qv.var, qcv));
	    }
	    for (auto& mv : builder.member_vars) {
		  uint64_t bits = cobj_member_bits(builder.object(mv.outer), builder.local_index(mv.outer), mv.member);
		  Z3_sort sort = Z3_mk_bv_sort(ctx, mv.width);
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, bits, sort);
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, mv.var, cv));
	    }
	    for (auto&av : builder.member_elem_vars) {
		  uint64_t bits = cobj_member_elem_bits(builder.object(av.outer),
			builder.local_index(av.outer), av.member, av.elem);
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, bits,
			Z3_mk_bv_sort(ctx, av.width));
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, av.var, cv));
	    }
            for (Z3_ast domain : enum_domains) Z3_solver_assert(ctx, chk, domain);
	    for (auto& sv : builder.size_vars) {
		  uint64_t cur = cobj_darray_size(builder.object(sv.idx),
			builder.local_index(sv.idx), sv.leaf);
		  if (dyn_sizes) {
			auto selected = dyn_sizes->find(make_pair(sv.idx, sv.leaf));
			if (selected != dyn_sizes->end()) cur = selected->second;
		  }
		  Z3_sort sort = Z3_mk_bv_sort(ctx, 32);
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, cur, sort);
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, sv.var, cv));
	    }
	    for (auto& ev : builder.elem_vars) {
		  Z3_sort sort = Z3_mk_bv_sort(ctx, ev.width);
		  vvp_vector4_t value;
		  Z3_ast cv = cobj_elem_vec4_(builder.object(ev.idx),
		        builder.local_index(ev.idx), ev.elem, value,
		        ev.nested ? ev.leaf : 0)
		        ? z3_vec4_constant_(ctx, value, ev.width) : nullptr;
		  if (!cv) cv = Z3_mk_unsigned_int64(ctx, 0, sort);
		  Z3_solver_assert(ctx, chk, Z3_mk_eq(ctx, ev.var, cv));
	    }
	    Z3_lbool precheck = Z3_solver_check(ctx, chk);
	    Z3_solver_dec_ref(ctx, chk);
	    if (dyn_sizes)
		  for (const auto&sv : builder.size_vars) {
			auto selected = dyn_sizes->find(make_pair(sv.idx, sv.leaf));
			if (selected != dyn_sizes->end()
			    && selected->second != cobj_darray_size(
				  builder.object(sv.idx),
				  builder.local_index(sv.idx), sv.leaf))
			      precheck = Z3_L_FALSE;
		  }

	      // solve...before present: always run the staged solve so
	      // the ordered variables get their stage-local diversity
	      // distribution (18.5.10 is about distribution; the
	      // accept-current fast path would sample differently).
	    if (!builder.order_pairs.empty())
		  precheck = Z3_L_FALSE;

	      // A rand dynamic array's SIZE is randomized by the solver
	      // (18.4), not by the caller's pre-fill — so unlike every
	      // scalar rand property it arrives at this check holding the
	      // PREVIOUS call's value, not a fresh random target. Taking
	      // the accept-current path on it would keep that size for
	      // the rest of the simulation: `rand int a[]' with
	      // `a.size() inside {[3:6]}' resized once and then answered
	      // 3 forever. Run the optimize pass so the size gets its
	      // randomized objective like everything else. (Only in the
	      // size pass — the element pass has them pinned already.)
	    if (!dyn_sizes)
		  for (auto& sv : builder.size_vars)
			if (rand_size_active_(builder, prop_active, sv.idx, sv.leaf))
			      precheck = Z3_L_FALSE;

	      // A constrained randc variable must be selected against its
	      // committed cycle history even when the pre-fill happens to
	      // satisfy the constraints. Accept-current would skip feasible-
	      // domain enumeration and could emit a previously used value.
	    for (auto& pv : builder.prop_vars)
		  if (rand_scalar_active_(builder, prop_active, pv.idx)
		      && builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx)))
			precheck = Z3_L_FALSE;
	    for (auto& mv : builder.member_vars) {
		  vvp_cobject*owner = cobj_struct_prop(builder.object(mv.outer), builder.local_index(mv.outer));
		  const class_type*member_defn = owner ? owner->get_defn() : nullptr;
		  if (rand_member_active_(builder, prop_active,
					  mv.outer, mv.member)
		      && member_defn
		      && member_defn->property_is_randc(mv.member))
			precheck = Z3_L_FALSE;
	    }
	    for (auto&av : builder.member_elem_vars) {
		  vvp_cobject*owner = cobj_struct_prop(builder.object(av.outer),
			builder.local_index(av.outer));
		  if (rand_member_elem_active_(builder, prop_active, av.outer,
			av.member, av.elem) && owner
		      && owner->get_defn()->property_is_randc(av.member))
			precheck = Z3_L_FALSE;
	    }
	    for (auto& ev : builder.elem_vars)
		  if (rand_elem_var_active_(builder, prop_active, ev)
		      && builder.type(ev.idx)->property_is_randc(builder.local_index(ev.idx)))
			precheck = Z3_L_FALSE;

	    // A symbolic state selection needs the final model to decide whether
	    // its chosen index names an X/Z leaf or lies outside the declaration.
	    if (!builder.state_checks.empty()) precheck = Z3_L_FALSE;
	    // Absent element reads must be checked against their guards in the
	    // final model before a current assignment can be accepted.
	    if (!builder.absent_elems.empty()) precheck = Z3_L_FALSE;
	    if (!uniform_joint_components.empty()) precheck = Z3_L_FALSE;

	    if (precheck == Z3_L_TRUE && builder.dist_specs.empty()) {
		  // The candidate check included every active explicit `soft`
		  // assertion, so a true result proves the current values are
		  // already a highest-priority soft solution.
		  //
		  // RANDOM-DIST fix #2: also never fast-path when a `dist`
		  // is present.  A lucky pre-fill landing inside the dist's
		  // hard union used to be accepted as-is here regardless of
		  // the branch weights (silently skipping the whole
		  // diversity mechanism, dist's included) -- now z3_resolve_
		  // dist_exact below must run every time so the weights are
		  // actually honored.

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_SAT_CURRENT;
	    }
      }

	// Resolve explicit soft constraints into the hard solution space in
	// reverse declaration order.  IEEE 1800-2017 18.5.14.1 defines a strict
	// priority, so each lower-priority expression is retained exactly when it
	// remains jointly feasible with the hard set and every higher-priority
	// soft expression already retained.  This is equivalent to the Optimize
	// groups above, while allowing the ordinary solver to enumerate and pin
	// the preferred solution space efficiently.
      for (size_t si = builder.pending_soft.size() ; si-- > 0 ; ) {
	    const auto& sa = builder.pending_soft[si];
	    if (!sa.from_soft_kw || soft_dropped(sa)) continue;
	    Z3_solver_push(ctx, base);
	    Z3_solver_assert(ctx, base, sa.a);
	    Z3_lbool feasible = Z3_solver_check(ctx, base);
	    Z3_solver_pop(ctx, base, 1);
            if (feasible == Z3_L_UNDEF)
                  return fail_joint("the solver returned UNKNOWN while resolving soft priority");
	    if (feasible != Z3_L_TRUE) continue;
	    Z3_solver_assert(ctx, base, sa.a);
	    Z3_optimize_assert(ctx, opt, sa.a);
      }

      // A geometric offset from the maximum size proposes each s with
      // probability proportional to C^s; holes and connected constraints are
      // rejected by the shared solver.
      auto sample_weighted_dynamic_size = [&](uint64_t minimum,
	    uint64_t maximum,
	    const pair<unsigned,uint64_t>&weight, z3_rng_stream_t&rng) -> uint64_t {
	    if (minimum == maximum) return maximum;
	    unsigned width = weight.first;
	    uint64_t enum_cardinality = weight.second;
	    if (enum_cardinality == 1)
		  return minimum + rng.uniform_index((size_t)(maximum - minimum) + 1);
	    for (;;) {
		  uint64_t offset = 0;
		  for (;;) {
			bool zero;
			if (enum_cardinality) {
			      zero = rng.uniform_index((size_t)enum_cardinality) == 0;
			} else if (width < 32) {
			      zero = rng.uniform_index((size_t)1 << width) == 0;
			} else if (width == 32) {
			      zero = rng.next() == 0;
			} else if (width < 64) {
			      zero = rng.uniform_u64(UINT64_C(1) << width) == 0;
			} else {
			      uint64_t word = ((uint64_t)rng.next() << 32) | rng.next();
			      zero = word == 0;
			}
			if (!zero) break;
			if (offset == maximum - minimum) {
			      offset = maximum - minimum + 1;
			      break;
			}
			++offset;
		  }
		  if (offset > maximum - minimum) continue;
		  return maximum - offset;
	    }
      };

      if (!uniform_joint_components.empty()) {
	    Z3_lbool feasible = Z3_solver_check(ctx, base);
	    if (feasible == Z3_L_FALSE) return fail_joint(nullptr);
	    if (feasible == Z3_L_UNDEF)
		  return fail_joint("the solver returned UNKNOWN before uniform joint sampling");
	    for (const auto&component : uniform_joint_components) {
	  // Let dense components use rejection first; exact projections follow 64 misses.
		  static const unsigned uniform_joint_attempt_cap = 4096;
		  static const unsigned uniform_joint_enumerate_after = 64;
		  static const unsigned uniform_joint_free_bit_threshold = 16;
		  unsigned enumerate_after = uniform_joint_enumerate_after;
		  bool enumerate_direct_scalars = builder.pending_soft.empty();
		  bool wide_direct_scalars = false;
		  for (Z3_ast var : component)
			if (!uniform_joint_direct_scalars.count(var))
			      enumerate_direct_scalars = false;
			else if (uniform_joint_width.at(var) > 64)
			      wide_direct_scalars = true;
		  for (unsigned attempt = 0; attempt < uniform_joint_attempt_cap; ++attempt) {
			if (attempt == uniform_joint_enumerate_after) {
			      /* Rejection missed: the legal set is sparse in its box.
			         Draw it exactly when it compiles to a BDD. */
			      Z3_lbool exact = z3_bdd_pin_stages_(ctx, base, opt,
				    vector<vector<Z3_ast> >(1, component),
				    &property_rng(uniform_joint_property.at(component.front())));
			      if (exact == Z3_L_FALSE) return fail_joint(nullptr);
			      if (exact == Z3_L_TRUE) {
				    for (Z3_ast var : component)
					  uniform_sampled_vars.insert(var);
				    break;
			      }
			}
			if (enumerate_direct_scalars && !wide_direct_scalars
			    && attempt == enumerate_after) {
			      bool sampled_projection = false;
			      vector<Z3_ast> projection =
				    z3_joint_free_projection_(ctx, base, component);
			      // The proof above makes each accepted projection a unique
			      // complete tuple, including when several variables form a
			      // dependency chain. The bounded proposals preserve uniform
			      // sampling over those complete tuples.
				    for (unsigned projected_attempt = 0;
					  projected_attempt < uniform_joint_enumerate_after;
					  ++projected_attempt) {
					  vector<Z3_ast> pins;
					  pins.reserve(projection.size() + component.size());
					  for (Z3_ast var : projection) {
						unsigned width = uniform_joint_width.at(var);
						z3_rng_stream_t&rng = property_rng(
						      uniform_joint_property.at(var));
						uint64_t value = width == 64
						      ? ((uint64_t)rng.next() << 32) | rng.next()
						      : rng.uniform_u64(UINT64_C(1) << width);
						Z3_ast constant = Z3_mk_unsigned_int64(ctx, value,
						      Z3_get_sort(ctx, var));
						pins.push_back(Z3_mk_eq(ctx, var, constant));
					  }
					  feasible = Z3_solver_check_assumptions(ctx, base,
						(unsigned)pins.size(), pins.data());
					  if (feasible == Z3_L_UNDEF)
						return fail_joint(
						      "the solver returned UNKNOWN during functional joint sampling");
					  if (feasible == Z3_L_FALSE) continue;
					  Z3_model model = Z3_solver_get_model(ctx, base);
					  Z3_model_inc_ref(ctx, model);
					  bool extracted = true;
					  for (Z3_ast var : component) {
						if (find(projection.begin(), projection.end(), var)
						      != projection.end()) continue;
						uint64_t value = 0;
						if (!z3_eval_uint64(ctx, model, var, value)) {
						      extracted = false;
						      break;
						}
						pins.push_back(Z3_mk_eq(ctx, var,
						      Z3_mk_unsigned_int64(ctx, value,
							    Z3_get_sort(ctx, var))));
					  }
					  Z3_model_dec_ref(ctx, model);
					  if (!extracted)
						return fail_joint(
						      "a functional joint model value could not be extracted");
					  for (Z3_ast pin : pins) {
						Z3_solver_assert(ctx, base, pin);
						Z3_optimize_assert(ctx, opt, pin);
					  }
					  for (Z3_ast var : component)
						uniform_sampled_vars.insert(var);
					  sampled_projection = true;
					  break;
				    }
			      if (sampled_projection) break;
			      if (enumerate_after == uniform_joint_enumerate_after
			          && z3_joint_has_free_block_(ctx, base, component,
			                uniform_joint_free_bit_threshold)) {
			            enumerate_after = uniform_joint_attempt_cap - 1;
			            continue;
			      }
		      // shortcut: cap wide direct-scalar traversal at 1,024 tuples;
		      // narrow components keep their existing complete traversal.
		      vector<Z3_ast> tuple;
			      const char*reason = nullptr;
			      bool limit_exceeded = false;
		      size_t tuple_cap = wide_direct_scalars
			    ? SPARSE_JOINT_TUPLE_CAP : 64;
			      z3_rng_stream_t&rng = property_rng(
				    uniform_joint_property.at(component.front()));
			      Z3_lbool sampled = z3_sample_joint_(ctx, base, component,
			    rng, tuple, reason, tuple_cap, &limit_exceeded);
			      if (sampled == Z3_L_TRUE) {
				    vector<Z3_ast> pins;
				    pins.reserve(component.size());
				    for (size_t i = 0; i < component.size(); ++i) {
					  Z3_ast var = component[i];
				  pins.push_back(Z3_mk_eq(ctx, var, tuple[i]));
				    }
				    for (Z3_ast pin : pins) {
					  Z3_solver_assert(ctx, base, pin);
					  Z3_optimize_assert(ctx, opt, pin);
				    }
				    for (Z3_ast var : component)
					  uniform_sampled_vars.insert(var);
				    sampled_projection = true;
			      } else if (sampled == Z3_L_FALSE) {
				    return fail_joint(
					  "the joint solution set became empty during preflight sampling");
			      } else if (!limit_exceeded) {
				    return fail_joint(reason ? reason
					  : "joint preflight sampling became indeterminate");
			      }
			      if (sampled_projection) break;
			}
			vector<Z3_ast> pins;
			pins.reserve(component.size());
			for (Z3_ast var : component) {
			      unsigned width = uniform_joint_width.at(var);
			      unsigned idx = uniform_joint_property.at(var);
			      z3_rng_stream_t&rng = property_rng(idx);
			      Z3_ast pin;
			      auto domain = uniform_joint_domains.find(var);
			      auto weight = uniform_joint_dynamic_size_weights.find(var);
			      if (weight != uniform_joint_dynamic_size_weights.end()) {
				    auto maximum = uniform_joint_dynamic_size_maximum.find(var);
				    if (maximum == uniform_joint_dynamic_size_maximum.end())
					  return fail_joint("a variable-size array has no size bound");
				    auto minimum = uniform_joint_dynamic_size_minimum.find(var);
				    if (minimum == uniform_joint_dynamic_size_minimum.end())
					  return fail_joint("a variable-size array has no lower size bound");
				    uint64_t value = sample_weighted_dynamic_size(
					  minimum->second, maximum->second, weight->second, rng);
				    Z3_ast constant = Z3_mk_unsigned_int64(ctx, value,
					  Z3_mk_bv_sort(ctx, width));
				    pin = Z3_mk_eq(ctx, var, constant);
			      } else if (domain != uniform_joint_domains.end()) {
				    if (domain->second.empty())
					  return fail_joint("a variable-size array has no feasible size");
				    uint64_t value = domain->second[rng.uniform_index(
					  domain->second.size())];
				    Z3_ast constant = Z3_mk_unsigned_int64(ctx, value,
					  Z3_mk_bv_sort(ctx, width));
				    pin = Z3_mk_eq(ctx, var, constant);
				      } else {
					    auto wide_domain = uniform_joint_wide_domains.find(var);
					    if (wide_domain != uniform_joint_wide_domains.end()) {
						  if (wide_domain->second.empty())
							return fail_joint("a wide random variable has no feasible values");
						  pin = Z3_mk_eq(ctx, var, wide_domain->second[
							rng.uniform_index(wide_domain->second.size())]);
					    } else if (width > 64) {
					  vvp_vector4_t value(width, BIT4_0);
					  for (unsigned bit = 0; bit < width; ++bit)
						value.set_bit(bit, (rng.next() & 1)
						      ? BIT4_1 : BIT4_0);
					  Z3_ast constant = z3_vec4_constant_(ctx, value, width);
					  if (!constant)
						return fail_joint("could not form a full-width random candidate");
					  pin = Z3_mk_eq(ctx, var, constant);
				      } else {
					  uint64_t value = width == 64
						? ((uint64_t)rng.next() << 32) | rng.next()
						: rng.uniform_u64(UINT64_C(1) << width);
					  Z3_ast constant = Z3_mk_unsigned_int64(ctx, value,
						Z3_mk_bv_sort(ctx, width));
					  pin = Z3_mk_eq(ctx, var, constant);
				    }
			      }
			      pins.push_back(pin);
			}
			feasible = Z3_solver_check_assumptions(ctx, base,
			      (unsigned)pins.size(), pins.data());
			if (feasible == Z3_L_UNDEF)
			      return fail_joint("the solver returned UNKNOWN during uniform joint sampling");
			if (feasible == Z3_L_FALSE) continue;
			for (size_t i = 0; i < component.size(); ++i) {
			      Z3_solver_assert(ctx, base, pins[i]);
			      Z3_optimize_assert(ctx, opt, pins[i]);
			      uniform_sampled_vars.insert(component[i]);
			}
		    break;
		  }
		  if (enumerate_direct_scalars
		      && !uniform_sampled_vars.count(component.front())) {
			vector<Z3_ast> tuple;
			const char*reason = nullptr;
			bool limit_exceeded = false;
			/* Keep failed bounded sampling from falling back to exhaustive
			 * enumeration of a potentially enormous joint solution set. */
			size_t tuple_cap = SPARSE_JOINT_TUPLE_CAP;
			z3_rng_stream_t&rng = property_rng(
			      uniform_joint_property.at(component.front()));
			Z3_lbool sampled = z3_sample_joint_(ctx, base, component,
			      rng, tuple, reason, tuple_cap, &limit_exceeded);
			if (sampled != Z3_L_TRUE) {
			      if (limit_exceeded) continue;
			      if (sampled == Z3_L_FALSE)
				    return fail_joint(
					  "the joint solution set became empty during exact sampling");
			      return fail_joint(reason ? reason
				    : "exact joint tuple sampling became indeterminate");
			}
			for (size_t i = 0; i < component.size(); ++i) {
			      Z3_ast var = component[i];
			      Z3_ast pin = Z3_mk_eq(ctx, var, tuple[i]);
			      Z3_solver_assert(ctx, base, pin);
			      Z3_optimize_assert(ctx, opt, pin);
			      uniform_sampled_vars.insert(var);
			}
		  }
	    }
      }

      auto active_randc_var = [&](Z3_ast var) -> bool {
            for (const auto&pv : builder.prop_vars)
                  if (pv.var == var
                      && rand_scalar_active_(builder, prop_active, pv.idx)
                      && builder.type(pv.idx)->property_is_randc(
                            builder.local_index(pv.idx)))
                        return true;
            for (const auto&ev : builder.elem_vars)
                  if (ev.var == var
                      && rand_elem_var_active_(builder, prop_active, ev)
                      && builder.type(ev.idx)->property_is_randc(
                            builder.local_index(ev.idx)))
                        return true;
            return false;
      };
      bool defer_ordered_joint_randc = false;
      if (exact_joint && !builder.order_pairs.empty()) {
            for (const auto&pv : builder.prop_vars)
                  defer_ordered_joint_randc |= active_randc_var(pv.var);
            for (const auto&ev : builder.elem_vars)
                  defer_ordered_joint_randc |= active_randc_var(ev.var);
      }

      map<pair<unsigned,unsigned>, uint64_t> proved_joint_sizes;
      if (exact_joint) {
            // Ordered randc/dist and non-scalar stages need separate proofs.
            // Reject before any sampling; a cap failure after a randc draw
            // could otherwise condition successful calls on that draw.
            if (!builder.order_pairs.empty()) {
                  auto supported_element_order_ref = [&](const Z3Builder::OrderRef&ref) {
                        bool nested_queue =
                              ref.kind == Z3Builder::OrderRef::NESTED_ELEM;
                        if (ref.kind != Z3Builder::OrderRef::ELEM
                            && !nested_queue) return false;
                        const class_type*type = builder.type(ref.idx);
                        unsigned pid = builder.local_index(ref.idx);
                        const string&base = type->property_base_type(pid);
                        bool fixed = !nested_queue
                              && type->property_array_size(pid) >= 1
                              && !base.empty() && base != "o"
                              && base.compare(0, 3, "oc:") != 0
                              && base != "r" && base != "S"
                              && base[0] != 'D' && base[0] != 'Q'
                              && base[0] != 'M';
                        const Z3Builder::SizeVar*size = nullptr;
                        for (const auto&candidate : builder.size_vars)
                              if (candidate.idx == ref.idx
			  && candidate.leaf == (nested_queue ? ref.elem : 0)) {
                                    size = &candidate;
                                    break;
                              }
                        const random_container_desc_t desc = size
                              ? random_container_desc_(size->container_type)
                              : random_container_desc_t();
                        bool variable_integral = size && desc.elem_integral
                              && type->property_dimensions(pid).empty()
                              && ((base.size() > 1 && base[0] == 'D')
                                  || desc.is_queue);
                        bool fixed_queue_element = nested_queue && size
                              && desc.is_queue && desc.elem_integral;
                        return fixed || variable_integral
                              || fixed_queue_element;
                  };
                  for (const auto&pair : builder.order_pairs)
                        if ((pair.first.kind != Z3Builder::OrderRef::PROP
                             && !supported_element_order_ref(pair.first))
                            || (pair.second.kind != Z3Builder::OrderRef::PROP
                                && !supported_element_order_ref(pair.second)))
                              return fail_joint("joint solve-before requires canonical scalar or supported element ordering variables");
            }
            vector<Z3_ast> sizes;
            for (const auto&sv : builder.size_vars) sizes.push_back(sv.var);
            if (!sizes.empty()) {
                  vector<vector<uint64_t> > values;
                  const char*reason = nullptr;
                  Z3_lbool fixed = z3_enumerate_joint_(ctx, base, sizes,
                        ENUM_DOMAIN_CAP, values, reason);
                  if (fixed == Z3_L_FALSE) return fail_joint(nullptr);
                  if (fixed != Z3_L_TRUE)
                        return fail_joint("global array sizes must have one proven value before element solving");
                    /* A ranged size (`q.size() inside {[2:4]}') is a random
                       choice among the proven size tuples (IEEE 1800-2017/2023
                       18.4, 18.5.8.2); pin it so element solving sees one value. */
                  if (values.size() > 1) {
                        vector<uint64_t> chosen_sizes =
                              values[root_rng.uniform_index(values.size())];
                        values.assign(1, chosen_sizes);
                        for (size_t i = 0; i < sizes.size(); ++i) {
                              Z3_sort sort = Z3_get_sort(ctx, sizes[i]);
                              Z3_ast pin = Z3_mk_eq(ctx, sizes[i],
                                    Z3_mk_unsigned_int64(ctx, chosen_sizes[i], sort));
                              Z3_solver_assert(ctx, base, pin);
                              Z3_optimize_assert(ctx, opt, pin);
                        }
                  }
                  for (size_t i = 0; i < sizes.size(); ++i) {
                        const auto&sv = builder.size_vars[i];
                        proved_joint_sizes[make_pair(sv.idx, sv.leaf)] = values[0][i];
                        if (values[0][i] > random_container_size_cap_(sv.container_type))
                              return fail_joint("a fixed array size exceeds the supported allocation limit");
                        if (!rand_size_active_(builder, prop_active,
					    sv.idx, sv.leaf)
                            || !builder.type(sv.idx)->property_is_randc(builder.local_index(sv.idx))
                            || random_container_desc_(sv.container_type).elem_width <= 20) continue;
                        const class_type*type = builder.type(sv.idx);
                        unsigned pid = builder.local_index(sv.idx);
                        const string&base_type = type->property_base_type(pid);
                        bool direct_dynamic_array =
                              random_container_desc_(sv.container_type).elem_width <= 64
                              && type->property_dimensions(pid).empty()
                              && !type->property_is_dyn2(pid)
                              && !base_type.empty() && base_type[0] == 'D';
                        if (direct_dynamic_array) continue;
                        for (uint64_t elem = 0; elem < values[0][i]; ++elem)
                              if (rand_elem_active_(builder, prop_active, sv.idx, (unsigned)elem))
                                    return fail_joint("a randc leaf exceeds the supported history representation");
                  }
            }
            for (const auto&pair : builder.order_pairs) {
                  for (const auto&ref : {pair.first, pair.second}) {
                        bool nested_queue =
                              ref.kind == Z3Builder::OrderRef::NESTED_ELEM;
                        if (ref.kind != Z3Builder::OrderRef::ELEM
                            && !nested_queue) continue;
                        const string&prop_base = builder.type(ref.idx)
                              ->property_base_type(builder.local_index(ref.idx));
                        const Z3Builder::SizeVar*size_var = nullptr;
                        for (const auto&candidate : builder.size_vars)
                              if (candidate.idx == ref.idx
			  && candidate.leaf == (nested_queue ? ref.elem : 0)) {
                                    size_var = &candidate;
                                    break;
                              }
                        random_container_desc_t desc = size_var
                              ? random_container_desc_(size_var->container_type)
                              : random_container_desc_t();
                        if (nested_queue) {
                              if (!size_var || !desc.is_queue)
                                    return fail_joint("nested queue solve-before requires a proven queue size");
                        } else if (!size_var
                                   || ((prop_base.empty() || prop_base[0] != 'D')
                                       && !desc.is_queue)) {
                              continue;
                        }
                        auto size = proved_joint_sizes.find(
                                      make_pair(ref.idx,
                                            nested_queue ? ref.elem : 0));
                        if (size == proved_joint_sizes.end())
                              return fail_joint("dynamic element ordering requires one proved array size");
                        unsigned selected = nested_queue ? ref.subelem : ref.elem;
                        if (selected >= size->second)
                              return fail_joint("dynamic element ordering index is outside the proved array size");
                  }
            }
      }

	// Dist groups are scheduled independently of ordinary soft constraints.
	// In particular, a future-ranked dist must not bias a variable being
	// solved at an earlier solve...before stage. Exact groups are pinned when
	// their subject becomes due; unsupported groups install their weighted-
	// soft fallback at that same point.
      auto var_ref_active = [&](const Z3Builder::VarRef&ref) -> bool {
	    if (ref.kind == Z3Builder::VarRef::PACKED_SLICE)
		  return rand_scalar_active_(builder, prop_active, ref.idx);
	    if (ref.kind == Z3Builder::VarRef::MEMBER_ELEM)
		  return rand_member_elem_active_(builder, prop_active,
			ref.idx, ref.leaf, ref.subleaf);
	    if (ref.kind == Z3Builder::VarRef::ELEM)
		  return rand_elem_active_(builder, prop_active,
				   ref.idx, ref.leaf);
	    if (ref.kind == Z3Builder::VarRef::NESTED_ELEM)
		  return rand_nested_elem_active_(builder, prop_active,
				   ref.idx, ref.leaf, ref.subleaf);
	    if (ref.kind == Z3Builder::VarRef::MEMBER)
		  return rand_member_active_(builder, prop_active,
				     ref.idx, ref.leaf);
	    if (ref.kind == Z3Builder::VarRef::PROP)
                  return rand_scalar_active_(builder, prop_active, ref.idx);
	    return rand_size_active_(builder, prop_active,
				      ref.idx, ref.leaf);
      };
      auto dist_disabled = [&](const Z3Builder::DistSpec&spec) -> bool {
	    if (!spec.disableable) return false;
	    for (const auto&ref : spec.disable_refs)
		  if (builder.soft_ref_disabled(ref, spec.priority)) return true;
	    return false;
      };
      auto dist_active = [&](const Z3Builder::DistSpec&spec) -> bool {
	    if (spec.refs.empty()) return true;
	    for (const auto&ref : spec.refs)
		  if (var_ref_active(ref)) return true;
	    return false;
      };
      auto materialize_dist_weights = [&](const Z3Builder::DistSpec&source,
					  Z3Builder::DistSpec&result) -> bool {
	    result = source;
	    bool dynamic = false;
	    for (auto&branch : result.branches) {
		  if (!branch.weight_expression) continue;
		  dynamic = true;
		  if (Z3_solver_check(ctx, base) != Z3_L_TRUE) return false;
		  Z3_model model = Z3_solver_get_model(ctx, base);
		  if (!model) return false;
		  Z3_model_inc_ref(ctx, model);
		  uint64_t weight = 0;
		  bool have_weight = z3_eval_uint64(ctx, model,
						    branch.weight_expression, weight);
		  Z3_model_dec_ref(ctx, model);
		  if (!have_weight || weight > UINT_MAX) return false;
		  /* IEEE 1800 18.5.3: a weight expression may read a random
		     variable. If the current solve-before prefix does not fix it,
		     use the value from a feasible model instead of failing. */
		  branch.weight = (unsigned)weight;
	    }
	    return source.state_weights || dynamic;
      };
      auto materialize_dist_for = [&](const Z3Builder::DistSpec&source,
				      Z3Builder::DistSpec&storage)
		    -> const Z3Builder::DistSpec* {
	    for (const auto&branch : source.branches)
		  if (branch.weight_expression) {
			if (!materialize_dist_weights(source, storage))
			      return nullptr;
			return &storage;
		  }
	    return &source;
      };
      auto install_dist_fallback = [&](Z3_optimize target,
					 size_t spec_index) {
	    const Z3Builder::DistSpec&spec = builder.dist_specs[spec_index];
	    char group_name[40];
	    snprintf(group_name, sizeof(group_name), "dist%u",
		     (unsigned)spec_index);
	    Z3_symbol group = Z3_mk_string_symbol(ctx, group_name);
	    for (const auto&sa : spec.fallback) {
		  char weight[32];
		  snprintf(weight, sizeof(weight), "%u", sa.weight);
		  Z3_optimize_assert_soft(ctx, target, sa.a, weight, group);
	    }
      };
      std::set<size_t> dist_handled;
      std::set<size_t> dist_fallback_active;
      std::set<Z3_ast> dist_resolved_vars;
      std::set<Z3_ast> dist_fallback_vars;
      std::set<Z3_ast> deferred_wide_joint_scalars;
      std::set<Z3_ast> deferred_wide_joint_elements;
      std::set<Z3Builder::VarRef> dist_fallback_refs;
      auto resolve_dist = [&](size_t spec_index) -> bool {
            // Joint draws occur only after complete component proofs, and never
            // in the preliminary pass before dynamic foreach expansion.
            if (exact_joint) return true;
	    if (dist_handled.count(spec_index)) return true;
	    dist_handled.insert(spec_index);
	    const Z3Builder::DistSpec&spec = builder.dist_specs[spec_index];
	    if (dist_disabled(spec) || !dist_active(spec)) return true;

	    bool resolved = false;
	    bool indeterminate = false;
	    bool exact_supported = spec.exact_supported;
	    Z3Builder::DistSpec exact_spec = spec;
	    bool dynamic_weights = any_of(spec.branches.begin(), spec.branches.end(),
		  [](const Z3Builder::DistBranch&branch) {
			return branch.weight_expression != nullptr;
		  });
	    if (!exact_supported
		&& spec.exact_supported_without_guard && !spec.guards.empty()) {
		  // A guarded distribution can use exact sampling only if its
		  // complete enclosing guard is proved active in this solve context.
		  // A proved-inactive guard contributes no distribution preference;
		  // an unresolved guard must not fall back to biased soft sampling.
		  Z3_lbool base_sat = Z3_solver_check(ctx, base);
		  if (base_sat == Z3_L_FALSE) {
			exact_supported = true;
		  } else if (base_sat == Z3_L_UNDEF) {
			indeterminate = true;
		  } else {
			bool inactive = false;
			bool unresolved = false;
			for (Z3_ast guard : spec.guards) {
			      Z3_solver_push(ctx, base);
			      Z3_solver_assert(ctx, base, guard);
			      Z3_lbool active_result = Z3_solver_check(ctx, base);
			      Z3_solver_pop(ctx, base, 1);
			      if (active_result == Z3_L_FALSE) {
				    inactive = true;
				    continue;
			      }
			      Z3_solver_push(ctx, base);
			      Z3_solver_assert(ctx, base, Z3_mk_not(ctx, guard));
			      Z3_lbool inactive_result = Z3_solver_check(ctx, base);
			      Z3_solver_pop(ctx, base, 1);
			      if (inactive_result != Z3_L_FALSE)
				    unresolved = true;
			}
			if (inactive) return true;
			if (unresolved) {
			      indeterminate = true;
			} else {
			      exact_supported = true;
			}
		  }
	    }
	    exact_spec.exact_supported = exact_supported;
	    if (spec.real_subject && dist_resolved_vars.count(spec.subject)) {
		  fprintf(stderr, "ERROR: additional real-valued dist sampling "
			  "is not supported for this property.\n");
		  return false;
	    }
	    if (spec.real_subject && exact_supported
		&& !dist_resolved_vars.count(spec.subject)) {
		  resolved = z3_resolve_real_dist_points(ctx, base, opt, spec,
						 owner_rng(spec.rng_owner));
		  if (!resolved) {
			  fprintf(stderr, "ERROR: exact real dist sampling failed: "
				  "no feasible finite point item.\n");
			  return false;
		  }
		  dist_resolved_vars.insert(spec.subject);
		  return true;
	    }
	    if (dynamic_weights
		&& !materialize_dist_weights(spec, exact_spec)) {
		  fprintf(stderr, "ERROR: exact dist sampling failed: a random-dependent "
			  "weight is not fixed in the current solve-before prefix or "
			  "exceeds the exact weight width.\n");
		  return false;
	    }
	    if (dynamic_weights && !exact_supported) {
		  fprintf(stderr, "ERROR: exact dist sampling failed: a dynamic weight "
			  "cannot use the approximate weighted-soft fallback.\n");
		  return false;
	    }
	    if (spec.requires_large_exact
	        && dist_resolved_vars.count(spec.subject))
		  indeterminate = true;
	    if ((exact_supported || spec.requires_large_exact)
		&& !dist_resolved_vars.count(spec.subject)) {
		  uint64_t chosen = 0;
		  resolved = z3_resolve_dist_exact(ctx, base, opt, exact_spec, owner_rng(spec.rng_owner),
							 chosen, false, false,
							 &indeterminate);
		  if (resolved) dist_resolved_vars.insert(spec.subject);
	    }
	    if (!resolved && spec.requires_large_exact && indeterminate) {
		  fprintf(stderr, "ERROR: exact dist sampling failed: the large-range "
			  "feasible set cannot be resolved exactly for this subject "
			  "and constraint shape.\n");
		  return false;
	    }
	    if (!resolved && dynamic_weights) {
		  fprintf(stderr, "ERROR: exact dist sampling failed: a dynamic-weight "
			  "distribution could not be sampled exactly.\n");
		  return false;
	    }
	    if (!resolved) {
		  dist_fallback_active.insert(spec_index);
		  dist_fallback_vars.insert(spec.subject);
		  dist_fallback_refs.insert(spec.refs.begin(), spec.refs.end());
		  install_dist_fallback(opt, spec_index);
	    }
	    return true;
      };
	  auto fallback_ref = [&](Z3Builder::VarRef::Kind kind, unsigned idx,
			     unsigned leaf, unsigned subleaf = 0) -> bool {
	    Z3Builder::VarRef ref = {kind, idx, leaf, subleaf};
	    return dist_fallback_refs.count(ref);
	  };

      bool single_var_fast_ok =
	    builder.prop_vars.size() + builder.member_vars.size()
		  + builder.member_elem_vars.size() == 1
	    && builder.elem_vars.empty() && builder.size_vars.empty();

      bool joint_randc_failed = false;
      bool randc_sampling_failed = false;
      const char* randc_sampling_error = nullptr;
      bool wide_scalar_sampling_failed = false;
      bool real_sampling_failed = false;
      const char* real_sampling_error = nullptr;
      map<Z3_ast, uint64_t> sampled_randc_values;
      auto sample_scalars = [&](bool cyclic_only) {
      if (exact_joint && defer_joint) return;
      for (auto& pv : builder.prop_vars) {
            if (exact_joint && !cyclic_only
                && !deferred_wide_joint_scalars.count(pv.var)) continue;
	    if (graph && builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx)) != cyclic_only)
                  continue;
	    if (!rand_scalar_active_(builder, prop_active, pv.idx)) continue;
	    if (sampled_real_vars.count(pv.var)) continue;
	    if (pv.is_real) {
		  if (dist_resolved_vars.count(pv.var)) continue;
		  auto bounds = builder.real_bounds.find(pv.var);
		  uint64_t bits = 0;
		  if (dist_fallback_vars.count(pv.var)
		      || fallback_ref(Z3Builder::VarRef::PROP, pv.idx, 0)) {
			real_sampling_failed = true;
			real_sampling_error =
			      "real-valued dist sampling is not supported";
			return;
		  }
		  bool real_sampled = false;
		  auto points = builder.real_inside_points.find(pv.var);
		  if (points != builder.real_inside_points.end()) {
			vector<uint64_t> feasible_points;
			for (double point : points->second) {
			      uint64_t point_bits = z3_real_bits_(point);
			      if (find(feasible_points.begin(), feasible_points.end(),
				       point_bits) != feasible_points.end()) continue;
			      Z3_ast value = Z3_mk_unsigned_int64(
				    ctx, point_bits, Z3_get_sort(ctx, pv.var));
			      Z3_ast pin = Z3_mk_eq(ctx, pv.var, value);
			      Z3_solver_push(ctx, base);
			      Z3_solver_assert(ctx, base, pin);
			      Z3_lbool result = Z3_solver_check(ctx, base);
			      Z3_solver_pop(ctx, base, 1);
			      if (result == Z3_L_UNDEF) {
				    feasible_points.clear();
				    break;
			      }
			      if (result == Z3_L_TRUE) feasible_points.push_back(point_bits);
			}
			if (!feasible_points.empty()) {
			      bits = feasible_points[property_rng(pv.idx).uniform_u64(
				    feasible_points.size())];
			      real_sampled = true;
			}
		  }
		  bool product_sampled = false;
		  auto product = builder.real_product_bounds.find(pv.var);
		  if (!real_sampled && product != builder.real_product_bounds.end()) {
			uint64_t product_bits = 0;
			z3_real_product_sample_status status =
			      z3_sample_real_product_(ctx, base, pv.var,
				    product->second, property_rng(pv.idx),
				    product_bits);
			if (status == Z3_REAL_PRODUCT_SAMPLE_OK) {
			      bits = product_bits;
			      product_sampled = true;
			} else {
			      real_sampling_failed = true;
			      if (status == Z3_REAL_PRODUCT_SAMPLE_EMPTY)
				    real_sampling_error =
					  "no feasible binary64 value satisfies the finite real product interval";
			      else if (status == Z3_REAL_PRODUCT_SAMPLE_UNKNOWN)
				    real_sampling_error =
					  "the solver returned UNKNOWN while sampling the real product interval";
			      else
				    real_sampling_error =
					  "the real product interval projects outside the supported subset";
			      return;
			}
		  }
		  if (!real_sampled && !product_sampled
		      && (bounds == builder.real_bounds.end()
		      || !z3_sample_real_candidate_(ctx, base, pv.var,
			    bounds->second, property_rng(pv.idx), bits,
			    builder.type(pv.idx)->property_is_shortreal(
				  builder.local_index(pv.idx))))) {
			    real_sampling_failed = true;
			    real_sampling_error =
				  "no feasible binary64 value satisfies the finite real interval";
			return;
		  }
		  Z3_ast value = Z3_mk_unsigned_int64(
			ctx, bits, Z3_get_sort(ctx, pv.var));
		  Z3_ast eq = Z3_mk_eq(ctx, pv.var, value);
		  Z3_optimize_assert(ctx, opt, eq);
		  Z3_solver_assert(ctx, base, eq);
		  sampled_real_vars.insert(pv.var);
		  continue;
	    }
	    if (uniform_sampled_vars.count(pv.var)) continue;
	    if (dist_resolved_vars.count(pv.var)) continue;
	    bool fallback_managed = dist_fallback_vars.count(pv.var)
		  || fallback_ref(Z3Builder::VarRef::PROP, pv.idx, 0);
	    bool property_randc = builder.type(pv.idx)->property_is_randc(
		  builder.local_index(pv.idx));
	    const class_type*property_type = builder.type(pv.idx);
	    size_t property_id = builder.local_index(pv.idx);
	    if (property_randc && !fallback_managed && pv.width > 20
		  && pv.width <= 32
		  && !property_type->property_is_static(property_id)
		  && property_type->property_dimensions(property_id).empty()
		  && builder.pending_soft.empty() && builder.dist_specs.empty()
		  && builder.order_pairs.empty() && builder.state_checks.empty()
		  && builder.side_constraints.empty() && builder.size_vars.empty()
		  && builder.elem_vars.empty() && builder.member_vars.empty()
		  && builder.member_elem_vars.empty() && builder.qelem_vars.empty()
		  && z3_solver_var_unconstrained_(ctx, base, pv.var)) {
		  // A keyed Feistel network is bijective on the full power-of-two
		  // domain. Keep its round keys and cursor, rather than allocating one
		  // history bit for each of up to 2^32 values.
		  vvp_cobject*owner = builder.object(pv.idx);
		  uint64_t keys[VVP_RANDC_PERMUTATION_ROUNDS];
		  uint64_t next_index = 0;
		  const uint64_t period = UINT64_C(1) << pv.width;
		  if (!owner->randc_permutation_get(property_id, pv.width,
			keys, next_index) || next_index >= period) {
			auto&rng = property_rng(pv.idx);
			for (unsigned round = 0;
			     round < VVP_RANDC_PERMUTATION_ROUNDS; ++round)
			      keys[round] = ((uint64_t)rng.next() << 32) | rng.next();
			next_index = 0;
		  }
		  const uint64_t chosen = z3_randc_wide_permute_(next_index,
			pv.width, keys);
		  owner->randc_mark_permutation(property_id, chosen, pv.width,
			keys, next_index + 1);
		  sampled_randc_values[pv.var] = chosen;
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen,
			Z3_mk_bv_sort(ctx, pv.width));
		  Z3_ast eq = Z3_mk_eq(ctx, pv.var, cv);
		  Z3_optimize_assert(ctx, opt, eq);
		  Z3_solver_assert(ctx, base, eq);
		  continue;
	    }

	    vector<uint64_t> feasible;
	    bool enumerated = false;
	    if (!fallback_managed && single_var_fast_ok)
		  enumerated = z3_enumerate_domain_single_var_fast_(
			ctx, base, pv.var, pv.width, feasible);
	    if (!fallback_managed && !enumerated)
		  enumerated = z3_enumerate_domain(ctx, base, pv.var,
						pv.width, feasible);
	    Z3_ast isolated_factor = nullptr;
	    size_t sparse_cap = property_randc
		  ? (size_t)VVP_RANDC_FEASIBLE_DOMAIN_CAP
	                                       : SPARSE_DOMAIN_CAP;
	      // Skip a probe that would only collect sparse_cap+1 models and
	      // fail; the outcome is the same, minus the solver calls.
	    if (!fallback_managed && !enumerated) {
	      bool too_many = z3_isolated_count_exceeds_(ctx, base, pv.var,
			pv.width, sparse_cap, &isolated_factor);
	      if (!too_many)
		    enumerated = z3_enumerate_sparse_wide_domain_(
			  ctx, base, pv.var, pv.width, feasible, sparse_cap);
	    }
	    if (enumerated && property_randc && pv.width > 20
		&& (pv.width > 64
		    || builder.type(pv.idx)->property_is_static(
			  builder.local_index(pv.idx))
		    || !builder.type(pv.idx)->property_dimensions(
			  builder.local_index(pv.idx)).empty()
		    || feasible.size() > VVP_RANDC_FEASIBLE_DOMAIN_CAP)) {
		  randc_sampling_failed = true;
		  randc_sampling_error = "wide randc requires a non-static scalar "
			"domain of at most 2048 exactly enumerated values";
		  return;
	    }
	    if (enumerated) {
		  uint64_t chosen;
		  if (builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))) {
			uint64_t prefill = cobj_prop_bits(builder.object(pv.idx), builder.local_index(pv.idx));
			vector<uint64_t> available;
			for (uint64_t cand : feasible)
			      if (!builder.object(pv.idx)->randc_seen(builder.local_index(pv.idx), cand))
				    available.push_back(cand);

			// If the constrained feasible subset is exhausted, selecting
			// from the whole subset stages its atomic reset at commit.
			// Otherwise choose uniformly among ONLY the remaining values;
			// random-start linear probing weights a value by the used run
			// before it and is not a uniform permutation.
			const vector<uint64_t>&pool = available.empty()
			      ? feasible : available;
			chosen = pool[property_rng(pv.idx).uniform_index(pool.size())];
			if (chosen != prefill)
			      builder.object(pv.idx)->randc_unmark(builder.local_index(pv.idx), prefill);
			builder.object(pv.idx)->randc_mark_feasible(builder.local_index(pv.idx), chosen, feasible);
                        sampled_randc_values[pv.var] = chosen;
		  } else {
			chosen = feasible[property_rng(pv.idx).uniform_index(feasible.size())];
		  }
	  Z3_sort sort = Z3_mk_bv_sort(ctx, pv.width);
	  Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen, sort);
	  Z3_ast eq = Z3_mk_eq(ctx, pv.var, cv);
	  Z3_optimize_assert(ctx, opt, eq);
	  Z3_solver_assert(ctx, base, eq);
	  continue;
	    }
	    if (!enumerated && property_randc && !fallback_managed
		&& pv.width > 20) {
		  Z3_lbool status = Z3_solver_check(ctx, base);
		  if (status != Z3_L_FALSE) {
			randc_sampling_failed = true;
			randc_sampling_error = status == Z3_L_UNDEF
			      ? "wide randc feasibility could not be decided exactly"
			      : "wide randc feasible domain is not exactly enumerable";
			return;
		  }
	    }

	    // The exact global solve keeps all hard tuple constraints in `base`;
	    // use the same feasible-value randc sampler when full enumeration caps out.
	    if (!enumerated && property_randc && !fallback_managed) {
		  vvp_cobject*owner = builder.object(pv.idx);
		  size_t pid = builder.local_index(pv.idx);
		  if (owner->randc_period(pid)) {
			uint64_t chosen = 0;
			bool reset_cycle = false;
			const char*sample_error = nullptr;
			if (!z3_sample_constrained_randc_(ctx, base, pv.var,
			      pv.width, owner, pid, property_rng(pv.idx),
			      chosen, reset_cycle, &sample_error)) {
			      randc_sampling_failed = true;
			      randc_sampling_error = sample_error;
			      return;
			}
			uint64_t prefill = cobj_prop_bits(owner, pid);
			if (chosen != prefill) owner->randc_unmark(pid, prefill);
			vector<uint64_t> no_enumerated_domain;
			owner->randc_mark_feasible(pid, chosen,
			      no_enumerated_domain, 0, reset_cycle);
			sampled_randc_values[pv.var] = chosen;
			Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen,
			      Z3_mk_bv_sort(ctx, pv.width));
			Z3_ast eq = Z3_mk_eq(ctx, pv.var, cv);
			Z3_optimize_assert(ctx, opt, eq);
			Z3_solver_assert(ctx, base, eq);
			continue;
		  }
	    }

            if (exact_joint && builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))) {
                  joint_randc_failed = true;
                  return;
            }
	    if (!fallback_managed && pv.width > 64
		&& !builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))) {
		  vector<Z3_ast> values;
		  if (!z3_isolated_count_exceeds_(ctx, base, pv.var, pv.width,
						  WIDE_DOMAIN_CAP)
		      && z3_enumerate_wide_values_(ctx, base, pv.var, values)) {
			Z3_ast eq = Z3_mk_eq(ctx, pv.var,
			      values[property_rng(pv.idx).uniform_index(values.size())]);
			Z3_optimize_assert(ctx, opt, eq);
			Z3_solver_assert(ctx, base, eq);
			continue;
		  }
	    }
	      /* Enumeration could not take this variable. The interval sampler
	         proves it is an isolated factor (no other free variable in its
	         hard clauses), so other variables' dist constraints and the
	         class's variable count cannot affect its uniform draw
	         (IEEE 1800-2017/2023 18.5.10). */
	    if (!fallback_managed
		&& pv.width <= WIDE_INTERVAL_MAX_WIDTH
		&& !exact_joint && builder.order_pairs.empty()
		&& builder.pending_soft.empty()
		&& builder.state_checks.empty() && builder.qelem_vars.empty()
		&& !builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))) {
		  Z3_ast sampled = nullptr;
		  z3_t1_hull_plan_t cached_hull, captured_hull;
		  const bool has_cached_hull = z3_t1_hull_cache_lookup_(ctx,
		        pv.var, isolated_factor, pv.width, cached_hull);
		  bool used_cached_hull = false;
		  wide_interval_sampling_t interval_result =
		z3_sample_wide_single_var_intervals_(ctx, base, pv.var,
							   pv.width,
							   property_rng(pv.idx), sampled,
							   isolated_factor,
							   has_cached_hull ? &cached_hull : nullptr,
							   pv.width <= 32 ? &captured_hull : nullptr,
							   &used_cached_hull);
		  if (used_cached_hull) {
#ifdef VVP_PERF_STATS
			vvp_perf_stats_z3_hull_cache_hit();
#endif
		  } else {
			z3_t1_hull_cache_store_(ctx, pv.var, isolated_factor,
			      pv.width, captured_hull);
		  }
		  if (interval_result == WIDE_INTERVAL_SAMPLED) {
			Z3_ast eq = Z3_mk_eq(ctx, pv.var, sampled);
			Z3_optimize_assert(ctx, opt, eq);
			Z3_solver_assert(ctx, base, eq);
			continue;
		  }
		  if (interval_result == WIDE_INTERVAL_INDETERMINATE) {
			wide_scalar_sampling_failed = true;
			return;
		  }
	    }
	    if (!fallback_managed && builder.type(pv.idx)->property_is_randc(builder.local_index(pv.idx))
                && Z3_solver_check(ctx, base) == Z3_L_TRUE) {
		  static bool warned_randc_wide = false;
		  if (!warned_randc_wide) {
			fprintf(stderr, "Warning: randc property with a "
				"constrained domain too large to enumerate "
				"exactly (width %u); cycle-completeness is "
				"not guaranteed for it (falling back to "
				"weighted-random diversity; further similar "
				"warnings suppressed).\n", pv.width);
			warned_randc_wide = true;
		  }
	    }

	    uint64_t rand_bits = cobj_prop_bits(builder.object(pv.idx), builder.local_index(pv.idx));
	    vvp_vector4_t prefill;
	    if (pv.width > 64)
		  builder.object(pv.idx)->get_vec4(builder.local_index(pv.idx), prefill);
	    z3_minimize_diversity_(ctx, opt, pv.var, pv.width, rand_bits, prefill);
      }

	// Unpacked-struct scalar leaves use the same exact feasible-domain
	// selection as direct scalar properties. Their randc history and mode
	// live on the nested value-object, while their RNG remains the owning
	// class object's stream.
      };

      bool single_elem_fast_ok = builder.elem_vars.size() == 1
	    && builder.prop_vars.empty() && builder.member_vars.empty()
	    && builder.member_elem_vars.empty()
	    && builder.size_vars.empty();
      auto sample_elements = [&](bool cyclic_only) {
      if (exact_joint && defer_joint) return;
	/* An element the hard constraints already pin (`dst[i] == src[i]') needs
	   no diversity objective; each objective costs the optimizer a lexicographic
	   round, so a few hundred pinned elements took minutes. */
      std::shared_ptr<Z3_model> pin_model;
      bool pin_tried = false;
      auto element_pinned = [&](Z3_ast var) -> bool {
	    if (builder.elem_vars.size() < 32 || builder.elem_vars.size() > 4096)
		  return false;
	    if (!pin_tried) {
		  pin_tried = true;
		  if (Z3_solver_check(ctx, base) == Z3_L_TRUE) {
			Z3_model m = Z3_solver_get_model(ctx, base);
			Z3_model_inc_ref(ctx, m);
			pin_model.reset(new Z3_model(m), [ctx](Z3_model*mp) {
			      Z3_model_dec_ref(ctx, *mp);
			      delete mp;
			});
		  }
	    }
	    Z3_ast value = nullptr;
	    if (!pin_model || !Z3_model_eval(ctx, *pin_model, var, true, &value))
		  return false;
	    Z3_ast differs = Z3_mk_not(ctx, Z3_mk_eq(ctx, var, value));
	    return Z3_solver_check_assumptions(ctx, base, 1, &differs) == Z3_L_FALSE;
      };
      for (auto& ev : builder.elem_vars) {
            if (exact_joint && !cyclic_only
                && !deferred_wide_joint_elements.count(ev.var)) continue;
            if (graph && builder.type(ev.idx)->property_is_randc(builder.local_index(ev.idx)) != cyclic_only)
                  continue;
	    if (!rand_elem_var_active_(builder, prop_active, ev))
		  continue;
	    if (uniform_sampled_vars.count(ev.var)) continue;

	    const string&elem_base_type = builder.type(ev.idx)->property_base_type(builder.local_index(ev.idx));
	    bool container_randc = builder.type(ev.idx)->property_is_randc(builder.local_index(ev.idx))
		  && !elem_base_type.empty()
		  && (elem_base_type[0] == 'D' || elem_base_type[0] == 'Q'
		      || elem_base_type[0] == 'M');
	    bool direct_dynamic_randc = container_randc && !ev.nested
		  && !builder.type(ev.idx)->property_is_dyn2(
			builder.local_index(ev.idx))
		  && !elem_base_type.empty() && elem_base_type[0] == 'D';
	    // ElemVar already identifies an array element, including singleton arrays.
	    bool element_randc = builder.type(ev.idx)->property_is_randc(
		  builder.local_index(ev.idx));
	    bool fallback_managed = dist_fallback_vars.count(ev.var)
		  || (ev.nested
		      ? fallback_ref(Z3Builder::VarRef::NESTED_ELEM,
		                     ev.idx, ev.leaf, ev.elem)
		      : fallback_ref(Z3Builder::VarRef::ELEM, ev.idx, ev.elem));
	    if (element_randc && !fallback_managed) {
		  vector<uint64_t> feasible;
		  bool enumerated = false;
		  if (single_elem_fast_ok)
			enumerated = z3_enumerate_domain_single_var_fast_(
			      ctx, base, ev.var, ev.width, feasible);
		  if (!enumerated)
			enumerated = z3_enumerate_domain(ctx, base, ev.var,
					 ev.width, feasible);
		  size_t sparse_cap = direct_dynamic_randc && ev.width > 20
			? (size_t)ENUM_DOMAIN_CAP : SPARSE_DOMAIN_CAP;
		  if (!enumerated
		      && !z3_isolated_count_exceeds_(ctx, base, ev.var,
						     ev.width, sparse_cap))
			enumerated = z3_enumerate_sparse_wide_domain_(
			      ctx, base, ev.var, ev.width, feasible, sparse_cap);

		  if (enumerated) {
			uint64_t chosen;
			uint64_t prefill = cobj_elem_bits(builder.object(ev.idx),
			  builder.local_index(ev.idx), ev.elem,
			  ev.nested ? ev.leaf : 0);
			vector<uint64_t> available;
			for (uint64_t candidate : feasible)
			      if (container_randc
				    ? !builder.object(ev.idx)->randc_container_seen(builder.local_index(ev.idx), ev.elem,
							    candidate)
				    : !builder.object(ev.idx)->randc_seen(builder.local_index(ev.idx), candidate,
						       ev.elem))
				    available.push_back(candidate);
			if (available.empty()
			    && find(feasible.begin(), feasible.end(), prefill)
				 != feasible.end())
			      chosen = prefill;
			else {
			      const vector<uint64_t>&pool = available.empty()
				    ? feasible : available;
			      chosen = pool[property_rng(ev.idx).uniform_index(
				    pool.size())];
			}
			if (container_randc) {
			      if (chosen != prefill)
				    builder.object(ev.idx)->randc_container_unmark(builder.local_index(ev.idx), ev.elem,
							   prefill);
			      builder.object(ev.idx)->randc_container_mark_feasible(builder.local_index(ev.idx), ev.elem,
							 chosen, feasible);
			} else {
			      if (chosen != prefill)
				    builder.object(ev.idx)->randc_unmark(builder.local_index(ev.idx), prefill, ev.elem);
			      builder.object(ev.idx)->randc_mark_feasible(builder.local_index(ev.idx), chosen, feasible,
							  ev.elem);
			}
                        sampled_randc_values[ev.var] = chosen;
			Z3_sort sort = Z3_mk_bv_sort(ctx, ev.width);
			Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen, sort);
			Z3_ast eq = Z3_mk_eq(ctx, ev.var, cv);
			Z3_optimize_assert(ctx, opt, eq);
			Z3_solver_assert(ctx, base, eq);
			continue;
		  }

                  if (direct_dynamic_randc && ev.width > 20) {
                        Z3_lbool status = Z3_solver_check(ctx, base);
                        if (status != Z3_L_FALSE) {
                              randc_sampling_failed = true;
                              randc_sampling_error = status == Z3_L_UNDEF
                                    ? "wide randc dynamic-array feasibility could not be decided exactly"
                                    : "wide randc dynamic-array feasible domain is not exactly enumerable";
                              return;
                        }
                  }

                  if (exact_joint) {
                        // Fixed-array leaves use the same per-leaf randc
                        // history API as scalar properties. A direct
                        // one-dimensional randc dynamic-array element uses
                        // its existing position-keyed history bank.
                        vvp_cobject*owner = builder.object(ev.idx);
                        size_t pid = builder.local_index(ev.idx);
                        if (direct_dynamic_randc && ev.width <= 20) {
                              uint64_t chosen = 0;
                              bool reset_cycle = false;
                              const char*sample_error = nullptr;
                              if (!z3_sample_constrained_randc_(ctx, base,
                                    ev.var, ev.width, owner, pid,
                                    property_rng(ev.idx), chosen,
                                    reset_cycle, &sample_error, 0, true,
                                    ev.elem, 0)) {
                                    if (sample_error) {
                                          randc_sampling_failed = true;
                                          randc_sampling_error = sample_error;
                                    } else {
                                          joint_randc_failed = true;
                                    }
                                    return;
                              }
                              uint64_t prefill = cobj_elem_bits(owner, pid,
                                    ev.elem);
                              if (chosen != prefill)
                                    owner->randc_container_unmark(pid,
                                          ev.elem, prefill);
                              vector<uint64_t> no_enumerated_domain;
                              owner->randc_container_mark_feasible(pid,
                                    ev.elem, chosen, no_enumerated_domain,
                                    0, reset_cycle);
                              sampled_randc_values[ev.var] = chosen;
                              Z3_ast cv = Z3_mk_unsigned_int64(ctx,
                                    chosen, Z3_mk_bv_sort(ctx, ev.width));
                              Z3_ast eq = Z3_mk_eq(ctx, ev.var, cv);
                              Z3_optimize_assert(ctx, opt, eq);
                              Z3_solver_assert(ctx, base, eq);
                              continue;
                        }
                        if (!container_randc && !ev.nested
                            && owner->randc_period(pid, ev.elem)) {
                              uint64_t chosen = 0;
                              bool reset_cycle = false;
                              const char*sample_error = nullptr;
                              if (!z3_sample_constrained_randc_(ctx, base,
                                    ev.var, ev.width, owner, pid,
                                    property_rng(ev.idx), chosen,
                                    reset_cycle, &sample_error, ev.elem)) {
                                    if (sample_error) {
                                          randc_sampling_failed = true;
                                          randc_sampling_error = sample_error;
                                    } else {
                                          joint_randc_failed = true;
                                    }
                                    return;
                              }
                              uint64_t prefill = cobj_elem_bits(owner, pid,
                                    ev.elem);
                              if (chosen != prefill)
                                    owner->randc_unmark(pid, prefill,
                                          ev.elem);
                              vector<uint64_t> no_enumerated_domain;
                              owner->randc_mark_feasible(pid, chosen,
                                    no_enumerated_domain, ev.elem,
                                    reset_cycle);
                              sampled_randc_values[ev.var] = chosen;
                              Z3_ast cv = Z3_mk_unsigned_int64(ctx,
                                    chosen, Z3_mk_bv_sort(ctx, ev.width));
                              Z3_ast eq = Z3_mk_eq(ctx, ev.var, cv);
                              Z3_optimize_assert(ctx, opt, eq);
                              Z3_solver_assert(ctx, base, eq);
                              continue;
                        }
                        joint_randc_failed = true;
                        return;
                  }
		  // An empty feasible set means the overall call is UNSAT, not
		  // that this randc domain exceeded the exact-enumeration bound.
		  // The normal solver failure below reports that result without a
		  // misleading cycle-completeness warning.
		  if (Z3_solver_check(ctx, base) == Z3_L_TRUE) {
			static bool warned_randc_array_wide = false;
			if (!warned_randc_array_wide) {
			      fprintf(stderr, "Warning: constrained randc unpacked-array "
				    "element domain could not be enumerated exactly "
				    "(width %u); cycle-completeness is not guaranteed "
				    "for it (further similar warnings suppressed).\n",
				    ev.width);
			      warned_randc_array_wide = true;
			}
		  }
	    }
	    if (!element_randc && !fallback_managed && ev.width > 64) {
		  vector<Z3_ast> values;
		  if (!z3_isolated_count_exceeds_(ctx, base, ev.var, ev.width,
						  WIDE_DOMAIN_CAP)
		      && z3_enumerate_wide_values_(ctx, base, ev.var, values)) {
			Z3_ast eq = Z3_mk_eq(ctx, ev.var,
			      values[property_rng(ev.idx).uniform_index(values.size())]);
			Z3_optimize_assert(ctx, opt, eq);
			Z3_solver_assert(ctx, base, eq);
			continue;
		  }
	    }
	    uint64_t rand_bits = 0;
	    vvp_vector4_t target_bits(ev.width > 64 ? ev.width : 0, BIT4_0);
	    for (unsigned b = 0; b < ev.width; ++b) {
		  bool one = property_rng(ev.idx).next() & 1;
		  if (one && b < 64) rand_bits |= (1ULL << b);
		  if (ev.width > 64) target_bits.set_bit(b, one ? BIT4_1 : BIT4_0);
		  if (ev.width <= 64 && b + 1 >= 64) break;
	    }
	    if (element_pinned(ev.var)) continue;
	    z3_minimize_diversity_(ctx, opt, ev.var, ev.width, rand_bits, target_bits);
      }
      };

      auto sample_member_elements = [&](bool cyclic_only) {
	if (exact_joint && (defer_joint || !cyclic_only)) return;
	for (auto&av : builder.member_elem_vars) {
	      if (!rand_member_elem_active_(builder, prop_active, av.outer,
					 av.member, av.elem)) continue;
	      vvp_cobject*owner = cobj_struct_prop(builder.object(av.outer),
					    builder.local_index(av.outer));
	      bool is_randc = owner
		    && owner->get_defn()->property_is_randc(av.member);
	      if (is_randc != cyclic_only && graph) continue;
	      bool fallback_managed = dist_fallback_vars.count(av.var)
		    || fallback_ref(Z3Builder::VarRef::MEMBER_ELEM,
			av.outer, av.member, av.elem);
	      vector<uint64_t> feasible;
	      bool enumerated = false;
	      if (!fallback_managed && is_randc) {
		    enumerated = z3_enumerate_domain(ctx, base, av.var,
					      av.width, feasible);
		    if (!enumerated)
			  enumerated = z3_enumerate_sparse_wide_domain_(
				ctx, base, av.var, av.width, feasible);
	      }
	      if (enumerated) {
		    uint64_t prefill = cobj_member_elem_bits(
			  builder.object(av.outer), builder.local_index(av.outer),
			  av.member, av.elem);
		    vector<uint64_t> available;
		    for (uint64_t candidate : feasible)
			  if (!owner->randc_seen(av.member, candidate, av.elem))
				available.push_back(candidate);
		    const vector<uint64_t>&pool = available.empty()
			  ? feasible : available;
		    uint64_t chosen = pool[property_rng(av.outer).uniform_index(
			  pool.size())];
		    if (chosen != prefill)
			  owner->randc_unmark(av.member, prefill, av.elem);
		    owner->randc_mark_feasible(av.member, chosen, feasible, av.elem);
		    sampled_randc_values[av.var] = chosen;
		    Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen,
			  Z3_mk_bv_sort(ctx, av.width));
		    Z3_ast eq = Z3_mk_eq(ctx, av.var, cv);
		    Z3_optimize_assert(ctx, opt, eq);
		    Z3_solver_assert(ctx, base, eq);
		    continue;
	      }
	      uint64_t target = cobj_member_elem_bits(builder.object(av.outer),
		    builder.local_index(av.outer), av.member, av.elem);
	      Z3_ast rv = Z3_mk_unsigned_int64(ctx, target,
		    Z3_mk_bv_sort(ctx, av.width));
	      Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx, av.var, rv));
	}
      };

      // IEEE 1800-2017/2023 18.4.2: randc precedes ordinary rand across
      // the complete graph, including variables in other objects' constraints.
      if (graph && !defer_ordered_joint_randc) {
            sample_scalars(true);
            sample_elements(true);
	    sample_member_elements(true);
      }
      if (randc_sampling_failed)
	    return fail_joint(randc_sampling_error);
      if (joint_randc_failed) {
            if (Z3_solver_check(ctx, base) == Z3_L_FALSE) return fail_joint(nullptr);
            return fail_joint("a randc stage could not be enumerated completely");
      }
      if (exact_joint && !defer_joint) {
            vector<Z3_ast> variables;
            std::set<Z3_ast> seen;
            auto add = [&](Z3_ast var) { if (seen.insert(var).second) variables.push_back(var); };
            auto used_by_dist = [&](Z3_ast variable) {
                  for (const auto&spec : builder.dist_specs) {
                        set<Z3_ast> leaves;
                        Z3_ast subject = builder.resolve_constant_aliases(
                              spec.subject);
                        if (!z3_collect_constants_(ctx, subject, leaves)
                            || leaves.count(variable)) return true;
                        for (Z3_ast guard : spec.guards) {
                              leaves.clear();
                              if (!z3_collect_constants_(ctx, guard, leaves)
                                  || leaves.count(variable)) return true;
                        }
                  }
                  return false;
            };
            auto property_ordered_after = [&](unsigned idx) {
                  for (const auto&pair : builder.order_pairs)
                        if (pair.second.kind == Z3Builder::OrderRef::PROP
                            && pair.second.idx == idx) return true;
                  return false;
            };
            for (const auto&pv : builder.prop_vars) {
                  if (!rand_scalar_active_(builder, prop_active, pv.idx))
                        continue;
                  bool randc = builder.type(pv.idx)->property_is_randc(
                        builder.local_index(pv.idx));
                  if (pv.width > 64 && !randc
                      && property_ordered_after(pv.idx)
                      && !used_by_dist(pv.var)) {
                        deferred_wide_joint_scalars.insert(pv.var);
                        continue;
                  }
                  add(pv.var);
            }
            for (const auto&ev : builder.elem_vars) {
                  if (!rand_elem_var_active_(builder, prop_active, ev))
                        continue;
                  bool randc = builder.type(ev.idx)->property_is_randc(
                        builder.local_index(ev.idx));
                  bool ordered_after = property_ordered_after(ev.idx);
                  for (const auto&pair : builder.order_pairs)
                        if ((pair.second.kind == Z3Builder::OrderRef::ELEM
                             && pair.second.idx == ev.idx
                             && pair.second.elem == ev.elem)
                            || (pair.second.kind == Z3Builder::OrderRef::NESTED_ELEM
                                && ev.nested && pair.second.idx == ev.idx
                                && pair.second.elem == ev.leaf
                                && pair.second.subelem == ev.elem))
                              ordered_after = true;
                  if (ev.width > 64 && !randc && ordered_after
                      && !used_by_dist(ev.var)) {
                        deferred_wide_joint_elements.insert(ev.var);
                        continue;
                  }
                  add(ev.var);
            }
            // Canonical graph struct leaves are PropVars, not MemberVars.
	    if (!builder.member_vars.empty() || !builder.member_elem_vars.empty())
                  return fail_joint("an unpacked-struct leaf lacks canonical storage");
            // Longest distance to a sink schedules partially ordered variables
            // as late as possible, with unordered variables in the final stage
            // (IEEE 1800-2017 18.5.10; IEEE 1800-2023 18.5.9).
            map<Z3Builder::OrderRef, unsigned> remaining;
            for (const auto&pair : builder.order_pairs) {
                  remaining[pair.first];
                  remaining[pair.second];
            }
            for (size_t pass = 0; pass < remaining.size(); ++pass) {
                  bool changed = false;
                  for (const auto&pair : builder.order_pairs) {
                        unsigned want = remaining[pair.second] + 1;
                        if (remaining[pair.first] < want) {
                              remaining[pair.first] = want;
                              changed = true;
                        }
                  }
                  if (!changed) break;
                  if (pass + 1 == remaining.size())
                        return fail_joint("cyclic joint solve-before ordering");
            }
            unsigned final_stage = 0;
            for (const auto&entry : remaining)
                  final_stage = max(final_stage, entry.second);
            map<Z3_ast, unsigned> stages;
            for (const auto&pv : builder.prop_vars) {
                  Z3Builder::OrderRef ref = {
                        Z3Builder::OrderRef::PROP, pv.idx, 0
                  };
                  auto found = remaining.find(ref);
                  if (found != remaining.end())
                        stages[pv.var] = final_stage - found->second;
            }
            for (const auto&ev : builder.elem_vars) {
                  Z3Builder::OrderRef ref;
                  ref.kind = ev.nested ? Z3Builder::OrderRef::NESTED_ELEM
                                       : Z3Builder::OrderRef::ELEM;
                  ref.idx = ev.idx;
                  ref.elem = ev.nested ? ev.leaf : ev.elem;
                  ref.subelem = ev.nested ? ev.elem : 0;
                  auto found = remaining.find(ref);
                  if (found != remaining.end())
                        stages[ev.var] = final_stage - found->second;
            }
            vector<vector<Z3_ast> > components;
            vector<pair<Z3_ast,Z3_ast> > preference_edges;
            for (const auto&spec : builder.dist_specs) {
                  if (dist_disabled(spec) || !dist_active(spec)) continue;
                  if (!z3_direct_constant_(ctx, spec.subject)) {
                        // A derived dist subject is a deterministic
                        // projection of its rand leaves. Include that
                        // projection in the complete tuple table so its
                        // weighted value can be pinned without inventing a
                        // separate random choice. This includes packed
                        // selects whose value depends on multiple rand leaves
                        // (for example, a vector and its randomized index),
                        // and packed-struct member projections.
                        // Signed literal/cast tags are equality-pinned
                        // occurrence aliases, not extra random leaves.
                        Z3_ast unaliased =
                              builder.resolve_constant_aliases(spec.subject);
                        set<Z3_ast> leaves;
                        bool collected = z3_collect_constants_(ctx, unaliased,
                              leaves);
                        unsigned projected_stage = 0;
                        if (collected) {
                              for (Z3_ast leaf : leaves) {
                                    auto leaf_stage = stages.find(leaf);
                                    unsigned leaf_rank = leaf_stage == stages.end()
                                          ? final_stage : leaf_stage->second;
                                    projected_stage = max(projected_stage,
                                          leaf_rank);
                              }
                        }
                        if (bv_width(ctx, unaliased) <= 64
                            && collected
                            && !leaves.empty()
                            && all_of(leaves.begin(), leaves.end(),
                                  [&](Z3_ast leaf) {
                                        return seen.count(leaf)
                                              && !active_randc_var(leaf);
                                  })) {
                              add(spec.subject);
                              stages[spec.subject] = projected_stage;
                              for (Z3_ast leaf : leaves)
                                    preference_edges.emplace_back(
                                          spec.subject, leaf);
                        }
                  }
                  for (const auto&branch : spec.branches) {
                        if (!branch.weight_expression) continue;
                        set<Z3_ast> weight_vars;
                        if (!z3_collect_constants_(ctx,
                                  branch.weight_expression, weight_vars))
                              return fail_joint("a random-dependent dist weight has an unsupported expression");
                        for (Z3_ast weight_var : weight_vars)
                              if (seen.count(weight_var))
                                    preference_edges.emplace_back(spec.subject,
                                          weight_var);
                  }
                  for (Z3_ast guard : spec.guards) {
                        set<Z3_ast> constants;
                        if (!z3_collect_constants_(ctx, guard, constants))
                              return fail_joint("a joint distribution guard contains an unsupported expression");
                        for (Z3_ast constant : constants)
                              preference_edges.emplace_back(spec.subject, constant);
                  }
            }
            if (!z3_joint_components_(ctx, base, variables, components,
                  preference_edges))
                  return fail_joint("the joint dependency graph contains an unsupported expression");
            {
                  /* IEEE 1800-2017 18.5.9: independent factors have a
                     Cartesian product of legal tuples. A variable the hard
                     constraints force to one value (a fixed clock a pair of
                     derived frequencies both mention) couples nothing, so
                     treat it as a constant of those factors; otherwise their
                     product exceeds the enumeration cap although each factor
                     is small. Only plain variables qualify: staged, randc and
                     dist-related ones keep their coupling. */
                  set<Z3_ast> preference_vars;
                  for (const auto&edge : preference_edges) {
                        preference_vars.insert(edge.first);
                        preference_vars.insert(edge.second);
                  }
                  set<Z3_ast> pinned;
                  for (const auto&component : components) {
                        if (component.size() < 2) continue;
                        for (Z3_ast var : component) {
                              if (stages.count(var) || active_randc_var(var)
                                  || preference_vars.count(var)) continue;
                              vector<vector<uint64_t> > one;
                              const char*why = nullptr;
                              if (z3_enumerate_joint_(ctx, base,
                                    vector<Z3_ast>(1, var), 1, one, why)
                                  == Z3_L_TRUE && one.size() == 1)
                                    pinned.insert(var);
                        }
                  }
                  if (!pinned.empty()
                      && !z3_joint_components_(ctx, base, variables, components,
                            preference_edges, &pinned))
                        return fail_joint("the joint dependency graph contains an unsupported expression");
            }
            vector<bool> ordered_components;
            for (const auto&component : components)
                  ordered_components.push_back(any_of(component.begin(),
                        component.end(), [&](Z3_ast var) {
                              return stages.count(var) || active_randc_var(var);
                        }));
            struct JointDistBinding {
                  const Z3Builder::DistSpec*spec;
                  size_t subject_column;
                  unsigned stage;
                  bool conditional;
            };
            vector<vector<JointDistBinding> > distributions(components.size());
            for (auto&spec : builder.dist_specs) {
                  if (dist_disabled(spec)) continue;
                  // IEEE 1800-2017 18.5.4; IEEE 1800-2023 18.5.3.
                  // Conditional constraints are implications (2017 18.5.7;
                  // 2023 18.5.6). Their dist has no preference when its
                  // enclosing guards are false. Prove activation against the
                  // complete hard constraint set before any joint draw; a
                  // variable guard needs conditional-fiber sampling and must
                  // not be treated as an unconditional preference.
                  bool conditional = false;
                  if (!spec.guards.empty()) {
                        Z3_ast active = spec.guards.size() == 1
                              ? spec.guards.front()
                              : Z3_mk_and(ctx, (unsigned)spec.guards.size(),
                                    spec.guards.data());
                        Z3_ast inactive = Z3_mk_not(ctx, active);
                        Z3_lbool can_activate = Z3_solver_check_assumptions(
                              ctx, base, 1, &active);
                        Z3_lbool can_deactivate = Z3_solver_check_assumptions(
                              ctx, base, 1, &inactive);
                        if (can_activate == Z3_L_UNDEF
                            || can_deactivate == Z3_L_UNDEF)
                              return fail_joint("the joint distribution guard proof returned UNKNOWN");
                        if (can_activate == Z3_L_FALSE
                            && can_deactivate == Z3_L_FALSE)
                              return fail_joint(nullptr);
                        if (can_activate == Z3_L_FALSE) continue;
                        conditional = can_deactivate != Z3_L_FALSE;
                        spec.exact_supported = spec.exact_supported_without_guard;
                  }
                  // A discarded soft owner or non-ground item still lacks an
                  // exact joint interpretation. Random-dependent weights are
                  // accepted only when their value is fixed by an earlier
                  // solve-before prefix.
                  if (spec.disableable || !spec.exact_supported)
                        return fail_joint("joint dist requires an unconditional hard distribution with ground items");
                  if (!dist_active(spec)) continue;
                  bool found = false;
                  size_t component_index = components.size();
                  for (size_t ci = 0; ci < components.size(); ++ci) {
                        const auto&component = components[ci];
                        auto subject = find(component.begin(), component.end(), spec.subject);
                        if (subject == component.end()) continue;
                        unsigned stage = final_stage;
                        auto subject_stage = stages.find(spec.subject);
                        if (subject_stage != stages.end())
                              stage = subject_stage->second;
                        distributions[ci].push_back({
                              &spec, (size_t)(subject - component.begin()), stage,
                              conditional
                        });
                        component_index = ci;
                        found = true;
                        break;
                  }
                  if (!found)
                        return fail_joint("joint dist requires a direct canonical scalar or element subject");
                  const auto&component = components[component_index];
            }
            auto covered_by_binary_bit_dists = [&](Z3_ast variable,
                  unsigned through_stage,
                  const vector<JointDistBinding>&bindings) {
                  unsigned width = bv_width(ctx, variable);
                  if (width < 2 || width > 64) return false;
                  vector<bool> covered(width, false);
                  for (const auto&binding : bindings) {
                        if (binding.conditional
                            || binding.stage > through_stage) continue;
                        const auto&spec = *binding.spec;
                        if (!spec.exact_supported || !spec.state_weights
                            || spec.disableable || spec.requires_large_exact)
                              continue;
                        Z3_ast subject = builder.resolve_constant_aliases(
                              spec.subject);
                        subject = Z3_simplify(ctx, subject);
                        if (Z3_get_ast_kind(ctx, subject) != Z3_APP_AST
                            || bv_width(ctx, subject) != 1) continue;
                        Z3_app app = Z3_to_app(ctx, subject);
                        Z3_func_decl decl = Z3_get_app_decl(ctx, app);
                        if (Z3_get_decl_kind(ctx, decl) != Z3_OP_EXTRACT
                            || Z3_get_decl_num_parameters(ctx, decl) != 2)
                              continue;
                        int high = Z3_get_decl_int_parameter(ctx, decl, 0);
                        int low = Z3_get_decl_int_parameter(ctx, decl, 1);
                        if (high != low || low < 0
                            || (unsigned)low >= width) continue;
                        set<Z3_ast> leaves;
                        if (!z3_collect_constants_(ctx, subject, leaves)
                            || leaves.size() != 1
                            || *leaves.begin() != variable) continue;
                        bool has_zero = false, has_one = false;
                        for (const auto&branch : spec.branches) {
                              if (!branch.weight || branch.is_range
                                  || branch.comparison_signed
                                  || branch.value_width == 0
                                  || branch.lo > 1) continue;
                              if (branch.lo == 0) has_zero = true;
                              else has_one = true;
                        }
                        if (has_zero && has_one) covered[low] = true;
                  }
                  return all_of(covered.begin(), covered.end(),
                        [](bool bit) { return bit; });
            };
            // Prove every complete factor before drawing. A cap/UNKNOWN after
            // choosing a weighted value could otherwise bias successful calls.
            vector<vector<vector<uint64_t> > > tables(components.size());
            vector<bool> full_power_component(components.size(), false);
            vector<unsigned> full_power_bits(components.size(), 0);
            vector<bool> projected_dist_component(components.size(), false);
            /* A component too large to enumerate that carries no dist, randc or
               solve-before promise needs only a valid joint assignment: sample it
               column by column against the hard solver. */
            /* ponytail: until a symbolic uniform sampler replaces it, ordinary
               over-cap components use checked candidates and warn; uniformity is
               not guaranteed for their constrained solution sets. */
            vector<bool> sampled_component(components.size(), false);
            /* An ordered or randc component past the enumeration cap is
               drawn stage by stage from a BDD (18.5.9; randc first, 18.4.2):
               earlier stages first, each uniform over its projection. */
            vector<bool> bdd_component(components.size(), false);
            auto bdd_stages = [&](size_t ci, bool with_randc) {
                  map<unsigned, vector<Z3_ast> > by_stage;
                  vector<Z3_ast> randc;
                  for (Z3_ast var : components[ci]) {
                        if (active_randc_var(var)) {
                              if (with_randc) randc.push_back(var);
                              continue;
                        }
                        auto found = stages.find(var);
                        by_stage[found == stages.end() ? final_stage
                                                       : found->second].push_back(var);
                  }
                  vector<vector<Z3_ast> > out;
                  if (!randc.empty()) out.push_back(randc);
                  for (auto&stage : by_stage) out.push_back(stage.second);
                  return out;
            };
            for (size_t ci = 0; ci < components.size(); ++ci) {
                  bool component_has_randc = any_of(components[ci].begin(),
                        components[ci].end(), active_randc_var);
                  if (distributions[ci].size() > 1
                      && !(defer_ordered_joint_randc
                           && component_has_randc)) continue;
                  bool ordered_component = false;
                  bool component_has_dist_spec = false;
                  for (Z3_ast var : components[ci])
                        ordered_component |= stages.count(var) != 0;
                  for (const auto&spec : builder.dist_specs)
                        component_has_dist_spec |= find(
                              components[ci].begin(), components[ci].end(),
                              spec.subject) != components[ci].end();
                  bool ordinary_component = distributions[ci].empty()
                        && !component_has_dist_spec && !component_has_randc
                        && !ordered_component;
                  if (ordinary_component && components[ci].size() > 1
                      && z3_joint_domain_exceeds_cap_(ctx, components[ci],
                            ENUM_DOMAIN_CAP)) {
                        sampled_component[ci] = true;
                        continue;
                  }
                  /* An ordered or randc component whose BDD counts more
                     solutions than the table cap is proved here, like a
                     table, and drawn from the BDD later. */
                  if (distributions[ci].empty() && !component_has_dist_spec
                      && (component_has_randc || ordered_component)) {
                        uint64_t count = 0;
                        Z3_lbool proved = z3_bdd_pin_stages_(ctx, base, opt,
                              bdd_stages(ci, true), nullptr, &count);
                        if (proved == Z3_L_FALSE) return fail_joint(nullptr);
                        if (proved == Z3_L_TRUE && count > ENUM_DOMAIN_CAP) {
                              bdd_component[ci] = true;
                              continue;
                        }
                  }
                  const char*reason = nullptr;
                  Z3_lbool enumerated = z3_enumerate_joint_(ctx, base,
                        components[ci], ENUM_DOMAIN_CAP, tables[ci], reason);
                  if (enumerated != Z3_L_TRUE) {
                        bool simple_component = components[ci].size() == 1
                              && distributions[ci].empty()
                              && !component_has_dist_spec
                              && !component_has_randc
                              && !ordered_component;
                        /* A single unconditional dist can be sampled on its
                           own when the remaining projection is bounded. Each
                           residual fiber is a subset of that projection. */
                        if (enumerated == Z3_L_UNDEF && reason
                            && strcmp(reason,
                               "the complete joint solution set exceeds the enumeration limit") == 0
                            && distributions[ci].size() == 1
                            && !distributions[ci][0].conditional
                            && all_of(distributions[ci][0].spec->branches.begin(),
                                  distributions[ci][0].spec->branches.end(),
                                  [](const Z3Builder::DistBranch&branch) {
                                        return !branch.weight_expression;
                                  })
                            && !component_has_randc && !ordered_component
                            && builder.order_pairs.empty()) {
                              const JointDistBinding&binding =
                                    distributions[ci][0];
                              vector<Z3_ast> residual;
                              for (Z3_ast var : components[ci])
                                    if (var != binding.spec->subject)
                                          residual.push_back(var);
                              vector<vector<uint64_t> > residual_values;
                              const char*residual_reason = nullptr;
                              uint64_t ignored = 0;
                              bool valid = z3_enumerate_joint_(ctx, base,
                                    residual, ENUM_DOMAIN_CAP,
                                    residual_values, residual_reason)
                                    == Z3_L_TRUE
                                    && z3_resolve_dist_exact(ctx, base, opt,
                                          *binding.spec,
                                          owner_rng(binding.spec->rng_owner),
                                          ignored, false, true);
                              if (valid) {
                                    projected_dist_component[ci] = true;
                                    continue;
                              }
                        }
                        if (enumerated == Z3_L_UNDEF && reason
                            && strcmp(reason,
                               "the complete joint solution set exceeds the enumeration limit") == 0
                            && simple_component
                            && z3_full_power_two_domain_(ctx, base,
                                  components[ci][0], full_power_bits[ci])) {
                              // The proof establishes a complete power-of-two
                              // prefix, so uniform direct sampling is exactly
                              // the same distribution as choosing uniformly
                              // from its fully enumerated tuple table.
                              full_power_component[ci] = true;
                              continue;
                        }
                        if (enumerated == Z3_L_UNDEF && reason
                            && (strcmp(reason,
                               "the complete joint solution set exceeds the enumeration limit") == 0
                                || strcmp(reason,
                               "a joint variable exceeds the supported 64-bit width") == 0)
                            && distributions[ci].empty() && !component_has_dist_spec
                            && !component_has_randc && !ordered_component) {
                              sampled_component[ci] = true;
                              continue;
                        }
                        return fail_joint(reason);
                  }
            }
            auto guard_active = [&](const JointDistBinding&binding) -> int {
                  if (!binding.conditional) return 1;
                  const auto&guards = binding.spec->guards;
                  Z3_ast active = guards.size() == 1 ? guards.front()
                        : Z3_mk_and(ctx, (unsigned)guards.size(),
                              guards.data());
                  Z3_ast inactive = Z3_mk_not(ctx, active);
                  Z3_lbool yes = Z3_solver_check_assumptions(ctx, base, 1, &active);
                  Z3_lbool no = Z3_solver_check_assumptions(ctx, base, 1, &inactive);
                  if (yes == Z3_L_UNDEF || no == Z3_L_UNDEF
                      || yes == no) return -1;
                  return yes == Z3_L_TRUE ? 1 : 0;
            };
            // A conditional preference is due only after its strict
            // solve-before prefix. Prove every feasible prefix and the
            // residual weighted factors before any RNG draw. Substitution
            // removes the pinned guard from each hard clause; the ordinary
            // occurrence partition then includes auxiliary/state identities.
            for (size_t ci = 0; ci < components.size(); ++ci) {
                  const auto&bindings = distributions[ci];
                  if (none_of(bindings.begin(), bindings.end(),
                        [](const JointDistBinding&b) { return b.conditional; }))
                        continue;
                  if (defer_ordered_joint_randc) {
                        // The single-binding preflight below proves the guard
                        // and weights with randc and earlier stages pinned.
                        if (bindings.size() == 1 && !tables[ci].empty())
                              continue;
                        return fail_joint("a conditional joint distribution with randc cannot be proved exactly");
                  }
                  const auto&component = components[ci];
                  for (unsigned stage = 0; stage <= final_stage; ++stage) {
                        bool distribution_due = any_of(bindings.begin(), bindings.end(),
                              [&](const JointDistBinding&b) {
                                    return b.stage == stage;
                              });
                        if (!distribution_due) continue;
                        vector<Z3_ast> prefix_vars;
                        for (Z3_ast var : component) {
                              auto found = stages.find(var);
                              if (found != stages.end() && found->second < stage)
                                    prefix_vars.push_back(var);
                        }
                        /* A full one-variable power-of-two projection is a
                         * symbolic proof that every prefix value has a hard
                         * completion. Constant dist weights cannot make any
                         * of those legal fibers fail. */
                        unsigned prefix_bits = 0;
                        bool full_prefix = prefix_vars.size() == 1;
                        if (full_prefix
                            && !z3_full_power_two_domain_(ctx, base,
                                  prefix_vars.front(), prefix_bits))
                              full_prefix = z3_full_power_two_projection_(ctx,
                                    base, prefix_vars.front(), prefix_bits);
                        (void)prefix_bits;
                        if (full_prefix) {
                              bool full_support = true;
                              for (const auto&binding : bindings) {
                                    if (binding.stage != stage) continue;
                                    if (!z3_constant_dist_weights_(
                                                *binding.spec)) {
                                          full_support = false;
                                          break;
                                    }
                              }
                              if (full_support) continue;
                        }
                        /* Any other prefix past the enumeration cap: a BDD
                         * over the hard constraints proves they have a
                         * solution, and the draw takes each prefix stage from
                         * the same BDD, so only prefixes with a completion are
                         * drawn (18.5.9). Constant weights cannot make one of
                         * those fibers fail (18.5.3). */
                        bool constant_weights = !prefix_vars.empty();
                        for (const auto&binding : bindings)
                              if (binding.stage == stage
                                  && !z3_constant_dist_weights_(*binding.spec))
                                    constant_weights = false;
                        if (!full_prefix && constant_weights) {
                              uint64_t count = 0;
                              Z3_lbool proved = z3_bdd_pin_stages_(ctx, base,
                                    opt, vector<vector<Z3_ast> >(1, prefix_vars),
                                    nullptr, &count);
                              if (proved == Z3_L_FALSE) return fail_joint(nullptr);
                              if (proved == Z3_L_TRUE && count > ENUM_DOMAIN_CAP)
                                    continue;
                        }
                        vector<vector<uint64_t> > prefixes;
                        const char*reason = nullptr;
                        if (z3_enumerate_joint_(ctx, base, prefix_vars,
                              ENUM_DOMAIN_CAP, prefixes, reason) != Z3_L_TRUE)
                              return fail_joint(reason ? reason
                                    : "a conditional joint prefix cannot be enumerated exactly");
                        for (const auto&prefix : prefixes) {
                              Z3_solver_push(ctx, base);
                              vector<Z3_ast> values;
                              for (size_t i = 0; i < prefix_vars.size(); ++i) {
                                    Z3_ast value = Z3_mk_unsigned_int64(ctx,
                                          prefix[i], Z3_get_sort(ctx, prefix_vars[i]));
                                    values.push_back(value);
                                    Z3_solver_assert(ctx, base,
                                          Z3_mk_eq(ctx, prefix_vars[i], value));
                              }
                              const char*failure = nullptr;
                              set<Z3_ast> weighted;
                              for (const auto&binding : bindings) {
                                    if (binding.stage != stage) continue;
                                    int active = guard_active(binding);
                                    if (active < 0) {
                                          failure = "a joint distribution has an unresolved random guard";
                                          break;
                                    }
                                    if (!active) continue;
                                    weighted.insert(binding.spec->subject);
                                    Z3Builder::DistSpec materialized;
                                    const Z3Builder::DistSpec* resolved_spec =
                                          materialize_dist_for(*binding.spec, materialized);
                                    uint64_t ignored = 0;
                                    if (!resolved_spec
                                          || !z3_resolve_dist_exact(ctx, base, opt,
                                          *resolved_spec,
                                          owner_rng(binding.spec->rng_owner),
                                          ignored, false, true)) {
                                          failure = "an active conditional joint distribution cannot be validated exactly";
                                          break;
                                    }
                              }
                              if (!failure && weighted.size() > 1) {
                                    Z3_solver residual = Z3_mk_simple_solver(ctx);
                                    Z3_solver_inc_ref(ctx, residual);
                                    Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
                                    Z3_ast_vector_inc_ref(ctx, assertions);
                                    for (unsigned i = 0; i < Z3_ast_vector_size(ctx, assertions); ++i) {
                                          Z3_ast clause = Z3_ast_vector_get(ctx, assertions, i);
                                          if (!prefix_vars.empty())
                                                clause = Z3_substitute(ctx, clause,
                                                      (unsigned)prefix_vars.size(),
                                                      prefix_vars.data(), values.data());
                                          Z3_solver_assert(ctx, residual, Z3_simplify(ctx, clause));
                                    }
                                    Z3_ast_vector_dec_ref(ctx, assertions);
                                    vector<Z3_ast> remaining_vars;
                                    for (Z3_ast var : component)
                                          if (find(prefix_vars.begin(), prefix_vars.end(), var)
                                                == prefix_vars.end())
                                                remaining_vars.push_back(var);
                                    vector<vector<Z3_ast> > factors;
                                    if (!z3_joint_components_(ctx, residual,
                                          remaining_vars, factors)) {
                                          failure = "a conditional joint residual factor cannot be proved";
                                    } else {
                                          for (const auto&factor : factors) {
                                                unsigned due = 0;
                                                for (Z3_ast subject : weighted)
                                                      due += find(factor.begin(), factor.end(), subject)
                                                            != factor.end();
                                                if (due > 1) {
                                                      failure = "coupled same-stage conditional distributions lack a complete fiber proof";
                                                      break;
                                                }
                                          }
                                    }
                                    Z3_solver_dec_ref(ctx, residual);
                              }
                              if (!failure) {
                                    vector<Z3_ast> projection;
                                    for (Z3_ast var : component) {
                                          unsigned due = final_stage;
                                          auto found = stages.find(var);
                                          if (found != stages.end()) due = found->second;
                                          if (due == stage && !weighted.count(var))
                                                projection.push_back(var);
                                    }
                                    if (!projection.empty()) {
                                          vector<vector<uint64_t> > projection_values;
                                          const char*projection_reason = nullptr;
                                          if (z3_enumerate_joint_(ctx, base, projection,
                                                ENUM_DOMAIN_CAP, projection_values,
                                                projection_reason) != Z3_L_TRUE)
                                                failure = projection_reason ? projection_reason
                                                      : "an inactive conditional subject cannot be sampled exactly";
                                    }
                              }
                              Z3_solver_pop(ctx, base, 1);
                              if (failure) return fail_joint(failure);
                        }
                  }
            }
            // IEEE 1800-2017 18.5.4 and IEEE 1800-2023 18.5.3 do
            // not define product weights (or any other combination rule) for
            // separate dist expressions in one coupled component. Resolve
            // them in stable IR order within each solve-before stage. Before
            // drawing, prove every unweighted stage projection is globally
            // bounded: any later conditional fiber is a subset of this set,
            // so a random prefix cannot decide whether the cap is exceeded.
            // The 2023 retained source-range mass policy is also a valid 2017
            // implementation choice when other constraints exclude weighted
            // choices; do not require complete ranges in this staged path.
            bool has_multiple_distributions = any_of(distributions.begin(),
                  distributions.end(), [](const vector<JointDistBinding>&v) {
                        return v.size() > 1;
                  });
            if (has_multiple_distributions) {
                  Z3_lbool feasible = Z3_solver_check(ctx, base);
                  if (feasible == Z3_L_FALSE) return fail_joint(nullptr);
                  if (feasible != Z3_L_TRUE)
                        return fail_joint("the solver returned UNKNOWN while preflighting coupled distributions");
            }
            for (size_t ci = 0; ci < components.size(); ++ci) {
                  const auto&bindings = distributions[ci];
                  if (bindings.size() <= 1) continue;
                  const auto&component = components[ci];
                  set<Z3_ast> weighted;
                  for (const auto&binding : bindings) {
                        weighted.insert(binding.spec->subject);
                        if (binding.conditional) continue;
                        Z3Builder::DistSpec materialized;
                        const Z3Builder::DistSpec* resolved_spec =
                              materialize_dist_for(*binding.spec, materialized);
                        uint64_t ignored = 0;
                        if (!resolved_spec
                              || !z3_resolve_dist_exact(ctx, base, opt,
                              *resolved_spec,
                              owner_rng(binding.spec->rng_owner), ignored,
                              false, true))
                              return fail_joint("a coupled distribution cannot be sampled exactly");
                  }
                  for (unsigned stage = 0; stage <= final_stage; ++stage) {
                        vector<Z3_ast> projection;
                        for (Z3_ast var : component) {
                              unsigned due = final_stage;
                              auto found = stages.find(var);
                              if (found != stages.end()) due = found->second;
                              if (due == stage && !weighted.count(var)
                                  && !covered_by_binary_bit_dists(var, stage,
                                        bindings))
                                    projection.push_back(var);
                        }
                        if (projection.empty()) continue;
                        unsigned projection_bits = 0;
                        bool full_projection = projection.size() == 1;
                        if (full_projection
                            && !z3_full_power_two_domain_(ctx, base,
                                  projection.front(), projection_bits))
                              full_projection = z3_full_power_two_projection_(
                                    ctx, base, projection.front(),
                                    projection_bits);
                        if (full_projection) continue;
                          /* Past the cap, a BDD proves the projection
                           * nonempty; the draw takes it from the same BDD
                           * (18.5.9). Its count is cheap; enumerating up to
                           * the cap first would not be. */
                        uint64_t projection_count = 0;
                        Z3_lbool counted = z3_bdd_pin_stages_(ctx, base, opt,
                              vector<vector<Z3_ast> >(1, projection), nullptr,
                              &projection_count);
                        if (counted == Z3_L_FALSE) return fail_joint(nullptr);
                        if (counted == Z3_L_TRUE
                            && projection_count > ENUM_DOMAIN_CAP)
                              continue;
                        vector<vector<uint64_t> > values;
                        const char*reason = nullptr;
                        if (z3_enumerate_joint_(ctx, base, projection,
                              ENUM_DOMAIN_CAP, values, reason) != Z3_L_TRUE)
                              return fail_joint(reason ? reason
                                    : "a coupled stage projection cannot be proved");
                  }
            }
            // Prove every ordered prefix can resolve its due distribution
            // before consuming any random draw. Ordered components keep the
            // existing complete-range requirement: 2023 18.5.3
            // specifies retained source-range mass after exclusions, while
            // 2017 18.5.4 has different per-value wording. Validation moves
            // prefix-dependent exclusions, range/weight caps, and any solver
            // UNKNOWN ahead of all component/stage sampling. An independent
            // component keeps ordinary distribution range semantics.
            if (!builder.order_pairs.empty()) {
                  for (size_t ci = 0; ci < components.size(); ++ci) {
                        if (distributions[ci].size() != 1) continue;
                        const auto*spec = distributions[ci][0].spec;
                        const auto&component = components[ci];
                        unsigned dist_stage = final_stage;
                        auto subject_stage = stages.find(spec->subject);
                        if (subject_stage != stages.end())
                              dist_stage = subject_stage->second;
                        if (active_randc_var(spec->subject))
                              return fail_joint("a randc variable cannot be used as a distribution subject");
                        vector<size_t> prefix_columns;
                        for (size_t i = 0; i < component.size(); ++i) {
                              auto found = stages.find(component[i]);
                              if (active_randc_var(component[i])
                                  || (found != stages.end()
                                      && found->second < dist_stage))
                                    prefix_columns.push_back(i);
                        }
                        set<vector<uint64_t> > prefixes;
                        for (const auto&tuple : tables[ci]) {
                              vector<uint64_t> prefix;
                              for (size_t column : prefix_columns)
                                    prefix.push_back(tuple[column]);
                              prefixes.insert(std::move(prefix));
                        }
                        for (const auto&prefix : prefixes) {
                              Z3_solver_push(ctx, base);
                              for (size_t i = 0; i < prefix_columns.size(); ++i) {
                                    size_t column = prefix_columns[i];
                                    Z3_ast value = Z3_mk_unsigned_int64(ctx,
                                          prefix[i], Z3_get_sort(ctx, component[column]));
                                    Z3_solver_assert(ctx, base,
                                          Z3_mk_eq(ctx, component[column], value));
                              }
                              uint64_t ignored = 0;
                              int active = guard_active(distributions[ci][0]);
                              bool valid = active >= 0;
                              if (valid && active) {
                                    Z3Builder::DistSpec prefix_spec;
                                    valid = materialize_dist_weights(*spec,
                                          prefix_spec)
                                          && z3_resolve_dist_exact(ctx, base,
                                                opt, prefix_spec,
                                                owner_rng(spec->rng_owner),
                                                ignored,
                                                ordered_components[ci], true);
                              }
                              Z3_solver_pop(ctx, base, 1);
                              if (!valid)
                                    return fail_joint("an ordered distribution cannot be resolved for every proved prefix fiber");
                        }
                  }
            }
            if (defer_ordered_joint_randc) {
                  // randc has an implicit priority before every ordinary rand
                  // variable (18.4.2). Keep the established canonical
                  // per-property chooser/history transaction, but defer its
                  // draws until every exact component and ordered prefix has
                  // been proved. A cap or UNKNOWN therefore cannot make a
                  // successful call conditional on a randc draw.
                  for (size_t ci = 0; ci < components.size(); ++ci) {
                        const auto&bindings = distributions[ci];
                        if (bindings.size() <= 1) continue;
                        const auto&component = components[ci];
                        vector<size_t> randc_columns;
                        for (size_t column = 0; column < component.size(); ++column)
                              if (active_randc_var(component[column]))
                                    randc_columns.push_back(column);
                        if (randc_columns.empty()) continue;
                        for (const auto&binding : bindings)
                              if (active_randc_var(binding.spec->subject))
                                    return fail_joint("a randc variable cannot be used as a distribution subject");

                        // Traverse every possible prefix of the already-proved
                        // complete table. This is a proof only: support queries
                        // consume no RNG and install no pins. Weighted subjects
                        // use stable IR order, matching the actual sampler.
                        vector<vector<vector<uint64_t> > > fibers;
                        map<vector<uint64_t>, vector<vector<uint64_t> > > by_randc;
                        for (const auto&tuple : tables[ci]) {
                              vector<uint64_t> prefix;
                              for (size_t column : randc_columns)
                                    prefix.push_back(tuple[column]);
                              by_randc[prefix].push_back(tuple);
                        }
                        for (auto&entry : by_randc)
                              fibers.push_back(std::move(entry.second));
                        set<size_t> pinned_columns(randc_columns.begin(),
                              randc_columns.end());
                        set<Z3_ast> weighted;
                        for (const auto&binding : bindings)
                              weighted.insert(binding.spec->subject);

                        for (unsigned stage = 0; stage <= final_stage; ++stage) {
                              for (const auto&binding : bindings) {
                                    if (binding.stage != stage) continue;
                                    vector<vector<vector<uint64_t> > > next;
                                    for (const auto&fiber : fibers) {
                                          if (fiber.empty())
                                                return fail_joint("a coupled randc distribution has an empty proved prefix fiber");
                                          size_t next_before = next.size();
                                          map<uint64_t, vector<vector<uint64_t> > > candidates;
                                          for (const auto&tuple : fiber)
                                                candidates[tuple[binding.subject_column]]
                                                      .push_back(tuple);
                                          for (auto&candidate : candidates) {
                                                Z3_solver_push(ctx, base);
                                                for (size_t column : pinned_columns) {
                                                      Z3_ast value = Z3_mk_unsigned_int64(ctx,
                                                            fiber[0][column],
                                                            Z3_get_sort(ctx, component[column]));
                                                      Z3_solver_assert(ctx, base,
                                                            Z3_mk_eq(ctx, component[column], value));
                                                }
                                                // Pin the complete physical subject value
                                                // from the proved table, then ask the exact
                                                // resolver whether any positive-weight item
                                                // admits it. This reuses candidate_pin's
                                                // exact sizing/sign rules and also represents
                                                // narrow items that leave high subject bits
                                                // unconstrained.
                                                Z3_ast subject = Z3_mk_unsigned_int64(ctx,
                                                      candidate.first,
                                                      Z3_get_sort(ctx, component[
                                                            binding.subject_column]));
                                                Z3_solver_assert(ctx, base,
                                                      Z3_mk_eq(ctx, component[
                                                            binding.subject_column], subject));
                                                Z3Builder::DistSpec materialized;
                                                const Z3Builder::DistSpec* resolved_spec =
                                                      materialize_dist_for(*binding.spec,
                                                            materialized);
                                                uint64_t ignored = 0;
                                                bool indeterminate = false;
                                                bool valid = resolved_spec
                                                      && z3_resolve_dist_exact(ctx,
                                                      base, opt, *resolved_spec,
                                                      owner_rng(binding.spec->rng_owner),
                                                      ignored, false, true,
                                                      &indeterminate);
                                                Z3_solver_pop(ctx, base, 1);
                                                if (indeterminate)
                                                      return fail_joint("a coupled randc distribution prefix could not be proved exactly");
                                                if (valid)
                                                      next.push_back(std::move(candidate.second));
                                          }
                                          if (next.size() == next_before)
                                                return fail_joint("a coupled randc distribution cannot be resolved for every proved prefix fiber");
                                    }
                                    fibers.swap(next);
                                    pinned_columns.insert(binding.subject_column);
                              }

                              vector<size_t> columns;
                              for (size_t column = 0; column < component.size(); ++column) {
                                    unsigned due = final_stage;
                                    auto found = stages.find(component[column]);
                                    if (found != stages.end()) due = found->second;
                                    if (due == stage
                                        && !weighted.count(component[column])
                                        && !pinned_columns.count(column))
                                          columns.push_back(column);
                              }
                              if (columns.empty()) continue;
                              vector<vector<vector<uint64_t> > > next;
                              for (const auto&fiber : fibers) {
                                    map<vector<uint64_t>, vector<vector<uint64_t> > > split;
                                    for (const auto&tuple : fiber) {
                                          vector<uint64_t> projection;
                                          for (size_t column : columns)
                                                projection.push_back(tuple[column]);
                                          split[projection].push_back(tuple);
                                    }
                                    for (auto&entry : split)
                                          next.push_back(std::move(entry.second));
                              }
                              fibers.swap(next);
                              pinned_columns.insert(columns.begin(), columns.end());
                        }
                  }
                  sample_scalars(true);
                  sample_elements(true);
                  if (joint_randc_failed) {
                        if (Z3_solver_check(ctx, base) == Z3_L_FALSE)
                              return fail_joint(nullptr);
                        return fail_joint("a randc stage could not be enumerated completely");
                  }
                  // The tables were proved before the draw. Restrict each to
                  // the randc prefix now pinned in base; every selected randc
                  // value came from a feasible domain, so its component keeps
                  // at least one complete tuple.
                  for (size_t ci = 0; ci < components.size(); ++ci) {
                        if (bdd_component[ci]) continue;
                        auto&tuples = tables[ci];
                        const auto&component = components[ci];
                        for (size_t column = 0; column < component.size(); ++column) {
                              Z3_ast var = component[column];
                              if (!active_randc_var(var)) continue;
                              auto sampled = sampled_randc_values.find(var);
                              if (sampled == sampled_randc_values.end())
                                    return fail_joint("an active randc variable was not sampled");
                              uint64_t bits = sampled->second;
                              unsigned width = bv_width(ctx, var);
                              if (width < 64)
                                    bits &= (uint64_t(1) << width) - 1;
                              tuples.erase(remove_if(tuples.begin(), tuples.end(),
                                    [&](const vector<uint64_t>&tuple) {
                                          return tuple[column] != bits;
                                    }), tuples.end());
                              if (tuples.empty())
                                    return fail_joint("a sampled randc value has no proved joint tuple");
                        }
                  }
            }
            for (size_t ci = 0; ci < components.size(); ++ci) {
                  if (bdd_component[ci]) {
                        /* The randc values are pinned by now. */
                        Z3_lbool drawn = z3_bdd_pin_stages_(ctx, base, opt,
                              bdd_stages(ci, false), &root_rng);
                        if (drawn == Z3_L_FALSE) return fail_joint(nullptr);
                        if (drawn != Z3_L_TRUE)
                              return fail_joint("an ordered joint component could not be drawn from its BDD");
                        continue;
                  }
                  const auto&component = components[ci];
                  auto&tuples = tables[ci];
                  const auto&bindings = distributions[ci];
                  const auto*spec = bindings.size() == 1
                        ? bindings[0].spec : nullptr;
                  size_t subject_column = spec
                        ? bindings[0].subject_column : 0;
                  unsigned dist_stage = final_stage;
                  if (spec) {
                        dist_stage = bindings[0].stage;
                  }
                  auto pin_column = [&](size_t column, uint64_t bits) {
                        Z3_ast value = Z3_mk_unsigned_int64(ctx, bits,
                              Z3_get_sort(ctx, component[column]));
                        Z3_ast pin = Z3_mk_eq(ctx, component[column], value);
                        Z3_solver_assert(ctx, base, pin);
                        Z3_optimize_assert(ctx, opt, pin);
                  };
                  if (sampled_component[ci]) {
                        Z3_lbool feasible = Z3_solver_check(ctx, base);
                        if (feasible == Z3_L_FALSE) return fail_joint(nullptr);
                        if (feasible != Z3_L_TRUE)
                              return fail_joint("the solver returned UNKNOWN before uniform joint rejection sampling");

                        vector<Z3_ast> projection =
                              z3_joint_free_projection_(ctx, base, component);
                        set<Z3_ast> projected(projection.begin(),
                              projection.end());
                        vector<char> bounded(projection.size(), false);
                        vector<uint64_t> minimum(projection.size(), 0);
                        vector<uint64_t> maximum(projection.size(), 0);
                        for (size_t i = 0; i < projection.size(); ++i) {
                              bool has_bounds = false;
                              Z3_lbool bounds = z3_joint_value_bounds_(ctx,
                                    base, projection[i], has_bounds,
                                    minimum[i], maximum[i]);
                              if (bounds == Z3_L_UNDEF)
                                    return fail_joint("could not prove a finite joint sampling bound");
                              if (bounds == Z3_L_FALSE)
                                    return fail_joint(nullptr);
                              bounded[i] = has_bounds;
                        }

                        auto draw_uniform_below = [&](uint64_t bound,
                              uint64_t&value) {
                              if (bound == 0) return false;
                              uint64_t threshold = (uint64_t)(0 - bound)
                                    % bound;
                              for (unsigned draw = 0; draw < 128; ++draw) {
                                    uint64_t bits = ((uint64_t)root_rng.next()
                                          << 32) | root_rng.next();
                                    if (bits >= threshold) {
                                          value = bits % bound;
                                          return true;
                                    }
                              }
                              return false;
                        };
                        bool pinned = false;
                        vector<Z3_ast> candidate;
                        candidate.reserve(component.size());
                        for (unsigned attempt = 0;
                             attempt < LARGE_JOINT_REJECTION_ATTEMPTS;
                             ++attempt) {
                              candidate.clear();
                              for (size_t i = 0; i < projection.size(); ++i) {
                                    Z3_ast var = projection[i];
                                    Z3_sort sort = Z3_get_sort(ctx, var);
                                    if (Z3_get_sort_kind(ctx, sort)
                                        != Z3_BV_SORT)
                                          return fail_joint("a large joint component contains a non-integral variable");
                                    unsigned width = Z3_get_bv_sort_size(ctx,
                                          sort);
                                    Z3_ast value = nullptr;
                                    bool candidate_ok = true;
                                    if (bounded[i]) {
                                          uint64_t span = maximum[i]
                                                - minimum[i] + 1;
                                          uint64_t offset = 0;
                                          if (span == 0)
                                                offset = ((uint64_t)root_rng.next()
                                                      << 32) | root_rng.next();
                                          else if (span > 1
                                                && !draw_uniform_below(span,
                                                      offset))
                                                candidate_ok = false;
                                          uint64_t bits = minimum[i] + offset;
                                          value = Z3_mk_unsigned_int64(ctx,
                                                bits, sort);
                                    } else if (width <= 64) {
                                          uint64_t random =
                                                ((uint64_t)root_rng.next() << 32)
                                                | root_rng.next();
                                          uint64_t bits = width == 64 ? random
                                                : random & ((UINT64_C(1) << width)
                                                      - 1);
                                          value = Z3_mk_unsigned_int64(ctx,
                                                bits, sort);
                                    } else {
                                          vvp_vector4_t draw(width, BIT4_0);
                                          for (unsigned bit = 0; bit < width;
                                               ++bit)
                                                draw.set_bit(bit,
                                                      (root_rng.next() & 1)
                                                      ? BIT4_1 : BIT4_0);
                                          value = z3_vec4_constant_(ctx,
                                                draw, width);
                                    }
                                    if (!candidate_ok) break;
                                    if (!value)
                                          return fail_joint("could not form a full-width uniform joint candidate");
                                    candidate.push_back(Z3_mk_eq(ctx, var,
                                          value));
                              }
                              if (candidate.size() != projection.size())
                                    continue;
                              feasible = projection.empty()
                                    ? Z3_solver_check(ctx, base)
                                    : Z3_solver_check_assumptions(ctx, base,
                                          (unsigned)candidate.size(),
                                          candidate.data());
                              if (feasible == Z3_L_UNDEF)
                                    return fail_joint("the solver returned UNKNOWN during uniform joint rejection sampling");
                              if (feasible == Z3_L_FALSE) continue;

                              Z3_model model = Z3_solver_get_model(ctx, base);
                              Z3_model_inc_ref(ctx, model);
                              vector<Z3_ast> complete(candidate);
                              for (Z3_ast var : component) {
                                    if (projected.count(var)) continue;
                                    Z3_ast value = nullptr;
                                    if (!Z3_model_eval(ctx, model, var, true,
                                          &value) || !value) {
                                          Z3_model_dec_ref(ctx, model);
                                          return fail_joint("a unique joint completion could not be extracted");
                                    }
                                    complete.push_back(Z3_mk_eq(ctx, var,
                                          value));
                              }
                              Z3_model_dec_ref(ctx, model);
                              for (Z3_ast pin : complete) {
                                    Z3_solver_assert(ctx, base, pin);
                                    Z3_optimize_assert(ctx, opt, pin);
                              }
                              pinned = true;
                              break;
                        }
                        if (!pinned) {
                              vector<vector<uint64_t> > exact;
                              const char*reason = nullptr;
                              Z3_lbool enumerated = z3_enumerate_joint_(ctx,
                                    base, component, ENUM_DOMAIN_CAP, exact,
                                    reason);
                              if (enumerated == Z3_L_FALSE)
                                    return fail_joint(nullptr);
                              if (enumerated != Z3_L_TRUE || exact.empty())
                                    return fail_joint(reason ? reason
                                          : "the bounded uniform joint sample and exact fallback both failed");
                              uint64_t index = 0;
                              if (exact.size() > 1
                                    && !draw_uniform_below(exact.size(),
                                          index))
                                    return fail_joint("the RNG could not draw an unbiased exact-fallback tuple index");
                              const auto&chosen = exact[index];
                              for (size_t i = 0; i < component.size(); ++i)
                                    pin_column(i, chosen[i]);
                        }
                        continue;
                  }
                  if (projected_dist_component[ci]) {
                        if (bindings.size() != 1)
                              return fail_joint("a projected distribution component changed after preflight");
                        const JointDistBinding&binding = bindings[0];
                        uint64_t subject = 0;
                        if (!z3_resolve_dist_exact(ctx, base, opt,
                                    *binding.spec,
                                    owner_rng(binding.spec->rng_owner),
                                    subject, false))
                              return fail_joint("a projected distribution could not be sampled exactly");
                        unsigned width = bv_width(ctx, binding.spec->subject);
                        if (width < 64) subject &= (uint64_t(1) << width) - 1;
                        pin_column(binding.subject_column, subject);
                        vector<size_t> columns;
                        vector<Z3_ast> projection;
                        for (size_t column = 0; column < component.size(); ++column)
                              if (column != binding.subject_column) {
                                    columns.push_back(column);
                                    projection.push_back(component[column]);
                              }
                        vector<vector<uint64_t> > values;
                        const char*reason = nullptr;
                        if (z3_enumerate_joint_(ctx, base, projection,
                                    ENUM_DOMAIN_CAP, values, reason)
                              != Z3_L_TRUE || values.empty())
                              return fail_joint(reason ? reason
                                    : "a projected distribution has no residual solution");
                        const auto&chosen = values[values.size() == 1 ? 0
                              : root_rng.uniform_index(values.size())];
                        for (size_t i = 0; i < columns.size(); ++i)
                              pin_column(columns[i], chosen[i]);
                        continue;
                  }
                  if (full_power_component[ci]) {
                        unsigned bits = full_power_bits[ci];
                        uint64_t chosen = 0;
                        if (bits == 64) {
                              chosen = ((uint64_t)root_rng.next() << 32)
                                    | root_rng.next();
                        } else if (bits != 0) {
                              chosen = root_rng.uniform_u64((uint64_t)1 << bits);
                        }
                        pin_column(0, chosen);
                        continue;
                  }
                  if (bindings.size() > 1) {
                        for (unsigned stage = 0; stage <= final_stage; ++stage) {
                              set<Z3_ast> weighted;
                              // Weighted subjects are resolved before ordinary
                              // peers at the same stage. Otherwise a uniform
                              // projection could erase an ordered dist marginal.
                              for (const auto&binding : bindings) {
                                    if (binding.stage != stage) continue;
                                    int active = guard_active(binding);
                                    if (active < 0)
                                          return fail_joint("a joint distribution guard changed after its proved prefix");
                                    if (!active) continue;
                                    weighted.insert(binding.spec->subject);
                                    Z3Builder::DistSpec materialized;
                                    const Z3Builder::DistSpec* resolved_spec =
                                          materialize_dist_for(*binding.spec, materialized);
                                    uint64_t subject = 0;
                                    if (!resolved_spec
                                          || !z3_resolve_dist_exact(ctx, base, opt,
                                          *resolved_spec,
                                          owner_rng(binding.spec->rng_owner),
                                          subject, false))
                                          return fail_joint("a coupled distribution could not be sampled exactly in its staged fiber");
                              }
                              vector<size_t> columns;
                              vector<Z3_ast> projection;
                              for (size_t i = 0; i < component.size(); ++i) {
                                    unsigned due = final_stage;
                                    auto found = stages.find(component[i]);
                                    if (found != stages.end())
                                          due = found->second;
                                    if (due == stage
                                        && !weighted.count(component[i])
                                        && !covered_by_binary_bit_dists(
                                              component[i], stage, bindings)) {
                                          columns.push_back(i);
                                          projection.push_back(component[i]);
                                    }
                              }
                              if (projection.empty()) continue;
                              unsigned projection_bits = 0;
                              bool full_projection = projection.size() == 1;
                              if (full_projection
                                  && !z3_full_power_two_domain_(ctx, base,
                                        projection.front(), projection_bits))
                                    full_projection =
                                          z3_full_power_two_projection_(ctx,
                                                base, projection.front(),
                                                projection_bits);
                              if (full_projection) {
                                    uint64_t chosen = 0;
                                    if (projection_bits == 64)
                                          chosen = ((uint64_t)root_rng.next()
                                                << 32) | root_rng.next();
                                    else if (projection_bits != 0)
                                          chosen = root_rng.uniform_u64(
                                                uint64_t(1) << projection_bits);
                                    pin_column(columns.front(), chosen);
                                    continue;
                              }
                                /* Past the cap, the BDD draws the stage
                                 * exactly uniformly over its projection given
                                 * the earlier pins (18.5.9). */
                              uint64_t projection_count = 0;
                              Z3_lbool counted = z3_bdd_pin_stages_(ctx, base,
                                    opt, vector<vector<Z3_ast> >(1, projection),
                                    nullptr, &projection_count);
                              if (counted == Z3_L_TRUE
                                  && projection_count > ENUM_DOMAIN_CAP) {
                                    if (z3_bdd_pin_stages_(ctx, base, opt,
                                          vector<vector<Z3_ast> >(1, projection),
                                          &root_rng) == Z3_L_TRUE)
                                          continue;
                                    return fail_joint("a coupled stage projection could not be drawn from its BDD");
                              }
                              /* ponytail: under the cap the projection is still
                               * enumerated one Z3 model per solution, about
                               * 0.1-0.45 s per randomize() near 1024. Drawing it
                               * from the BDD above would be faster but would
                               * change existing random streams that Eve compares
                               * against (supervisor ruling 2026-11-12: keep them
                               * stable); revisit only with Eve. */
                              vector<vector<uint64_t> > values;
                              const char*reason = nullptr;
                              if (z3_enumerate_joint_(ctx, base, projection,
                                    ENUM_DOMAIN_CAP, values, reason) != Z3_L_TRUE)
                                    return fail_joint(reason ? reason
                                          : "a coupled stage projection could not be sampled");
                              const auto&chosen = values[values.size() == 1
                                    ? 0 : root_rng.uniform_index(values.size())];
                              for (size_t i = 0; i < columns.size(); ++i)
                                    pin_column(columns[i], chosen[i]);
                        }
                        continue;
                  }
                  // Resolve stages in order. Prefix pins are installed in the
                  // hard solver immediately, so a distribution on a later
                  // subject is sampled from its actual conditional fiber.
                  for (unsigned stage = 0; stage <= final_stage; ++stage) {
                        int active = spec && stage == dist_stage
                              ? guard_active(bindings[0]) : 0;
                        if (active < 0)
                              return fail_joint("a joint distribution guard changed after its proved prefix");
                        if (active) {
                              uint64_t subject = 0;
                              Z3Builder::DistSpec staged_spec;
                              if (!materialize_dist_weights(*spec,
                                          staged_spec)
                                  || !z3_resolve_dist_exact(ctx, base, opt,
                                        staged_spec,
                                        owner_rng(spec->rng_owner), subject,
                                        ordered_components[ci]))
                                    return fail_joint("a joint distribution has an excluded range member or could not be sampled exactly");
                              unsigned width = bv_width(ctx, spec->subject);
                              if (width < 64) subject &= (uint64_t(1) << width) - 1;
                              tuples.erase(remove_if(tuples.begin(), tuples.end(),
                                    [&](const vector<uint64_t>&tuple) {
                                          return tuple[subject_column] != subject;
                                    }), tuples.end());
                              if (tuples.empty())
                                    return fail_joint("the sampled distribution value has no proved joint tuple");
                              pin_column(subject_column, subject);
                        }
                        if (stage == final_stage) break;
                        vector<size_t> columns;
                        for (size_t i = 0; i < component.size(); ++i) {
                              auto found = stages.find(component[i]);
                              if (found != stages.end() && found->second == stage)
                                    columns.push_back(i);
                        }
                        if (columns.empty()) continue;
                        // Count distinct stage assignments, not their number
                        // of later completions. Every projection has a proved
                        // nonempty fiber in the complete component table.
                        set<vector<uint64_t> > projections;
                        for (const auto&tuple : tuples) {
                              vector<uint64_t> projection;
                              for (size_t column : columns) projection.push_back(tuple[column]);
                              projections.insert(std::move(projection));
                        }
                        auto selected = projections.begin();
                        if (projections.size() > 1)
                              advance(selected, root_rng.uniform_index(projections.size()));
                        tuples.erase(remove_if(tuples.begin(), tuples.end(),
                              [&](const vector<uint64_t>&tuple) {
                                    for (size_t i = 0; i < columns.size(); ++i)
                                          if (tuple[columns[i]] != (*selected)[i]) return true;
                                    return false;
                              }), tuples.end());
                        for (size_t i = 0; i < columns.size(); ++i)
                              pin_column(columns[i], (*selected)[i]);
                  }
                  // A distribution/stage sets its marginal; the remaining
                  // complete fiber is uniform. Independent factors multiply.
                  const auto&chosen = tuples[tuples.size() == 1 ? 0 : root_rng.uniform_index(tuples.size())];
                  for (size_t i = 0; i < component.size(); ++i) {
                        Z3_ast value = Z3_mk_unsigned_int64(ctx, chosen[i], Z3_get_sort(ctx, component[i]));
                        Z3_ast pin = Z3_mk_eq(ctx, component[i], value);
                        Z3_solver_assert(ctx, base, pin);
                        Z3_optimize_assert(ctx, opt, pin);
                  }
            }
      }

	// A stage optimizer must start from the current hard base rather than
	// from the global optimizer: the latter may contain objectives belonging
	// to later ranks. Copying the base assertions retains exact/soft pins and
	// adds only fallback groups that have already become due.
      auto make_stage_optimize = [&]() -> Z3_optimize {
	    Z3_optimize stage = Z3_mk_optimize(ctx);
	    Z3_optimize_inc_ref(ctx, stage);
	    Z3_ast_vector assertions = Z3_solver_get_assertions(ctx, base);
	    Z3_ast_vector_inc_ref(ctx, assertions);
	    unsigned count = Z3_ast_vector_size(ctx, assertions);
	    for (unsigned i = 0 ; i < count ; i += 1)
		  Z3_optimize_assert(ctx, stage,
			Z3_ast_vector_get(ctx, assertions, i));
	    Z3_ast_vector_dec_ref(ctx, assertions);
	    for (size_t spec_index : dist_fallback_active)
		  install_dist_fallback(stage, spec_index);
	    return stage;
      };

	// solve...before staged solving (IEEE 1800-2017 18.5.10): rank
	// the ordered scalar properties/selected array elements/container sizes
	// by longest path in the before-graph,
	// then for each non-final rank solve the FULL hard-constraint
	// set with the diversity objective applied to that rank's
	// variables alone, and pin their solved values before the next
	// stage. The final rank (and all unordered variables) solve in
	// the normal combined pass below. Pins come from a complete
	// satisfying model, so they can never make later stages UNSAT. Size
	// targets are cached across the staged and combined passes: every size
	// consumes exactly one object-RNG word regardless of its ordering rank.
      std::map<pair<unsigned,unsigned>,uint64_t> size_random_targets;
      auto size_random_target = [&](unsigned idx,
				    unsigned leaf = 0) -> uint64_t {
	    pair<unsigned,unsigned> key = make_pair(idx, leaf);
	    auto found = size_random_targets.find(key);
	    if (found != size_random_targets.end()) return found->second;
	    uint64_t target = (uint64_t)(property_rng(idx).next() & 0xF);
	    size_random_targets[key] = target;
	    return target;
      };
      if (!exact_joint && !builder.order_pairs.empty()) {
	    std::map<Z3Builder::OrderRef,unsigned> rank;
	    auto order_ref_active = [&](const Z3Builder::OrderRef&ref) -> bool {
		  if (ref.kind == Z3Builder::OrderRef::PACKED_SLICE)
			return rand_scalar_active_(builder, prop_active, ref.idx);
		  if (ref.kind == Z3Builder::OrderRef::MEMBER_ELEM)
			return rand_member_elem_active_(builder, prop_active,
			      ref.idx, ref.elem, ref.subelem);
		  if (ref.kind == Z3Builder::OrderRef::NESTED_ELEM)
			return rand_nested_elem_active_(builder, prop_active,
			      ref.idx, ref.elem, ref.subelem);
		  if (ref.kind == Z3Builder::OrderRef::ELEM)
			return rand_elem_active_(builder, prop_active,
					 ref.idx, ref.elem);
		  if (ref.kind == Z3Builder::OrderRef::MEMBER)
			return rand_member_active_(builder, prop_active,
					   ref.idx, ref.elem);
		  return ref.kind == Z3Builder::OrderRef::SIZE
			? rand_size_active_(builder, prop_active,
					    ref.idx, ref.elem)
			: rand_active_(builder, prop_active, ref.idx);
	    };
	    for (const auto& pr : builder.order_pairs) {
		  rank[pr.first];
		  rank[pr.second];
	    }
	    bool changed = true;
	    size_t iter = 0;
	    const size_t iter_cap = rank.size() + 1;
	    while (changed && iter <= iter_cap) {
		  changed = false;
		  iter += 1;
		  for (const auto& pr : builder.order_pairs) {
			unsigned want = rank[pr.first] + 1;
			if (rank[pr.second] < want) {
			      rank[pr.second] = want;
			      changed = true;
			}
		  }
	    }
	    if (changed) {
		  return fail_joint("cyclic solve-before ordering");
	    } else {
		  unsigned max_rank = 0;
		  for (const auto& rv : rank)
			if (rv.second > max_rank) max_rank = rv.second;
		  auto dist_effective_rank = [&](const Z3Builder::DistSpec&spec)
			-> unsigned {
			unsigned effective = 0;
			bool saw_active = false;
			for (const auto&ref : spec.refs) {
			      if (!var_ref_active(ref)) continue;
			      saw_active = true;
			      Z3Builder::OrderRef ordered;
			      ordered.idx = ref.idx;
			      ordered.elem = ref.leaf;
			      ordered.subelem = ref.subleaf;
			      if (ref.kind == Z3Builder::VarRef::ELEM)
				    ordered.kind = Z3Builder::OrderRef::ELEM;
			      else if (ref.kind == Z3Builder::VarRef::NESTED_ELEM)
				    ordered.kind = Z3Builder::OrderRef::NESTED_ELEM;
			      else if (ref.kind == Z3Builder::VarRef::MEMBER_ELEM)
				    ordered.kind = Z3Builder::OrderRef::MEMBER_ELEM;
		      else if (ref.kind == Z3Builder::VarRef::MEMBER)
			    ordered.kind = Z3Builder::OrderRef::MEMBER;
			      else if (ref.kind == Z3Builder::VarRef::SIZE)
				    ordered.kind = Z3Builder::OrderRef::SIZE;
			      else if (ref.kind == Z3Builder::VarRef::PACKED_SLICE)
				    ordered.kind = Z3Builder::OrderRef::PACKED_SLICE;
			      else
				    ordered.kind = Z3Builder::OrderRef::PROP;
			      auto found = rank.find(ordered);
			      if (found == rank.end()) return max_rank;
			      if (found->second > effective)
				    effective = found->second;
			}
			return saw_active ? effective : max_rank;
		  };
		  for (unsigned r = 0 ; r < max_rank ; r += 1) {
			for (size_t spec_index = 0;
			     spec_index < builder.dist_specs.size(); ++spec_index)
			      if (dist_effective_rank(
				    builder.dist_specs[spec_index]) == r)
				    if (!resolve_dist(spec_index))
					  return fail_joint(nullptr);
			Z3_optimize stage_opt = make_stage_optimize();
			for (const auto&ranked : rank) {
			      if (ranked.second != r) continue;
			      const Z3Builder::OrderRef&ref = ranked.first;
			      if (!order_ref_active(ref))
				    continue;
			      Z3_ast var = nullptr;
			      unsigned width = 0;
			      uint64_t rand_bits = 0;
			      if (ref.kind == Z3Builder::OrderRef::ELEM) {
				    for (auto&ev : builder.elem_vars)
					  if (!ev.nested && ev.idx == ref.idx
					      && ev.elem == ref.elem) {
						var = ev.var;
						width = ev.width;
						break;
					  }
				    rand_bits = cobj_elem_bits(builder.object(ref.idx), builder.local_index(ref.idx),
						     ref.elem);
				  } else if (ref.kind == Z3Builder::OrderRef::NESTED_ELEM) {
				    for (auto&ev : builder.elem_vars)
					  if (ev.nested && ev.idx == ref.idx
					      && ev.leaf == ref.elem
					      && ev.elem == ref.subelem) {
						var = ev.var;
						width = ev.width;
						break;
					  }
				    rand_bits = cobj_elem_bits(builder.object(ref.idx),
					  builder.local_index(ref.idx), ref.subelem, ref.elem);
				  } else if (ref.kind == Z3Builder::OrderRef::MEMBER_ELEM) {
				    for (auto&av : builder.member_elem_vars)
					  if (av.outer == ref.idx && av.member == ref.elem
					      && av.elem == ref.subelem) {
						var = av.var;
						width = av.width;
						break;
					  }
				    rand_bits = cobj_member_elem_bits(builder.object(ref.idx),
					  builder.local_index(ref.idx), ref.elem,
					  ref.subelem);
			      } else if (ref.kind == Z3Builder::OrderRef::MEMBER) {
				    for (auto&mv : builder.member_vars)
					  if (mv.outer == ref.idx
					      && mv.member == ref.elem) {
						var = mv.var;
						width = mv.width;
						break;
					  }
				    rand_bits = cobj_member_bits(builder.object(ref.idx), builder.local_index(ref.idx),
							       ref.elem);
			      } else if (ref.kind == Z3Builder::OrderRef::PROP) {
				    for (auto&pv : builder.prop_vars)
					  if (pv.idx == ref.idx) {
						var = pv.var;
							width = pv.width;
							break;
						  }
				      } else if (ref.kind == Z3Builder::OrderRef::PACKED_SLICE) {
			    for (auto&pv : builder.prop_vars)
				  if (pv.idx == ref.idx) {
						var = Z3_mk_extract(ctx,
						      ref.elem + ref.subelem - 1,
						      ref.elem, pv.var);
						width = ref.subelem;
						break;
					  }
			    if (!cobj_prop_slice_bits_(builder.object(ref.idx),
				  builder.local_index(ref.idx), ref.elem,
				  ref.subelem, rand_bits)) {
				  Z3_optimize_dec_ref(ctx, stage_opt);
				  return fail_joint(
					"packed solve-before slice is outside its property");
			    }
		      } else {
			    for (auto&sv : builder.size_vars)
					  if (sv.idx == ref.idx
					      && sv.leaf == ref.elem) {
						var = sv.var;
						width = 32;
						break;
					  }
			    rand_bits = size_random_target(ref.idx, ref.elem);
			      }
		      if (!var || width == 0) continue;
		      bool real_ordered = ref.kind == Z3Builder::OrderRef::PROP
			    && any_of(builder.prop_vars.begin(), builder.prop_vars.end(),
				  [&](const Z3Builder::PropVar&pv) {
					return pv.idx == ref.idx && pv.is_real;
				  });
		      if (real_ordered) {
			    if (dist_resolved_vars.count(var)) continue;
			    uint64_t bits = 0;
			    auto product = builder.real_product_bounds.find(var);
			    if (product != builder.real_product_bounds.end()) {
				  z3_real_product_sample_status status =
					z3_sample_real_product_(ctx, base, var,
						product->second, property_rng(ref.idx), bits);
				  if (status != Z3_REAL_PRODUCT_SAMPLE_OK) {
					Z3_optimize_dec_ref(ctx, stage_opt);
					if (status == Z3_REAL_PRODUCT_SAMPLE_EMPTY)
					      return fail_joint(
						"no feasible binary64 value satisfies the finite real product solve-before interval");
					if (status == Z3_REAL_PRODUCT_SAMPLE_UNKNOWN)
					      return fail_joint(
						"the solver returned UNKNOWN while sampling the real product interval in solve-before");
					return fail_joint(
					      "the real product interval projects outside the supported subset in solve-before");
				  }
			    } else {
				  auto bounds = builder.real_bounds.find(var);
				  if (bounds == builder.real_bounds.end()
				      || !z3_sample_real_candidate_(ctx, base, var,
					    bounds->second, property_rng(ref.idx), bits,
					    builder.type(ref.idx)->property_is_shortreal(
						  builder.local_index(ref.idx)))) {
					Z3_optimize_dec_ref(ctx, stage_opt);
					return fail_joint(
					      "no feasible binary64 value satisfies the finite real solve-before interval");
				  }
			    }
			    Z3_ast value = Z3_mk_unsigned_int64(
				  ctx, bits, Z3_get_sort(ctx, var));
			    Z3_ast eq = Z3_mk_eq(ctx, var, value);
			    Z3_optimize_assert(ctx, opt, eq);
			    Z3_optimize_assert(ctx, stage_opt, eq);
			    Z3_solver_assert(ctx, base, eq);
				    sampled_real_vars.insert(var);
				    continue;
			      }
			      if (ref.kind == Z3Builder::OrderRef::PROP)
				    rand_bits = cobj_prop_bits(builder.object(ref.idx),
							       builder.local_index(ref.idx));
			      Z3_sort sort = Z3_mk_bv_sort(ctx, width);
			      Z3_ast rv = Z3_mk_unsigned_int64(ctx, rand_bits, sort);
			      Z3_optimize_minimize(ctx, stage_opt,
				    Z3_mk_bvxor(ctx, var, rv));
			}
			Z3_lbool st = Z3_optimize_check(ctx, stage_opt, 0, nullptr);
			if (st != Z3_L_TRUE) {
			      Z3_optimize_dec_ref(ctx, stage_opt);
			      break;
			}
			Z3_model stage_model = Z3_optimize_get_model(ctx, stage_opt);
			Z3_model_inc_ref(ctx, stage_model);
			std::vector<std::pair<Z3_ast,uint64_t> > pins;
			for (const auto&ranked : rank) {
			      if (ranked.second != r) continue;
			      const Z3Builder::OrderRef&ref = ranked.first;
			      if (!order_ref_active(ref))
				    continue;
			      Z3_ast var = nullptr;
			      if (ref.kind == Z3Builder::OrderRef::ELEM) {
				    for (auto&ev : builder.elem_vars)
					  if (!ev.nested && ev.idx == ref.idx
					      && ev.elem == ref.elem) {
						var = ev.var;
						break;
					  }
			      } else if (ref.kind == Z3Builder::OrderRef::NESTED_ELEM) {
				    for (auto&ev : builder.elem_vars)
					  if (ev.nested && ev.idx == ref.idx
					      && ev.leaf == ref.elem
					      && ev.elem == ref.subelem) {
						var = ev.var;
						break;
					  }
			      } else if (ref.kind == Z3Builder::OrderRef::MEMBER_ELEM) {
				    for (auto&av : builder.member_elem_vars)
					  if (av.outer == ref.idx && av.member == ref.elem
					      && av.elem == ref.subelem) {
						var = av.var;
						break;
					  }
			      } else if (ref.kind == Z3Builder::OrderRef::MEMBER) {
				    for (auto&mv : builder.member_vars)
					  if (mv.outer == ref.idx
					      && mv.member == ref.elem) {
						var = mv.var;
						break;
					  }
			      } else if (ref.kind == Z3Builder::OrderRef::PROP) {
				    for (auto&pv : builder.prop_vars)
					  if (pv.idx == ref.idx) {
						var = pv.var;
						break;
					  }
			      } else if (ref.kind == Z3Builder::OrderRef::PACKED_SLICE) {
				    for (auto&pv : builder.prop_vars)
					  if (pv.idx == ref.idx) {
						var = Z3_mk_extract(ctx,
						      ref.elem + ref.subelem - 1,
						      ref.elem, pv.var);
						break;
					  }
			      } else {
				    for (auto&sv : builder.size_vars)
					  if (sv.idx == ref.idx
					      && sv.leaf == ref.elem) {
						var = sv.var;
						break;
					  }
			      }
			      if (!var) continue;
			      Z3_ast interp = nullptr;
			      uint64_t bits = 0;
			      if (Z3_model_eval(ctx, stage_model, var, 1,
						&interp)
				  && interp
				  && Z3_get_numeral_uint64(ctx, interp, &bits))
				    pins.push_back(std::make_pair(var, bits));
			}
			Z3_model_dec_ref(ctx, stage_model);
			Z3_optimize_dec_ref(ctx, stage_opt);
			for (const auto& pin : pins) {
			      Z3_sort sort = Z3_get_sort(ctx, pin.first);
			      Z3_ast cv = Z3_mk_unsigned_int64(ctx, pin.second,
							       sort);
			      Z3_ast eq = Z3_mk_eq(ctx, pin.first, cv);
			      Z3_optimize_assert(ctx, opt, eq);
			      Z3_solver_assert(ctx, base, eq);
			}
		  }
	    }
      }

      // Resolve the final solve...before bucket (the highest listed rank
      // plus every unlisted subject), or every dist when no ordering
      // directive exists. Earlier buckets were resolved immediately before
      // their stage above, so neither their exact choice nor their fallback
      // could be biased by a future-ranked objective.
      for (size_t spec_index = 0;
	   spec_index < builder.dist_specs.size(); ++spec_index)
	    if (!resolve_dist(spec_index))
		  return fail_joint(nullptr);

      // RANDOM-DIST fix #1 (also serves #4, randc): for every remaining
      // rand scalar property, enumerate its actual feasible set (subject
      // to everything asserted on `base` so far, including the dist pins
      // above) when that set is cheap to enumerate, and choose an index
      // into it uniformly at random -- exact, regardless of how lopsided
      // or gap-ridden the feasible set is. A `randc` property draws from
      // its cyclic history over that SAME feasible set instead of a flat
      // random pick, restoring cycle-completeness for a constrained randc
      // (18.4.2) as long as the feasible set is enumerable; the property
      // may have been pre-filled by a cyclic pick over its FULL (pre-
      // constraint) domain in the vthread.cc fill loop, so any such mark
      // that turns out not to be the value actually emitted is retracted.
      //
      // Only when the property's own declared width makes enumeration too
      // expensive (ENUM_DOMAIN_CAP) does this fall back to the old
      // minimize(bvxor(prop, rand)) objective -- an approximation whose
      // bias is undocumented in the general case, but which this project
      // preserves rather than block on solving #P-hard exact sampling for
      // an arbitrary multi-variable constraint. A `randc` property that
      // falls back this way gets a loud one-time warning: its cycle-
      // completeness is not maintained.
	// Eligibility for the fast interval-based enumeration above: `pv`
	// must be the ONLY free variable anywhere in the hard-constraint
	// set built so far (see z3_enumerate_domain_single_var_fast_'s
	// comment for why). True exactly when there is exactly one rand
	// scalar property in play and no array elements/sizes at all --
	// the common shape (`rand bit[N:0] x; constraint { x inside {...}
	// }`) that dominates the performance-sensitive cases.
      sample_scalars(false);
      if (randc_sampling_failed)
	    return fail_joint(randc_sampling_error);
      if (real_sampling_failed)
	    return fail_joint(real_sampling_error);
      if (wide_scalar_sampling_failed)
	    return fail_joint("isolated wide scalar exact sampling exceeded its bounded solver work");
      for (auto& mv : builder.member_vars) {
	    if (!rand_member_active_(builder, prop_active,
				     mv.outer, mv.member))
		  continue;
	    if (dist_resolved_vars.count(mv.var)) continue;
	    bool fallback_managed = dist_fallback_vars.count(mv.var)
		  || fallback_ref(Z3Builder::VarRef::MEMBER, mv.outer,
				  mv.member);
	    vvp_cobject*owner = cobj_struct_prop(builder.object(mv.outer), builder.local_index(mv.outer));
	    const class_type*member_defn = owner ? owner->get_defn() : nullptr;
	    if (!owner || !member_defn) continue;

	    vector<uint64_t> feasible;
	    bool enumerated = false;
	    if (!fallback_managed && single_var_fast_ok)
		  enumerated = z3_enumerate_domain_single_var_fast_(
			ctx, base, mv.var, mv.width, feasible);
	    if (!fallback_managed && !enumerated)
		  enumerated = z3_enumerate_domain(ctx, base, mv.var,
					   mv.width, feasible);
	    if (!fallback_managed && !enumerated
		&& !z3_isolated_count_exceeds_(ctx, base, mv.var, mv.width,
					       SPARSE_DOMAIN_CAP))
		  enumerated = z3_enumerate_sparse_wide_domain_(
			ctx, base, mv.var, mv.width, feasible);
	    if (enumerated) {
		  uint64_t chosen;
		  if (member_defn->property_is_randc(mv.member)) {
			uint64_t prefill = cobj_member_bits(builder.object(mv.outer), builder.local_index(mv.outer),
						      mv.member);
			vector<uint64_t> available;
			for (uint64_t cand : feasible)
			      if (!owner->randc_seen(mv.member, cand))
				    available.push_back(cand);
			const vector<uint64_t>&pool = available.empty()
			      ? feasible : available;
			chosen = pool[property_rng(mv.outer).uniform_index(pool.size())];
			if (chosen != prefill)
			      owner->randc_unmark(mv.member, prefill);
			owner->randc_mark_feasible(mv.member, chosen, feasible);
		  } else {
			chosen = feasible[property_rng(mv.outer).uniform_index(feasible.size())];
		  }
		  Z3_sort sort = Z3_mk_bv_sort(ctx, mv.width);
		  Z3_ast cv = Z3_mk_unsigned_int64(ctx, chosen, sort);
		  Z3_ast eq = Z3_mk_eq(ctx, mv.var, cv);
		  Z3_optimize_assert(ctx, opt, eq);
		  Z3_solver_assert(ctx, base, eq);
		  continue;
	    }

	    if (!fallback_managed && member_defn->property_is_randc(mv.member)
		&& Z3_solver_check(ctx, base) == Z3_L_TRUE) {
		  static bool warned_member_randc_wide = false;
		  if (!warned_member_randc_wide) {
			fprintf(stderr, "Warning: unpacked-struct randc member "
				"has a constrained domain too large to enumerate "
				"exactly (width %u); cycle-completeness is not "
				"guaranteed (further similar warnings "
				"suppressed).\n", mv.width);
			warned_member_randc_wide = true;
		  }
	    }
	    uint64_t rand_bits = cobj_member_bits(builder.object(mv.outer), builder.local_index(mv.outer), mv.member);
	    vvp_vector4_t prefill;
	    if (mv.width > 64)
		  if (vvp_cobject*owner = cobj_struct_prop(builder.object(mv.outer),
					     builder.local_index(mv.outer)))
			owner->get_vec4(mv.member, prefill);
	    z3_minimize_diversity_(ctx, opt, mv.var, mv.width, rand_bits, prefill);
      }
      sample_member_elements(false);
      for (auto& sv : builder.size_vars) {
	    if (!rand_size_active_(builder, prop_active, sv.idx, sv.leaf)) continue;
	      // Prefer small varied sizes when the constraints leave slack.
	      // R3 (IEEE 1800-2017 18.13.1): draw from the OBJECT's own
	      // generator (always seeded, see of_NEW_COBJ), not libc rand(),
	      // so a dynamic-array rand property's size diversity is part of
	      // the same hierarchical, stable sequence as its other rand
	      // properties.
	    Z3_sort sort = Z3_mk_bv_sort(ctx, 32);
	    Z3_ast rv = Z3_mk_unsigned_int64(ctx,
		  size_random_target(sv.idx, sv.leaf), sort);
	    Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx, sv.var, rv));
      }

      sample_elements(false);

      if (z3_solve_trace(defn)) {
	    fprintf(stderr,
		    "trace z3-solve: check class=%s vars=%zu soft=%zu dist=%zu\n",
		    defn ? defn->class_name().c_str() : "<scope>",
		    builder.prop_vars.size() + builder.member_vars.size(),
		    builder.pending_soft.size(),
		    builder.dist_specs.size());
	    fflush(stderr);
      }
      Z3_lbool result = Z3_optimize_check(ctx, opt, 0, nullptr);
      if (z3_solve_trace(defn)) {
	    fprintf(stderr, "trace z3-solve: end class=%s result=%d\n",
		    defn ? defn->class_name().c_str() : "<scope>",
		    (int)result);
	    fflush(stderr);
      }
      if (result != Z3_L_TRUE) {
	    if (result == Z3_L_FALSE && state_check_scope) {
		  Z3_solver_pop(ctx, base, 1);
		  Z3_solver_assert(ctx, base, any_state_error);
		  if (Z3_solver_check(ctx, base) == Z3_L_TRUE) {
			Z3_model error_model = Z3_solver_get_model(ctx, base);
			Z3_model_inc_ref(ctx, error_model);
			for (const auto&check : builder.state_checks) {
			      Z3_ast value = nullptr;
			      if (!Z3_model_eval(ctx, error_model, check.error, 1,
			                         &value) || !value
			          || Z3_get_bool_value(ctx, Z3_simplify(ctx, value))
			                         != Z3_L_TRUE) continue;
		      fprintf(stderr, "ERROR: constraint state read: %s.\n",
			              check.message.c_str());
			      break;
			}
			Z3_model_dec_ref(ctx, error_model);
		  }
	    }

	    Z3_optimize_dec_ref(ctx, opt);
	    if (result == Z3_L_FALSE)
		  return Z3PASS_FAILED;
	      // UNKNOWN cannot establish a legal solution. The caller treats
	      // it exactly like solve failure and rolls back both values and
	      // the enclosing randc history transaction.
	    static bool warned_undef = false;
	    if (!warned_undef) {
		  fprintf(stderr, "Warning: constraint solver returned "
			  "UNKNOWN; randomize fails and restores prior "
			  "random values (further similar warnings "
			  "suppressed).\n");
		  warned_undef = true;
	    }
	    return Z3PASS_FAILED;
      }

      Z3_model model = Z3_optimize_get_model(ctx, opt);
      Z3_model_inc_ref(ctx, model);

      for (const auto&check : builder.state_checks) {
            Z3_ast value = nullptr;
            Z3_lbool failed = Z3_L_UNDEF;
            if (Z3_model_eval(ctx, model, check.error, 1, &value) && value)
                  failed = Z3_get_bool_value(ctx, Z3_simplify(ctx, value));
            if (failed == Z3_L_FALSE) continue;
            fprintf(stderr, "ERROR: constraint state read: %s.\n",
                    failed == Z3_L_TRUE ? check.message.c_str()
                                        : "could not evaluate guarded state read");
            Z3_model_dec_ref(ctx, model);

            Z3_optimize_dec_ref(ctx, opt);
            return Z3PASS_FAILED;
      }

      // Keep selected class handles and their retained callbacks intact.
      // Arrays of class handles use the typed resize/write-back path below;
      // unsupported handle collection shapes still cannot resize in a graph.
      if (graph)
            for (const auto&sv : builder.size_vars) {
                  const string&type = builder.type(sv.idx)->property_base_type(builder.local_index(sv.idx));
                  random_container_desc_t desc =
		 random_container_desc_(sv.container_type);
                  bool class_handle_collection =
		(type == "Do" && sv.container_type == "Do")
		|| (type == "Qo" && desc.is_queue
		    && desc.elem_type == "Do");
                  class_handle_collection = class_handle_collection
		&& sv.leaf == 0;
                  if ((!class_handle_collection
                       && ((type != "Do" && type != "Qo")
                           || sv.container_type == "D"
                           || (sv.leaf > 0 && builder.type(sv.idx)->property_is_dyn2(
				builder.local_index(sv.idx)))))
                      || !rand_size_active_(builder, prop_active,
					   sv.idx, sv.leaf)) continue;
                  uint64_t count = 0;
                  if (!class_handle_collection
                      && (!z3_eval_uint64(ctx, model, sv.var, count)
                          || count != cobj_darray_size(builder.object(sv.idx),
					      builder.local_index(sv.idx), sv.leaf))) {
                        fprintf(stderr, "ERROR: resizing a random class-handle collection during a global solve is not yet supported.\n");
                        Z3_model_dec_ref(ctx, model);

                        Z3_optimize_dec_ref(ctx, opt);
                        return Z3PASS_FAILED;
                  }
            }

	// Evaluate every active struct leaf before mutating any of them. A model
	// that cannot produce one requested scalar is not a successful partial
	// write-back; return failure and let the enclosing graph transaction
	// restore all pre-filled values and histories together.
      struct member_write_t {
	    unsigned outer;
	    unsigned member;
	    unsigned width;
	    vvp_vector4_t value;
      };
      vector<member_write_t> member_writes;
      for (auto& mv : builder.member_vars) {
            if (defer_joint) continue;
	    if (!rand_member_active_(builder, prop_active,
				     mv.outer, mv.member))
		  continue;
	    vvp_vector4_t value;
	    if (!z3_eval_vec4_(ctx, model, mv.var, value)) {
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    member_write_t write = {mv.outer, mv.member, mv.width, value};
	    member_writes.push_back(write);
      }
      struct member_elem_write_t {
	    unsigned outer, member, elem, width;
	    vvp_vector4_t value;
      };
      vector<member_elem_write_t> member_elem_writes;
      for (auto&av : builder.member_elem_vars) {
	    if (defer_joint || !rand_member_elem_active_(builder, prop_active,
						  av.outer, av.member, av.elem))
		  continue;
	    vvp_vector4_t value;
	    if (!z3_eval_vec4_(ctx, model, av.var, value)) {
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    member_elem_writes.push_back(
		  {av.outer, av.member, av.elem, av.width, value});
      }

      for (auto& pv : builder.prop_vars) {
            if (defer_joint) continue;
	    if (!rand_scalar_active_(builder, prop_active, pv.idx)) continue;
	    if (pv.is_real) {
		  uint64_t bits = 0;
		  if (!z3_eval_uint64(ctx, model, pv.var, bits)) {
			Z3_model_dec_ref(ctx, model);

			Z3_optimize_dec_ref(ctx, opt);
			return Z3PASS_FAILED;
		  }
		  builder.object(pv.idx)->set_real(builder.local_index(pv.idx),
						   z3_bits_real_(bits));
		  continue;
	    }
	    vvp_vector4_t value;
	    if (!z3_eval_vec4_(ctx, model, pv.var, value)) {
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    if (!cobj_set_prop_vec4_(builder.object(pv.idx),
	                             builder.local_index(pv.idx), value)) {
		  fprintf(stderr, "ERROR: constraint model width %u does not match "
			  "property width.\n", value.size());
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    if (z3_dyndbg())
		  fprintf(stderr, "[z3dyn] prop  prop=%u width=%u\n",
			  pv.idx, pv.width);
      }
      for (const member_write_t&write : member_writes) {
	    vvp_cobject*owner = cobj_struct_prop(builder.object(write.outer),
				  builder.local_index(write.outer));
	    if (owner && !cobj_set_prop_vec4_(owner, write.member, write.value)) {
		  fprintf(stderr, "ERROR: constraint model width %u does not match "
			  "struct member width.\n", write.value.size());
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    if (z3_dyndbg())
		  fprintf(stderr, "[z3dyn] member outer=%u member=%u "
			  "width=%u\n", write.outer, write.member, write.width);
      }
      for (const member_elem_write_t&write : member_elem_writes) {
	    if (vvp_cobject*owner = cobj_struct_prop(builder.object(write.outer),
				  builder.local_index(write.outer)))
		  cobj_set_elem_vec4_(owner, write.member, write.elem, write.value);
	    if (z3_dyndbg())
		  fprintf(stderr, "[z3dyn] member-element outer=%u member=%u "
			  "elem=%u width=%u\n", write.outer,
			  write.member, write.elem, write.width);
      }

	// Apply solved dynamic-array/queue sizes: create (or replace) the
	// property's correctly typed container with the solved element count
	// and fill integral elements with random bits. Element constraints,
	// when present, overwrite specific entries below.
      auto choose_container_randc = [](z3_rng_stream_t&rng, const std::vector<bool>*history,
	    unsigned width) -> uint64_t {
	    uint64_t period = (uint64_t)1 << width;
	    bool complete = history && history->size() == period;
	    if (complete)
		  for (size_t idx = 0 ; idx < history->size() ; idx += 1)
			if (!(*history)[idx]) { complete = false; break; }
	    if (!history || history->size() != period || complete)
		  return (uint64_t)rng.uniform_index((size_t)period);

	    size_t available = 0;
	    for (size_t idx = 0 ; idx < history->size() ; idx += 1)
		  if (!(*history)[idx]) available += 1;
	    if (available == 0)
		  return (uint64_t)rng.uniform_index((size_t)period);
	    size_t target = rng.uniform_index(available);
	    for (size_t idx = 0 ; idx < history->size() ; idx += 1) {
		  if ((*history)[idx]) continue;
		  if (target-- == 0) return (uint64_t)idx;
	    }
	    return 0;
      };

      for (auto& sv : builder.size_vars) {
	    if (!rand_size_active_(builder, prop_active, sv.idx, sv.leaf)) continue;
	    uint64_t new_size = 0;
            if (graph) {
                  const string&type = builder.type(sv.idx)->property_base_type(builder.local_index(sv.idx));
                  random_container_desc_t desc =
		 random_container_desc_(sv.container_type);
                  bool class_handle_collection =
		(type == "Do" && sv.container_type == "Do")
		|| (type == "Qo" && desc.is_queue
		    && desc.elem_type == "Do");
                  class_handle_collection = class_handle_collection
		&& sv.leaf == 0;
                  if (!class_handle_collection
                      && (type == "Do" || type == "Qo")
                      && sv.container_type != "D"
                      && !(sv.leaf > 0 && builder.type(sv.idx)->property_is_dyn2(
				builder.local_index(sv.idx)))) continue;
            }
	    if (!z3_eval_uint64(ctx, model, sv.var, new_size))
		  continue;
	    uint64_t cap = random_container_size_cap_(sv.container_type);
	    if (new_size > cap) new_size = cap;

	    random_container_desc_t desc =
		  random_container_desc_(sv.container_type);
	    const class_type*size_type = builder.type(sv.idx);
	    unsigned size_local = builder.local_index(sv.idx);
	    const string size_base = size_type
		  && size_local < size_type->property_count()
		  ? size_type->property_base_type(size_local) : string();
	    bool real_container = z3_real_container_type_(size_base);
	    bool shortreal_container = real_container
		  && ((size_base.size() >= 2 && size_base[1] == 'f')
		      || (size_type && size_type->property_is_shortreal(size_local)));
	    vvp_object_t old_obj;
	    get_leaf_object_(builder.object(sv.idx), builder.local_index(sv.idx),
				  sv.leaf, old_obj);
	    vvp_darray*old_array = old_obj.peek<vvp_darray>();
	    bool fixed_queue = !builder.type(sv.idx)->property_dimensions(
			builder.local_index(sv.idx)).empty()
		  || (sv.leaf > 0 && builder.type(sv.idx)->property_is_dyn2(
			builder.local_index(sv.idx)));
	    auto element_active = [&](unsigned adr) {
		  if (!fixed_queue)
			return rand_elem_active_(builder, prop_active, sv.idx, adr);
		  return rand_nested_elem_active_(builder, prop_active,
						     sv.idx, sv.leaf, adr);
	    };
	    vvp_darray*da = real_container
		  ? (desc.is_queue
		     ? static_cast<vvp_darray*>(new vvp_queue_real(shortreal_container))
		     : static_cast<vvp_darray*>(new vvp_darray_real(
			   (size_t)new_size, shortreal_container)))
		  : desc.elem_type == "Do"
		  ? (desc.is_queue
		     ? static_cast<vvp_darray*>(new vvp_queue_object)
		     : static_cast<vvp_darray*>(new vvp_darray_object((size_t)new_size)))
		  : desc.elem_type == "D"
		  ? static_cast<vvp_darray*>(new vvp_darray_object((size_t)new_size))
		  : make_random_container_(desc, (size_t)new_size);
	    bool is_randc = builder.type(sv.idx)->property_is_randc(builder.local_index(sv.idx));
	    // New enum elements take a declared literal (IEEE 18.4); modeled
	    // elements are re-solved under the same domain below.
	    const vector<vvp_vector4_t>&enum_domain =
		  builder.type(sv.idx)->property_enum_values(builder.local_index(sv.idx));
	    if (real_container) {
		  auto random_real = [&]() -> double {
			z3_rng_stream_t&rng = property_rng(sv.idx);
			if (shortreal_container)
			      return (double)((int32_t)rng.next()) * 0.25;
			uint64_t raw = ((uint64_t)rng.next() << 32) | rng.next();
			uint64_t bits = (raw & UINT64_C(0x8000000000000000))
			      | ((uint64_t)((raw >> 52) % 2046 + 1) << 52)
			      | (raw & UINT64_C(0x000fffffffffffff));
			double value = 0.0;
			memcpy(&value, &bits, sizeof value);
			return value;
		  };
		  for (uint64_t adr = 0 ; adr < new_size ; adr += 1) {
			double nv = 0.0;
			bool active = element_active((unsigned)adr);
			if (old_array && adr < old_array->get_size() && !active)
			      old_array->get_word((unsigned)adr, nv);
			else
			      nv = random_real();
			if (desc.is_queue) {
			      vvp_queue_real*queue = dynamic_cast<vvp_queue_real*>(da);
			      if (queue)
				    queue->set_word_max((unsigned)adr, nv,
						       desc.max_size);
			} else if (vvp_darray_real*array =
				     dynamic_cast<vvp_darray_real*>(da)) {
			      array->set_word((unsigned)adr, nv);
			}
		  }
	    } else if (desc.is_queue) {
		  vvp_queue*queue = dynamic_cast<vvp_queue*>(da);
		  const uint64_t queue_max = desc.max_size;
		  if (desc.elem_type == "Do") {
			for (uint64_t adr = 0 ; queue && adr < new_size ; adr += 1) {
			      vvp_object_t handle;
			      if (old_array && adr < old_array->get_size())
				    old_array->get_word((unsigned)adr, handle);
			      queue->set_word_max((unsigned)adr, handle, queue_max);
			}
		  } else
		  for (uint64_t adr = 0 ; queue && adr < new_size ; adr += 1) {
			vvp_vector4_t nv(desc.elem_width, BIT4_0);
			bool active = element_active((unsigned)adr);
			if (old_array && adr < old_array->get_size() && !active)
			      old_array->get_word((unsigned)adr, nv);
			else if (!is_randc && !enum_domain.empty())
			      nv = enum_domain[enum_domain.size() <= UINT32_MAX
				    ? property_rng(sv.idx).uniform_index(enum_domain.size())
				    : (size_t)property_rng(sv.idx).uniform_u64(
					  enum_domain.size())];
			else if (is_randc && desc.elem_width > 0
				 && desc.elem_width <= 20) {
			      const std::vector<bool>*history = old_array
				    && adr < old_array->get_size()
				    ? static_cast<const vvp_darray*>(old_array)
					  ->randc_history((size_t)adr) : 0;
			      uint64_t bits = choose_container_randc(property_rng(sv.idx), history,
							       desc.elem_width);
			      for (unsigned b = 0 ; b < desc.elem_width ; b += 1)
				    nv.set_bit(b, (bits >> b) & 1
						   ? BIT4_1 : BIT4_0);
			} else
			      for (unsigned b = 0 ; b < desc.elem_width ; b += 1)
				    nv.set_bit(b, (property_rng(sv.idx).next() & 1)
						  ? BIT4_1 : BIT4_0);
			queue->set_word_max((unsigned)adr, nv, queue_max);
		  }
	    } else if (desc.elem_type == "Do") {
		  // Retained class handles keep their identity. New handles are null;
		  // randomization does not construct class objects (IEEE 1800 18.4).
		  for (uint64_t adr = 0; old_array && adr < new_size
		       && adr < old_array->get_size(); ++adr) {
		    vvp_object_t handle;
		    old_array->get_word((unsigned)adr, handle);
		    da->set_word((unsigned)adr, handle);
		  }
	    } else if (desc.elem_type == "D") {
		  // Retained inner arrays are values; new inner arrays start empty.
		  for (uint64_t adr = 0; old_array && adr < new_size
		       && adr < old_array->get_size(); ++adr) {
		    vvp_object_t inner;
		    old_array->get_word((unsigned)adr, inner);
		    da->set_word((unsigned)adr, inner.value_copy_element());
		  }
	    } else {
		  for (uint64_t adr = 0 ; adr < new_size ; adr += 1) {
			vvp_vector4_t word;
			da->get_word((unsigned)adr, word);
			unsigned wid = word.size();
			if (wid == 0) wid = 32;
			vvp_vector4_t nv(wid, BIT4_0);
			bool active = element_active((unsigned)adr);
			if (old_array && adr < old_array->get_size() && !active)
			      old_array->get_word((unsigned)adr, nv);
			else if (!is_randc && !enum_domain.empty())
			      nv = enum_domain[enum_domain.size() <= UINT32_MAX
				    ? property_rng(sv.idx).uniform_index(enum_domain.size())
				    : (size_t)property_rng(sv.idx).uniform_u64(
					  enum_domain.size())];
			else if (is_randc && wid <= 20) {
			      const std::vector<bool>*history = old_array
				    && adr < old_array->get_size()
				    ? static_cast<const vvp_darray*>(old_array)
					  ->randc_history((size_t)adr) : 0;
			      uint64_t bits = choose_container_randc(property_rng(sv.idx), history, wid);
			      for (unsigned b = 0 ; b < wid ; b += 1)
				    nv.set_bit(b, (bits >> b) & 1
						   ? BIT4_1 : BIT4_0);
			} else
			      for (unsigned b = 0 ; b < wid ; b += 1)
				    nv.set_bit(b, (property_rng(sv.idx).next() & 1)
						  ? BIT4_1 : BIT4_0);
			da->set_word((unsigned)adr, nv);
		  }
	    }
	    vvp_object_t obj(da);
	    if (old_array) da->inherit_randc_histories(*old_array);
	    set_leaf_object_(builder.object(sv.idx), builder.local_index(sv.idx),
				  sv.leaf, obj);
	    if (old_array) {
		  vvp_object_t stored;
		  get_leaf_object_(builder.object(sv.idx), builder.local_index(sv.idx),
				  sv.leaf, stored);
		  if (vvp_darray*stored_array = stored.peek<vvp_darray>())
			{
			      stored_array->inherit_rand_modes(*old_array);
			      stored_array->inherit_randc_histories(*old_array);
			}
	    }
	    if (is_randc) {
		  vvp_object_t stored;
		  get_leaf_object_(builder.object(sv.idx), builder.local_index(sv.idx),
				  sv.leaf, stored);
		  if (vvp_darray*stored_array = stored.peek<vvp_darray>())
			for (size_t adr = 0 ; adr < stored_array->get_size();
			     adr += 1) {
		      if (!element_active((unsigned)adr))
				    continue;
			      bool modeled_element = false;
			      for (const auto&ev : builder.elem_vars)
				    if (ev.idx == sv.idx && ev.elem == adr
				        && ev.nested == fixed_queue
				        && (!ev.nested || ev.leaf == sv.leaf)) {
					  modeled_element = true;
					  break;
				    }
			      if (modeled_element) continue;
			      vvp_vector4_t value;
			      stored_array->get_word((unsigned)adr, value);
			      if (value.size() == 0 || value.size() > 20) continue;
			      uint64_t bits = 0;
			      for (unsigned bit = 0 ; bit < value.size() ; bit += 1)
				    if (value.value(bit) == BIT4_1)
					  bits |= (uint64_t)1 << bit;
			      builder.object(sv.idx)->randc_container_mark(builder.local_index(sv.idx), adr, bits);
			}
	    }
      }

	/* An element past its container's solved size causes an evaluation error
	 * unless an enclosing constraint guard eliminates every read, e.g.
	 * `if (kmac_en) fname_arr[0] == 75;' with kmac_en == 0. The value-level
	 * formula can be tautological for an unguarded read (`v[0] <= 1'), but
	 * that does not remove the evaluation error. */
      set<size_t> vacuous_elems;
      bool absent_vacuous = false;
      if (!defer_joint && !defer_nested_elements) {
	    vector<size_t> outside;
	    for (size_t k = 0 ; k < builder.elem_vars.size() ; k += 1) {
		  const auto&ev = builder.elem_vars[k];
		  if (!rand_elem_var_active_(builder, prop_active, ev))
			continue;
		  const string&type_text = builder.type(ev.idx)->property_base_type(
			builder.local_index(ev.idx));
		  if (!type_text.empty()
		      && (type_text[0] == 'D' || type_text[0] == 'Q')
		      && ev.elem >= cobj_darray_size(builder.object(ev.idx),
						     builder.local_index(ev.idx),
						     ev.nested ? ev.leaf : 0))
			outside.push_back(k);
	    }
	    bool outside_vacuous = true;
	    for (size_t k : outside) {
		  const Z3_ast variable = builder.elem_vars[k].var;
		  bool saw_read = false;
		  for (const auto&read : builder.dynamic_elem_reads) {
			if (read.var != variable) continue;
			saw_read = true;
			bool guarded_out = false;
			for (Z3_ast guard : read.guards) {
			      Z3_ast value = nullptr;
			      if (Z3_model_eval(ctx, model, guard, true, &value) && value
				  && Z3_get_bool_value(ctx, Z3_simplify(ctx, value))
				       == Z3_L_FALSE) {
				    guarded_out = true;
				    break;
			      }
			}
			if (!guarded_out) {
			      outside_vacuous = false;
			      break;
			}
		  }
		  if (!saw_read) outside_vacuous = false;
		  if (!outside_vacuous) break;
	    }
	    if (outside_vacuous)
		  vacuous_elems.insert(outside.begin(), outside.end());
	    bool absent_guarded_out = all_of(builder.absent_elems.begin(),
		  builder.absent_elems.end(), [&](const Z3Builder::AbsentElem&absent) {
			for (Z3_ast guard : absent.guards) {
			      Z3_ast value = nullptr;
			      if (Z3_model_eval(ctx, model, guard, true, &value) && value
				  && Z3_get_bool_value(ctx, Z3_simplify(ctx, value))
				       == Z3_L_FALSE)
				    return true;
			}
			return false;
	      });
	    absent_vacuous = outside_vacuous && absent_guarded_out;
      }
      if (!defer_joint && !defer_nested_elements
	  && !builder.absent_elems.empty() && !absent_vacuous) {
	    fprintf(stderr, "ERROR: constraint state read: %s.\n",
		    builder.absent_elems.front().message.c_str());
	    Z3_model_dec_ref(ctx, model);

	    Z3_optimize_dec_ref(ctx, opt);
	    return Z3PASS_FAILED;
      }

      // Apply solved array-element values.
      for (size_t ev_pos = 0 ; ev_pos < builder.elem_vars.size() ; ev_pos += 1) {
	    auto&ev = builder.elem_vars[ev_pos];
            if (defer_joint || (defer_nested_elements && ev.nested)) continue;
	    if (!rand_elem_var_active_(builder, prop_active, ev))
		  continue;
	    if (vacuous_elems.count(ev_pos)) continue;
	    uint64_t count = cobj_darray_size(builder.object(ev.idx),
	                                      builder.local_index(ev.idx),
	                                      ev.nested ? ev.leaf : 0);
	    if (uniform_dynamic_padding_vars.count(ev.var)
		&& ev.elem >= count) continue;
	    const string&type_text = builder.type(ev.idx)->property_base_type(
	          builder.local_index(ev.idx));
	    if (!type_text.empty()
	        && (type_text[0] == 'D' || type_text[0] == 'Q')
	        && ev.elem >= count) {
		  fprintf(stderr, "ERROR: constraint element %u remains outside "
		          "the solved dynamic-container size %llu.\n", ev.elem,
		          (unsigned long long)count);
		  Z3_model_dec_ref(ctx, model);

		  Z3_optimize_dec_ref(ctx, opt);
		  return Z3PASS_FAILED;
	    }
	    vvp_vector4_t value;
	    bool ev_ok = z3_eval_vec4_(ctx, model, ev.var, value);
	    if (ev_ok)
		  cobj_set_elem_vec4_(builder.object(ev.idx),
			  builder.local_index(ev.idx), ev.elem, value,
			  ev.nested ? ev.leaf : 0);
	    if (z3_dyndbg())
		  fprintf(stderr, "[z3dyn] writeback prop=%u elem=%u width=%u "
			  "eval_ok=%d (post-write da_size=%llu)\n",
			  ev.idx, ev.elem, ev.width, ev_ok ? 1 : 0,
			  (unsigned long long)cobj_darray_size(builder.object(ev.idx),
				  builder.local_index(ev.idx),
				  ev.nested ? ev.leaf : 0));
      }

      for (const auto&sample : real_elem_samples) {
	    unsigned idx = sample.first.first;
	    unsigned leaf = sample.first.second;
	    vvp_cobject*owner = builder.object(idx);
	    const class_type*type = owner ? owner->get_defn() : nullptr;
	    unsigned local = owner ? builder.local_index(idx) : UINT_MAX;
	    const string base = type && local < type->property_count()
		  ? type->property_base_type(local) : string();
	    double real_value = z3_bits_real_(sample.second);
	    if (owner && type && local < type->property_count()
		&& z3_real_container_type_(base)) {
		  vvp_object_t collection;
		  owner->get_object(local, collection, 0);
		  if (vvp_queue_real*queue = collection.peek<vvp_queue_real>()) {
			if (leaf < queue->get_size())
			      queue->set_word(leaf, real_value);
		  } else if (vvp_darray_real*array = collection.peek<vvp_darray_real>()) {
			if (leaf < array->get_size())
			      array->set_word(leaf, real_value);
		  }
	    } else {
		  builder.object(idx)->set_real(local, real_value, leaf);
	    }
      }
      Z3_model_dec_ref(ctx, model);

      Z3_optimize_dec_ref(ctx, opt);
      return Z3PASS_SAT_APPLIED;
}

static bool z3_has_compact_wide_randc_(const class_type*defn)
{
      if (!defn) return false;
      for (size_t pid = 0; pid < defn->property_count(); ++pid)
	    if (defn->property_is_randc(pid)
		  && !defn->property_is_static(pid)
		  && defn->property_dimensions(pid).empty()
		  && defn->property_vec4_width(pid) > 20
		  && defn->property_vec4_width(pid) <= 32)
		  return true;
      return false;
}

static bool z3_pick_weighted_size_candidate_(
      vector<map<pair<unsigned,unsigned>,uint64_t> >&candidates,
      vector<uint64_t>&weights, z3_rng_stream_t&rng,
      map<pair<unsigned,unsigned>,uint64_t>&selected)
{
      if (candidates.empty()) return false;
      uint64_t total = 0;
      bool overflow = false;
      for (uint64_t weight : weights) {
            if (weight > UINT64_MAX - total) overflow = true;
            else total += weight;
      }
      size_t index = 0;
      if (!overflow && total > 0) {
            uint64_t pick = rng.uniform_u64(total);
            uint64_t sum = 0;
            for (size_t i = 0; i < weights.size(); ++i) {
                  sum += weights[i];
                  if (pick < sum) { index = i; break; }
            }
      } else {
            index = rng.uniform_index(candidates.size());
      }
      selected = candidates[index];
      candidates.erase(candidates.begin() + index);
      weights.erase(weights.begin() + index);
      return true;
}

bool vvp_z3_randomize(const class_type* defn, vvp_cobject* cobj,
                      const vector<string>& extra_ir,
                      const vector<uint64_t>& slot_vals,
                      const std::vector<bool>* prop_active,
                      bool include_class_constraints,
                      const vector<vvp_object_t>*object_vals,
                      const vector<vvp_vector4_t>*class_slot_vals)
{
      const bool compact_wide_randc = z3_has_compact_wide_randc_(defn);
      if (!compact_wide_randc
          && ((!include_class_constraints || defn->constraint_count() == 0)
          && extra_ir.empty())) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(0);
#endif
            return true;
      }
      // randomize_cobject_ has already prefilled every active rand property.
      // An all-disabled class constraint set is therefore the same fast path
      // as a class with no constraints, provided there is no extra IR.
      if (!compact_wide_randc && include_class_constraints && cobj
          && !cobj->has_active_constraints() && extra_ir.empty()) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(0);
#endif
            return true;
      }
      if (!compact_wide_randc
          && z3_t1_apply_cached_(defn, cobj, extra_ir, slot_vals, prop_active,
                              include_class_constraints, object_vals,
                              class_slot_vals)) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(1);
#endif
            return true;
      }
      z3_rng_stream_t rng(cobj);
      if (!compact_wide_randc
          && z3_t2_apply_cached_(defn, cobj, extra_ir, slot_vals, prop_active,
            include_class_constraints, object_vals, class_slot_vals, nullptr,
            rng)) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(2);
#endif
            return true;
      }
#ifdef VVP_PERF_STATS
      vvp_perf_stats_randomize_tier(
            z3_t4_owner_(defn, cobj, extra_ir) ? 4 : 3);
#endif

	// Size pass: dynamic-foreach bodies deferred; sizes solved and
	// written back.
      std::vector<Z3Builder::DynForeach> dyn;
      static const vector<vvp_vector4_t> no_class_slots;
      const vector<vvp_vector4_t>&class_slots = class_slot_vals
	    ? *class_slot_vals : no_class_slots;
      int r1 = z3_solve_pass_(defn, cobj, rng, extra_ir, slot_vals, class_slots,
			      nullptr, &dyn, prop_active,
			      include_class_constraints, nullptr, nullptr, object_vals);
      if (dyn.empty())
	    return r1 != Z3PASS_FAILED;
	// A failed size pass has no valid size state to expand. Avoid a second
	// pass over its pre-filled/writeback remnants; the caller restores the
	// complete value snapshot and discards the randc transaction.
      if (r1 == Z3PASS_FAILED)
	    return false;

	// Element pass (IEEE 1800-2017 18.5.8.2): expand each foreach
	// to the now-current element count of its array and re-solve
	// everything with the sizes pinned. Scalar properties are
	// re-solved together with the elements (only the SIZE is
	// ordered before the iterative constraints).
      std::map<std::pair<unsigned,unsigned>,uint64_t> sizes;
      for (const auto& d : dyn)
	    sizes[make_pair(d.pidx, d.leaf)] = cobj_darray_size(cobj, d.pidx,
								 d.leaf);
	// Dynamic arrays of dynamic arrays: the outer size is known now. Solve
	// the row sizes next (18.5.8.2 orders every size before the iterative
	// element constraints), then expand the elements over the rows.
      bool have_rows = false;
      for (const auto& d : dyn) if (d.rows) have_rows = true;
      if (have_rows) {
	    std::map<std::pair<unsigned,unsigned>,uint64_t> outer;
	    for (const auto& d : dyn)
		  if (d.rows) outer[make_pair(d.pidx, 0u)] =
			cobj_darray_size(cobj, d.pidx, 0);
	    rng.rewind();
	    int rr = z3_solve_pass_(defn, cobj, rng, extra_ir, slot_vals,
				    class_slots, &outer, nullptr, prop_active,
				    include_class_constraints, nullptr, nullptr,
				    object_vals, true);
	    if (rr == Z3PASS_FAILED) return false;
	    for (const auto& d : dyn) {
		  if (!d.rows) continue;
		  uint64_t rows = outer[make_pair(d.pidx, 0u)];
		  sizes[make_pair(d.pidx, 0u)] = rows;
		  for (uint64_t row = 0 ; row < rows ; ++row)
			sizes[make_pair(d.pidx, (unsigned)(row + 1))] =
			      cobj_darray_size(cobj, d.pidx, row + 1);
	    }
      }
	// Replay the size pass's RNG prefix. The object itself remains at the
	// furthest state already consumed; only new suffix words advance it.
      rng.rewind();
      int r2 = z3_solve_pass_(defn, cobj, rng, extra_ir, slot_vals, class_slots,
			      &sizes, nullptr, prop_active,
			      include_class_constraints, nullptr, nullptr, object_vals);
      if (r2 != Z3PASS_FAILED) return true;
	// A failed expanded solve may reflect the initially chosen size tuple.
	// Enumerate size-only tuples once, prove each expanded tuple with a
	// noncommitting hard probe, and retry in weighted random order.
      for (const auto&loop : dyn)
	    if (loop.nested || loop.rows) return false;
      vector<map<pair<unsigned,unsigned>,uint64_t> > candidates;
      rng.rewind();
      int candidate_status = z3_solve_pass_(defn, cobj, rng, extra_ir,
	    slot_vals, class_slots, nullptr, nullptr, prop_active,
	    include_class_constraints, nullptr, nullptr, object_vals, false,
	    &candidates, true);
      if (candidate_status == Z3PASS_FAILED) return false;
      vector<map<pair<unsigned,unsigned>,uint64_t> > feasible;
      vector<uint64_t> weights;
      for (const auto&candidate : candidates) {
	    if (candidate == sizes) continue;
	    uint64_t count = 0;
	    int probe = z3_solve_pass_(defn, cobj, rng, extra_ir, slot_vals,
		  class_slots, &candidate, nullptr, prop_active,
		  include_class_constraints, nullptr, nullptr, object_vals,
		  false, nullptr, false, true, &count);
	    if (probe != Z3PASS_FAILED) {
		  feasible.push_back(candidate);
		  weights.push_back(count ? count : 1);
	    }
      }
      while (!feasible.empty()) {
	    map<pair<unsigned,unsigned>,uint64_t> candidate;
	    rng.rewind();
	    if (!z3_pick_weighted_size_candidate_(feasible, weights, rng,
						  candidate)) break;
	    rng.rewind();
	    int retry = z3_solve_pass_(defn, cobj, rng, extra_ir, slot_vals,
		  class_slots, &candidate, nullptr, prop_active,
		  include_class_constraints, nullptr, nullptr, object_vals);
	    if (retry != Z3PASS_FAILED) return true;
      }
      return false;
}

/* Validate the selected graph before scalar/container prefills can reach
 * a legacy fallback. Actual solving still owns prospective sized elements. */
bool vvp_z3_graph_history_supported(const vector<vvp_z3_object_s>&objects)
{
      if (objects.empty()) return true;
      auto graph_ir_references_property = [&](const string&ir,
            vvp_cobject*source, vvp_cobject*target, size_t target_pid,
            unsigned target_width) {
            size_t pos = 0;
            for (;;) {
                  size_t state_pos = ir.find("r:", pos);
                  size_t elem_pos = ir.find("x:", pos);
                  if (state_pos == string::npos && elem_pos == string::npos)
                        break;
                  bool dynamic_element = elem_pos != string::npos
                        && (state_pos == string::npos || elem_pos < state_pos);
                  pos = dynamic_element ? elem_pos : state_pos;
                  if (pos && (isalnum((unsigned char)ir[pos - 1])
                              || ir[pos - 1] == '_')) {
                        pos += 2;
                        continue;
                  }
                  const char*begin = ir.c_str() + pos + 2;
                  const char*p = begin;
                  vector<unsigned> path;
                  while (*p) {
                        char*end = nullptr;
                        unsigned long idx = strtoul(p, &end, 10);
                        if (end == p || idx > UINT_MAX) break;
                        path.push_back((unsigned)idx);
                        p = end;
                        if (*p != '.') break;
                        ++p;
                  }
                  char*end = nullptr;
                  const char*width_text = *p == ':' ? p + 1 : nullptr;
                  unsigned long width = width_text
                        ? strtoul(width_text, &end, 10) : 0;
                  bool width_valid = width_text && end != width_text;
                  if (width_valid) p = end;
                  bool dynamic_index = true;
                  if (dynamic_element) {
                        dynamic_index = *p == ':' && p[1] == 'd'
                              && p[2] == ':';
                        if (dynamic_index) {
                              const char*index = p + 3;
                              char*index_end = nullptr;
                              unsigned long value = strtoul(index,
                                    &index_end, 10);
                              dynamic_index = index_end != index
                                    && value <= UINT_MAX
                                    && (*index_end == 0 || *index_end == ':'
                                        || isspace((unsigned char)*index_end)
                                        || *index_end == ')');
                              p = index_end;
                        }
                  }
                  if (path.size() > 1 && path.back() == target_pid
                      && width == target_width && width_valid
                      && dynamic_index) {
                        vvp_cobject*current = source;
                        string error;
                        for (size_t i = 0; current && i + 1 < path.size(); ++i) {
                              vvp_object_t nested;
                              if (!constraint_object_property_(current,
                                    path[i], nested, error, 0, true)) break;
                              current = nested.peek<vvp_cobject>();
                        }
                        if (current == target) return true;
                  }
                  pos = (size_t)(p - ir.c_str());
                  if (pos <= (size_t)(begin - ir.c_str()))
                        pos = (size_t)(begin - ir.c_str()) + 1;
            }
            return false;
      };
      /* IEEE 1800-2017/2023 18.4.2: the runtime keeps a selected scalar
         randc leaf only up to the 64-bit ceiling. This applies to a lone
         receiver too; without it an unconstrained 65-bit randc skips the
         history picker, takes the ordinary prefill, and reports success.
         Fixed arrays and containers are handled by the multi-owner
         eligibility checks below. */
      for (const auto&owner : objects) {
            const class_type*type = owner.object->get_defn();
            if (type->is_struct_type() && type->is_union_type()) continue;
            for (size_t pid = 0; pid < type->property_count(); ++pid) {
                  if (!type->property_is_randc(pid)) continue;
                  /* Fixed unpacked arrays of packed vectors (including [1])
                     and scalar leaves share one rejection. Dynamic and
                     associative containers report width 0 here. */
                  if (type->property_vec4_width(pid) <= 64) continue;
                  if (!rand_active_(type, owner.object, owner.selection(), pid))
                        continue;
                  fprintf(stderr, "ERROR: global constraint sampling failed: a randc leaf exceeds the supported history representation.\n");
                  return false;
            }
      }
      unsigned class_owners = 0;
      for (const auto&owner : objects)
            if (!owner.object->get_defn()->is_struct_type()) ++class_owners;
      if (class_owners > 1) {
            // IEEE 1800-2017/2023 18.4.2: a small feasible set does not
            // make the runtime's >20-bit history representation sufficient.
            // Include unmodeled leaves and containers before the no-IR exit.
            for (const auto&owner : objects) {
                  const class_type*type = owner.object->get_defn();
                  for (size_t pid = 0; pid < type->property_count(); ++pid) {
                        if (!type->property_is_randc(pid)
                            || !rand_active_(type, owner.object, owner.selection(), pid)) continue;
                        const string&base_type = type->property_base_type(pid);
                        unsigned width = type->property_vec4_width(pid);
                        if (base_type == "Qv") {
                              // Legacy queue property metadata has no width.
                              // Read only actual active words; prospective words
                              // are checked from typed size IR before allocation.
                              if (type->property_array_size(pid) > 1) {
                                    fprintf(stderr, "ERROR: global constraint sampling failed: randc fixed arrays of queues are not yet supported.\n");
                                    return false;
                              }
                              vvp_object_t value;
                              owner.object->get_object(pid, value, 0);
                              vvp_queue_vec4*queue = value.peek<vvp_queue_vec4>();
                              for (size_t i = 0; queue && i < queue->get_size(); ++i) {
                                    if (!rand_elem_active_(type, owner.object, owner.selection(), pid, (unsigned)i)) continue;
                                    vvp_vector4_t word;
                                    queue->get_word((unsigned)i, word);
                                    if (word.size() == 0 || word.size() > 20) {
                                          fprintf(stderr, "ERROR: global constraint sampling failed: a randc leaf exceeds the supported history representation.\n");
                                          return false;
                                    }
                              }
                              continue;
                        }
                        if (!base_type.empty() && (base_type[0] == 'D' || base_type[0] == 'M'))
                              width = random_container_desc_(base_type.substr(1)).elem_width;
                        if (width == 0 || width > 20) {
                              bool constrained_in_graph = false;
                              const string property_ref = "p:"
                                    + std::to_string(pid) + ":";
                              const string array_element_ref = "(delem "
                                    + std::to_string(pid) + ":"
                                    + std::to_string(width);
                              for (size_t cid = 0;
                                   cid < type->constraint_count(); ++cid)
                                    if (owner.object->constraint_mode(cid)
                                        && (type->constraint_ir(cid).find(
                                                  property_ref) != string::npos
                                            || (!base_type.empty()
                                                && base_type[0] == 'D'
                                                && type->constraint_ir(cid).find(
                                                      array_element_ref)
                                                      != string::npos))) {
                                          constrained_in_graph = true;
                                          break;
                                    }
                              for (const auto&source : objects) {
                                    if (constrained_in_graph) break;
                                    const class_type*source_type =
                                          source.object->get_defn();
                                    if (source.include_class_constraints)
                                          for (size_t cid = 0;
                                               cid < source_type->constraint_count();
                                               ++cid)
                                                if (source.object->constraint_mode(cid)
                                                    && graph_ir_references_property(
                                                          source_type->constraint_ir(cid),
                                                          source.object, owner.object,
                                                          pid, width)) {
                                                      constrained_in_graph = true;
                                                      break;
                                                }
                                    auto has_reference = [&](const vector<string>&items) {
                                          return any_of(items.begin(), items.end(),
                                                [&](const string&ir) {
                                                      return graph_ir_references_property(
                                                            ir, source.object,
                                                            owner.object, pid, width);
                                                });
                                    };
                                    if (!constrained_in_graph)
                                          constrained_in_graph =
                                                has_reference(source.inherited_ir)
                                                || has_reference(source.extra_ir)
                                                || has_reference(source.planned_class_ir);
                                    if (constrained_in_graph) break;
                              }
                              bool sparse_dynamic_array = width > 20 && width <= 64
                                    && !type->property_is_static(pid)
                                    && type->property_dimensions(pid).empty()
                                    && !type->property_is_dyn2(pid)
                                    && constrained_in_graph
                                    && !base_type.empty() && base_type[0] == 'D';
                              bool sparse_scalar = width > 20 && width <= 64
                                    && !type->property_is_static(pid)
                                    && type->property_array_size(pid) == 1
                                    && type->property_dimensions(pid).empty()
                                    && constrained_in_graph
                                    && !base_type.empty()
                                    && base_type[0] != 'D'
                                    && base_type[0] != 'Q'
                                    && base_type[0] != 'M'
                                    && base_type != "o"
                                    && base_type != "S"
                                    && base_type != "r";
                              if (!sparse_scalar && !sparse_dynamic_array) {
                                    fprintf(stderr, "ERROR: global constraint sampling failed: a randc leaf exceeds the supported history representation.\n");
                                    return false;
                              }
                              // Require an enabled graph constraint to name
                              // this property so an unconstrained wide randc
                              // cannot bypass the solver and commit untracked.
                              // The sampler still proves the complete feasible
                              // set within ENUM_DOMAIN_CAP before it commits.
                        }
                  }
            }
      }
      return true;
}

/* IEEE 1800-2017/2023 18.4.2: the randc history also has a 64-bit ceiling
 * for elements of dynamic arrays, queues and associative arrays. Their
 * property metadata carries no element width, so inspect the elements the
 * solve actually realized. Run this after the size write-back and before
 * the graph transaction commits: an element removed by a shrinking size is
 * not a leaf of this call, while one introduced by a growing size is. */
bool vvp_z3_graph_randc_containers_supported(
      const vector<vvp_z3_object_s>&objects)
{
      for (const auto&owner : objects) {
            const class_type*type = owner.object->get_defn();
            if (!type) continue;
            for (size_t pid = 0; pid < type->property_count(); ++pid) {
                  if (!type->property_is_randc(pid)) continue;
                  const string&base = type->property_base_type(pid);
                  if (base.empty()
                      || (base[0] != 'D' && base[0] != 'Q'
                          && base[0] != 'M')) continue;
                  vvp_object_t value;
                  owner.object->get_object(pid, value, 0);
                  if (vvp_darray*array = value.peek<vvp_darray>()) {
                        for (size_t position = 0;
                             position < array->get_size(); ++position) {
                              if (!rand_elem_active_(type, owner.object,
                                        owner.selection(), pid,
                                        (unsigned)position)) continue;
                              vvp_vector4_t word;
                              array->get_word((unsigned)position, word);
                              if (word.size() > 64) {
                                    fprintf(stderr, "ERROR: global constraint sampling failed: a randc leaf exceeds the supported history representation.\n");
                                    return false;
                              }
                        }
                  } else if (vvp_assoc_base*assoc =
                                 value.peek<vvp_assoc_base>()) {
                        for (size_t position = 0;
                             position < assoc->size(); ++position) {
                              if (!rand_elem_active_(type, owner.object,
                                        owner.selection(), pid,
                                        (unsigned)position)) continue;
                              vvp_vector4_t word;
                              string key, text;
                              double real = 0;
                              int kind = -1;
                              if (!assoc->peek_entry(position, key, word,
                                        real, text, kind)) continue;
                              if (kind == 0 && word.size() > 64) {
                                    fprintf(stderr, "ERROR: global constraint sampling failed: a randc leaf exceeds the supported history representation.\n");
                                    return false;
                              }
                        }
                  }
            }
      }
      return true;
}

namespace {
struct function_plan_item_t {
      vvp_z3_plan_item_s item;
      set<Z3Builder::VarRef> refs;
      vector<size_t> calls;
      unsigned stage = 0;
      unsigned minimum_stage = 0;
};

static bool take_top_ir_(const char*&p, string&out)
{
      while (*p && isspace((unsigned char)*p)) ++p;
      if (!*p) return false;
      const char*begin = p;
      if (*p != '(') {
            while (*p && !isspace((unsigned char)*p)) ++p;
            out.assign(begin, p - begin);
            return true;
      }
      unsigned depth = 0;
      do {
            if (*p == '(') ++depth;
            else if (*p == ')') --depth;
            ++p;
      } while (*p && depth);
      if (depth) return false;
      out.assign(begin, p - begin);
      return true;
}

static bool split_constraint_items_(const string&ir, vector<string>&items)
{
      const char*p = ir.c_str();
      for (;;) {
            while (*p && isspace((unsigned char)*p)) ++p;
            if (!*p) break;
            string form;
            if (!take_top_ir_(p, form)) return false;
            IRParser parser(form);
            if (parser.peek() == '(') {
                  parser.consume();
                  if (parser.read_token() == "and") {
                        string body = capture_balanced_form(parser);
                        if (!split_constraint_items_(body, items)) return false;
                        continue;
                  }
            }
            items.push_back(form);
      }
      return true;
}

static vector<size_t> capture_slots_(const string&ir)
{
      set<size_t> slots;
      const char*begin = ir.c_str();
      for (const char*p = begin; *p; ++p) {
            bool boundary = p == begin
                  || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
            if (!boundary || p[0] != 'v' || p[1] != ':') continue;
            char*end = nullptr;
            unsigned long slot = strtoul(p + 2, &end, 10);
            if (end != p + 2 && *end == ':') slots.insert((size_t)slot);
      }
      return vector<size_t>(slots.begin(), slots.end());
}

static bool top_dynamic_foreach_(const string&ir)
{
      IRParser parser(ir);
      if (parser.peek() != '(') return false;
      parser.consume();
      return parser.read_token() == "dynforeach";
}

static bool top_nested_dynamic_foreach_(const string&ir)
{
      IRParser parser(ir);
      if (parser.peek() != '(') return false;
      parser.consume();
      return parser.read_token() == "dynforeach"
            && parser.read_token().find(":#") != string::npos;
}

}

bool vvp_z3_plan_function_stages(const vector<vvp_z3_object_s>&objects,
                                 vvp_z3_function_plan_s&plan)
{
      plan.stages.clear();
      plan.deferred_elements.clear();
      plan.error.clear();
      if (objects.empty()) return true;
      z3_object_graph_t graph(objects);
      graph.select_storage_owners();
      if (!graph.valid) {
            plan.error = "invalid object storage in constraint function plan";
            return false;
      }
      Z3_config cfg = Z3_mk_config();
      Z3_context ctx = Z3_mk_context(cfg);
      Z3_del_config(cfg);
      vector<function_plan_item_t> work;
      map<unsigned, Z3Builder::VarRef> member_aliases;
      for (unsigned outer = 0; outer < graph.properties.size(); ++outer) {
            const auto&property = graph.properties[outer];
            const string&base = property.object->get_defn()->property_base_type(
                  property.pid);
            if (base.compare(0, 3, "oc:") != 0) continue;
            vvp_cobject*record = cobj_struct_prop(property.object, property.pid);
            if (!record) continue;
            for (unsigned member = 0;
                 member < record->get_defn()->property_count(); ++member) {
                  unsigned child = graph.intern(record, member);
                  member_aliases[child] = {
                        Z3Builder::VarRef::MEMBER, outer, member};
            }
      }
      auto add_ir = [&](size_t object, const string&ir, bool class_ir,
                        unsigned constraint) -> bool {
            vector<string> split;
            if (!split_constraint_items_(ir, split)) {
                  plan.error = "malformed top-level constraint expression";
                  return false;
            }
            const class_type*type = objects[object].object->get_defn();
            for (const string&item_ir : split) {
                  function_plan_item_t entry;
                  entry.item = {object, class_ir, item_ir,
                                class_ir ? capture_slots_(item_ir)
                                         : vector<size_t>(), false};
                  Z3Builder builder(ctx, type, objects[object].object, &graph);
                  set<Z3Builder::VarRef> refs;
                  builder.collect_refs = &refs;
                  builder.collect_refs_only = true;
                  builder.allow_planner_value_slots = true;
                  parse_constraint_ir(item_ir, builder);
                  if (!builder.state_errors.empty()) {
                        plan.error = builder.state_errors.front();
                        return false;
                  }
                  for (const auto&ref : refs) {
                        Z3Builder::VarRef canonical = ref;
                        // A fixed queue leaf's size and content are solved
                        // together after unrelated function arguments.
                        if (ref.kind == Z3Builder::VarRef::NESTED_ELEM)
                              canonical = {Z3Builder::VarRef::SIZE,
                                           ref.idx, ref.leaf};
                        if (ref.kind == Z3Builder::VarRef::PROP) {
                              auto alias = member_aliases.find(ref.idx);
                              if (alias != member_aliases.end())
                                    canonical = alias->second;
                        }
                        bool active = canonical.kind == Z3Builder::VarRef::PROP
                              ? (canonical.idx < graph.properties.size()
                                 && graph.active(canonical.idx))
                              : canonical.kind == Z3Builder::VarRef::MEMBER
                              ? rand_member_active_(builder, nullptr,
                                                    canonical.idx, canonical.leaf)
                              : canonical.kind == Z3Builder::VarRef::ELEM
                              ? rand_elem_active_(builder, nullptr,
                                                  canonical.idx, canonical.leaf)
                              : canonical.kind == Z3Builder::VarRef::SIZE
                              ? canonical.idx < graph.properties.size()
                                && graph.size_active(canonical.idx,
                                                     canonical.leaf)
                              : canonical.idx < graph.properties.size()
                                && graph.active(canonical.idx);
                        if (active) entry.refs.insert(canonical);
                  }
                  if (class_ir)
                        for (size_t slot : entry.item.capture_slots) {
                              const auto&calls = type->constraint_state_calls();
                              if (slot >= calls.size()
                                  || (constraint != UINT_MAX
                                      && calls[slot].constraint != constraint)) {
                                    plan.error = "constraint function capture metadata does not match its IR slot";
                                    return false;
                              }
                              entry.calls.push_back(slot);
                        }
                  work.push_back(entry);
            }
            return true;
      };
      for (size_t oi = 0; oi < objects.size(); ++oi) {
            const vvp_z3_object_s&owner = objects[oi];
            const class_type*type = owner.object->get_defn();
            for (const string&ir : owner.inherited_ir)
                  if (!add_ir(oi, ir, true, UINT_MAX)) goto fail;
            if (owner.include_class_constraints)
                  for (size_t ci = 0; ci < type->constraint_count(); ++ci)
                        if (owner.object->constraint_mode(ci)
                            && !add_ir(oi, type->constraint_ir(ci), true,
                                       (unsigned)ci)) goto fail;
            for (const string&ir : owner.extra_ir)
                  if (!add_ir(oi, ir, false, UINT_MAX)) goto fail;
      }

      {
            using Ref = Z3Builder::VarRef;
            map<Ref, set<Ref> > edges;
            set<Ref> active_refs;
            auto active_ref = [&](const Ref&ref) {
                  if (ref.idx >= graph.properties.size()) return false;
                  if (ref.kind == Ref::PROP) return graph.active(ref.idx);
                  if (ref.kind == Ref::ELEM)
                        return graph.element_active(ref.idx, ref.leaf);
                  if (ref.kind == Ref::MEMBER)
                        return graph.member_active(ref.idx, ref.leaf);
                  return graph.size_active(ref.idx, ref.leaf);
            };
            for (unsigned idx = 0; idx < graph.properties.size(); ++idx) {
                  if (member_aliases.count(idx)) continue;
                  const class_type*type = graph.properties[idx].object->get_defn();
                  unsigned pid = graph.properties[idx].pid;
                  const string&base = type->property_base_type(pid);
                  uint64_t fixed_words = type->property_array_size(pid);
                  if (!type->property_dimensions(pid).empty()
			&& !base.empty() && base[0] == 'Q') {
			for (unsigned leaf = 0; leaf < fixed_words; ++leaf) {
			      Ref size = {Ref::SIZE, idx, leaf};
			      if (active_ref(size)) active_refs.insert(size);
			}
		  } else if (fixed_words > 1) {
                        for (unsigned leaf = 0; leaf < fixed_words; ++leaf) {
                              Ref ref = {Ref::ELEM, idx, leaf};
                              if (active_ref(ref)) active_refs.insert(ref);
                        }
                  } else if (base.compare(0, 3, "oc:") == 0) {
                        vvp_cobject*record = cobj_struct_prop(
                              graph.properties[idx].object, pid);
                        if (record)
                              for (unsigned leaf = 0;
                                   leaf < record->get_defn()->property_count(); ++leaf) {
                                    Ref ref = {Ref::MEMBER, idx, leaf};
                                    if (active_ref(ref)) active_refs.insert(ref);
                              }
                  } else if (!base.empty()
                             && (base[0] == 'D' || base[0] == 'Q')) {
                        Ref size = {Ref::SIZE, idx, 0};
                        if (active_ref(size)) {
                              active_refs.insert(size);
                              uint64_t words = cobj_darray_size(
                                    graph.properties[idx].object,
                                    graph.properties[idx].pid);
                              for (unsigned leaf = 0; leaf < words; ++leaf) {
                                    Ref element = {Ref::ELEM, idx, leaf};
                                    if (active_ref(element))
                                          active_refs.insert(element);
                              }
                        }
                  } else if (!base.empty() && base[0] == 'M') {
                        if (graph.size_active(idx)) {
                              plan.error = "associative-container function priority is not yet supported";
                              goto fail;
                        }
                  } else {
                        Ref ref = {Ref::PROP, idx, 0};
                        if (active_ref(ref)) active_refs.insert(ref);
                  }
            }

            vector<pair<size_t,size_t> > state_calls;
            vector<vector<pair<size_t,size_t> > > item_calls(work.size());
            vector<vector<set<Ref> > > call_args(work.size());
            vector<set<Ref> > item_args(work.size());
            set<Ref> all_args;
            for (size_t wi = 0; wi < work.size(); ++wi) {
                  const vvp_z3_object_s&scope = objects[work[wi].item.object];
                  const class_type*type = scope.object->get_defn();
                  for (size_t slot : work[wi].calls) {
                        const auto&call = type->constraint_state_calls()[slot];
                        set<Ref> args;
                        for (const auto&dependency : call.argument_dependencies) {
                              if (dependency.property >= type->property_count()) {
                                    plan.error = "invalid constraint function dependency property";
                                    goto fail;
                              }
                              const string&base = type->property_base_type(
                                    dependency.property);
                              if (!type->property_dimensions(
                                        dependency.property).empty()
                                  && !base.empty() && base[0] == 'Q'
                                  && dependency.kind != Ref::SIZE) {
                                    /* A selected element of a fixed array's
                                     * queue leaf belongs to the same solve
                                     * partition as that queue's size/content.
                                     * Use its leaf size as the partition key;
                                     * the IR reference collector applies the
                                     * same canonicalization to NESTED_ELEM. */
                                    if (dependency.kind != Ref::ELEM) {
                                          plan.error = "invalid fixed-queue function dependency";
                                          goto fail;
                                    }
                              }
                              if (dependency.kind > Ref::SIZE) {
                                    plan.error = "invalid typed constraint function dependency";
                                    goto fail;
                              }
                              unsigned idx = graph.intern(scope.object,
                                                          dependency.property);
                              Ref ref = {static_cast<Ref::Kind>(dependency.kind),
                                         idx, dependency.leaf};
                              if (!type->property_dimensions(
                                        dependency.property).empty()
                                  && !base.empty() && base[0] == 'Q'
                                  && ref.kind == Ref::ELEM)
                                    ref.kind = Ref::SIZE;
                              if (active_ref(ref)) {
                                    args.insert(ref);
                                    active_refs.insert(ref);
                              }
                        }
                        item_args[wi].insert(args.begin(), args.end());
                        all_args.insert(args.begin(), args.end());
                        item_calls[wi].push_back({work[wi].item.object, slot});
                        call_args[wi].push_back(args);
                        if (args.empty())
                              state_calls.push_back({work[wi].item.object, slot});
                  }
            }
            for (const auto&entry : work)
                  active_refs.insert(entry.refs.begin(), entry.refs.end());
            for (const Ref&element : active_refs) {
                  if (element.kind != Ref::ELEM) continue;
                  const string&base = graph.properties[element.idx].object
                        ->get_defn()->property_base_type(
                              graph.properties[element.idx].pid);
                  if (!base.empty() && (base[0] == 'D' || base[0] == 'Q')) {
                        Ref size = {Ref::SIZE, element.idx, 0};
                        if (active_refs.count(size)) edges[size].insert(element);
                  }
            }
            for (size_t wi = 0; wi < work.size(); ++wi)
                  for (const auto&args : call_args[wi])
                        for (const Ref&arg : args)
                              for (const Ref&target : work[wi].refs)
                                    if (!args.count(target)
                                        && all_args.count(target))
                                          edges[arg].insert(target);
            map<Ref, unsigned> levels;
            for (const Ref&ref : active_refs) levels[ref] = 0;
            for (size_t pass = 0; pass < active_refs.size(); ++pass) {
                  bool changed = false;
                  for (const auto&edge : edges)
                        for (const Ref&to : edge.second)
                              if (levels[to] <= levels[edge.first]) {
                                    levels[to] = levels[edge.first] + 1;
                                    changed = true;
                              }
                  if (!changed) break;
                  if (pass + 1 == active_refs.size()) {
                        plan.error = "cyclic active-random constraint function dependency";
                        goto fail;
                  }
            }
            unsigned final_level = 0;
            if (!all_args.empty()) {
                  for (const Ref&arg : all_args)
                        final_level = max(final_level, levels[arg]);
                  ++final_level;
                  for (const Ref&ref : active_refs)
                        /* Dynamic size is an inherent prerequisite of its
                         * prospective elements. Keep that established tier;
                         * a fixed-array queue leaf has no dynamic foreach
                         * expansion here and may depend on a function result.
                         * Other nonargument variables remain peers in the
                         * final lower set. */
                        if (!all_args.count(ref)
			    && (ref.kind != Ref::SIZE
				|| !graph.properties[ref.idx].object->get_defn()
				    ->property_dimensions(
					graph.properties[ref.idx].pid).empty()))
                              levels[ref] = final_level;
            }
            for (const Ref&element : active_refs) {
                  if (element.kind != Ref::ELEM) continue;
                  const string&base = graph.properties[element.idx].object
                        ->get_defn()->property_base_type(
                              graph.properties[element.idx].pid);
                  if (!base.empty() && (base[0] == 'D' || base[0] == 'Q')) {
                        Ref size = {Ref::SIZE, element.idx, 0};
                        levels[element] = max(levels[element], levels[size] + 1);
                  }
            }
            /* Foreach is one semantic scope, but after SIZE is fixed its
             * iterations can occupy different function-priority sets. Keep
             * the existing runtime expansion and partition it with L guards:
             * exact argument elements are constrained in their own tier;
             * every other iteration remains with the ordinary lower peers. */
            {
                  vector<function_plan_item_t> expanded_work;
                  vector<vector<pair<size_t,size_t> > > expanded_item_calls;
                  vector<vector<set<Ref> > > expanded_call_args;
                  vector<set<Ref> > expanded_item_args;
                  for (size_t wi = 0; wi < work.size(); ++wi) {
                        if (!top_dynamic_foreach_(work[wi].item.ir)) {
                              expanded_work.push_back(work[wi]);
                              expanded_item_calls.push_back(item_calls[wi]);
                              expanded_call_args.push_back(call_args[wi]);
                              expanded_item_args.push_back(item_args[wi]);
                              continue;
                        }
                        // Calls whose arguments are not random (captured state)
                        // impose no solving order and travel with the item.
                        if (!item_args[wi].empty()) {
                              plan.error = "function calls inside dynamic foreach priority are not yet supported";
                              goto fail;
                        }
                        IRParser parser(work[wi].item.ir);
                        parser.consume();
                        if (parser.read_token() != "dynforeach") {
                              plan.error = "malformed dynamic foreach plan item";
                              goto fail;
                        }
                        string header = parser.read_token();
                        if (header.find('/') != string::npos) {
                              plan.error = "function calls inside associative-array foreach priority are not yet supported";
                              goto fail;
                        }
                        unsigned local = 0, width = 0; bool is_signed = false;
                        unsigned canonical;
                        if (!header.empty() && header[0] == 'S') {
                              const char*text = header.c_str() + 1;
                              char*end = nullptr;
                              unsigned long outer = strtoul(text, &end, 10);
                              if (end == text || *end != ':'
                                  || outer >= objects[work[wi].item.object]
                                        .object->get_defn()->property_count())
                                    goto fail;
                              text = end + 1;
                              unsigned long member = strtoul(text, &end, 10);
                              if (end == text || *end != ':') goto fail;
                              vvp_cobject*record = cobj_struct_prop(
                                    objects[work[wi].item.object].object,
                                    (unsigned)outer);
                              if (!record || member >= record->get_defn()
                                        ->property_count()) goto fail;
                              canonical = graph.intern(record,
                                    (unsigned)member);
                        } else {
                              parse_pws_header(header, local, width, is_signed);
                              canonical = graph.intern(
                                    objects[work[wi].item.object].object, local);
                        }
                        string body = capture_balanced_form(parser);
                        vector<Ref> exact;
                        for (const Ref&arg : all_args)
                              if (arg.kind == Ref::ELEM
                                  && arg.idx == canonical)
                                    exact.push_back(arg);
                        for (const Ref&arg : exact) {
                              function_plan_item_t part = work[wi];
                              ostringstream ir;
                              ir << "(dynforeach " << header
                                 << " (impl (eq L c:" << arg.leaf
                                 << ":32) " << body << "))";
                              part.item.ir = ir.str();
                              part.refs.clear();
                              string concrete = subst_loop_token(body,
                                                                 arg.leaf);
                              Z3Builder collector(ctx,
                                    objects[part.item.object].object->get_defn(),
                                    objects[part.item.object].object, &graph);
                              set<Ref> concrete_refs;
                              collector.collect_refs = &concrete_refs;
                              Z3_ast concrete_ast = parse_constraint_ir(
                                    concrete, collector);
                              concrete_ast = Z3_simplify(ctx,
                                    collector.resolve_constant_aliases(
                                          concrete_ast));
                              if (!collector.state_errors.empty()) {
                                    plan.error = collector.state_errors.front();
                                    goto fail;
                              }
                              auto contains_ast = [&](Z3_ast needle) {
                                    vector<Z3_ast> pending(1, concrete_ast);
                                    set<Z3_ast> seen;
                                    while (!pending.empty()) {
                                          Z3_ast node = pending.back();
                                          pending.pop_back();
                                          if (node == needle) return true;
                                          if (!seen.insert(node).second
                                              || Z3_get_ast_kind(ctx, node)
                                                   != Z3_APP_AST)
                                                continue;
                                          Z3_app app = Z3_to_app(ctx, node);
                                          for (unsigned ai = 0;
                                               ai < Z3_get_app_num_args(ctx, app);
                                               ++ai)
                                                pending.push_back(
                                                      Z3_get_app_arg(ctx, app,
                                                                     ai));
                                    }
                                    return false;
                              };
                              for (Ref ref : concrete_refs) {
                                    Z3_ast variable = nullptr;
                                    if (ref.kind == Ref::PROP)
                                          for (const auto&var : collector.prop_vars)
                                                if (var.idx == ref.idx)
                                                      variable = var.var;
                                    if (ref.kind == Ref::ELEM)
                                          for (const auto&var : collector.elem_vars)
                                                if (var.idx == ref.idx
                                                    && var.elem == ref.leaf)
                                                      variable = var.var;
                                    if (ref.kind == Ref::SIZE)
                                          for (const auto&var : collector.size_vars)
                                                if (var.idx == ref.idx
						    && var.leaf == ref.leaf)
                                                      variable = var.var;
                                    if (ref.kind == Ref::MEMBER)
                                          for (const auto&var : collector.member_vars)
                                                if (var.outer == ref.idx
                                                    && var.member == ref.leaf)
                                                      variable = var.var;
                                    if (!variable || !contains_ast(variable))
                                          continue;
                                    if (ref.kind == Ref::PROP) {
                                          auto alias = member_aliases.find(ref.idx);
                                          if (alias != member_aliases.end())
                                                ref = alias->second;
                                    }
                                    if (active_ref(ref)) {
                                          if (!levels.count(ref)) {
                                                unsigned level = final_level;
                                                if (ref.kind == Ref::SIZE)
                                                      level = 0;
                                                else if (ref.kind == Ref::ELEM) {
                                                      const string&base =
                                                            graph.properties[ref.idx].object
                                                                  ->get_defn()->property_base_type(
                                                                        graph.properties[ref.idx].pid);
                                                      if (!base.empty()
                                                          && (base[0] == 'D'
                                                              || base[0] == 'Q')) {
                                                            Ref size = {
                                                                  Ref::SIZE,
                                                                  ref.idx, 0};
                                                            level = max(level,
                                                                  levels[size] + 1);
                                                      }
                                                }
                                                levels[ref] = level;
                                                active_refs.insert(ref);
                                          }
                                          part.refs.insert(ref);
                                    }
                              }
                              part.minimum_stage = 0;
                              expanded_work.push_back(part);
                              expanded_item_calls.emplace_back();
                              expanded_call_args.emplace_back();
                              expanded_item_args.emplace_back();
                        }
                        function_plan_item_t remainder = work[wi];
                        if (!exact.empty()) {
                              ostringstream guard;
                              if (exact.size() > 1) guard << "(and ";
                              for (const Ref&arg : exact)
                                    guard << "(ne L c:" << arg.leaf << ":32)";
                              if (exact.size() > 1) guard << ")";
                              ostringstream ir;
                              ir << "(dynforeach " << header << " (impl "
                                 << guard.str() << " " << body << "))";
                              remainder.item.ir = ir.str();
                        }
                        remainder.minimum_stage = final_level;
                        expanded_work.push_back(remainder);
                        expanded_item_calls.emplace_back();
                        expanded_call_args.emplace_back();
                        expanded_item_args.emplace_back();
                  }
                  work.swap(expanded_work);
                  item_calls.swap(expanded_item_calls);
                  call_args.swap(expanded_call_args);
                  item_args.swap(expanded_item_args);
            }
            unsigned dynamic_element_level = 0;
            for (const Ref&ref : active_refs)
                  if (ref.kind == Ref::SIZE)
                        dynamic_element_level = max(
                              dynamic_element_level, levels[ref] + 1);
            unsigned count = 1;
            for (size_t wi = 0; wi < work.size(); ++wi) {
                  unsigned stage = work[wi].minimum_stage;
                  for (const Ref&ref : work[wi].refs)
                        if (active_ref(ref)) stage = max(stage, levels[ref]);
                  for (const Ref&arg : item_args[wi])
                        stage = max(stage, levels[arg] + 1);
                  if (top_dynamic_foreach_(work[wi].item.ir)
                      && !top_nested_dynamic_foreach_(work[wi].item.ir))
                        stage = max(stage, dynamic_element_level);
                  work[wi].stage = stage;
                  count = max(count, stage + 1);
            }
            for (const Ref&ref : active_refs)
                  count = max(count, levels[ref] + 1);
            plan.stages.resize(count);
            for (auto&stage : plan.stages)
                  stage.active.resize(objects.size());
            for (const Ref&ref : active_refs) {
                  for (const auto&binding : graph.properties[ref.idx].bindings)
                        for (size_t oi = 0; oi < objects.size(); ++oi)
                              if (binding.scope == &objects[oi]) {
                                    bool selected = ref.kind == Ref::ELEM
                                          ? rand_elem_active_(
                                                objects[oi].object->get_defn(),
                                                objects[oi].object,
                                                objects[oi].selection(),
                                                binding.pid, ref.leaf)
                                          : ref.kind == Ref::MEMBER
                                          ? rand_member_active_(
                                                objects[oi].object->get_defn(),
                                                objects[oi].object,
                                                objects[oi].selection(),
                                                binding.pid, ref.leaf)
                                          : ref.kind == Ref::SIZE
                                            && !objects[oi].object->get_defn()
                                              ->property_dimensions(binding.pid)
                                              .empty()
                                          ? rand_elem_active_(
                                                objects[oi].object->get_defn(),
                                                objects[oi].object,
                                                objects[oi].selection(),
                                                binding.pid, ref.leaf)
                                          : rand_active_(
                                                objects[oi].object->get_defn(),
                                                objects[oi].object,
                                                objects[oi].selection(),
                                                binding.pid);
                                    if (selected) {
                                          plan.stages[levels[ref]].active[oi].push_back(
                                                {static_cast<unsigned>(ref.kind),
                                                 binding.pid, ref.leaf});
                                          /* m:OUTER:MEMBER lowers to the
                                           * synthetic struct object's scalar
                                           * property in the solver. Select
                                           * that canonical storage in the
                                           * same stage; otherwise a later
                                           * child-object pass can overwrite
                                           * the solved member. */
                                          if (ref.kind == Ref::MEMBER) {
                                                vvp_cobject*record =
                                                      cobj_struct_prop(
                                                            objects[oi].object,
                                                            binding.pid);
                                                unsigned child = graph.intern(
                                                      record, ref.leaf);
                                                for (const auto&child_binding :
                                                     graph.properties[child].bindings)
                                                      for (size_t ci = 0;
                                                           ci < objects.size(); ++ci)
                                                            if (child_binding.scope
                                                                  == &objects[ci])
                                                                  plan.stages[levels[ref]].active[ci].push_back(
                                                                        {vvp_z3_ref_s::PROP,
                                                                         child_binding.pid, 0});
                                          }
                                    }
                              }
            }
            /* A size solve may create leaves after planning. Materialize all
             * otherwise-unmentioned active leaves in the final priority set
             * after that size has been applied; exact earlier ELEM stages are
             * retained and excluded by the runtime expansion. */
            set<pair<size_t, unsigned> > deferred_bindings;
            for (unsigned idx = 0; idx < graph.properties.size(); ++idx) {
                  Ref size = {Ref::SIZE, idx, 0};
                  if (!active_refs.count(size)) continue;
                  const auto&property = graph.properties[idx];
                  const string&base = property.object->get_defn()
                        ->property_base_type(property.pid);
                  if (!property.object->get_defn()
			->property_dimensions(property.pid).empty()) continue;
                  if (base.empty() || (base[0] != 'D' && base[0] != 'Q'))
                        continue;
                  for (const auto&binding : property.bindings)
                        for (size_t oi = 0; oi < objects.size(); ++oi)
                              if (binding.scope == &objects[oi]
                                  && rand_active_(
                                        objects[oi].object->get_defn(),
                                        objects[oi].object,
                                        objects[oi].selection(), binding.pid)) {
                                    if (!deferred_bindings.insert(
                                          {oi, binding.pid}).second)
                                          continue;
                                    unsigned deferred_stage =
                                          max(final_level, levels[size] + 1);
                                    while (plan.stages.size()
                                           <= deferred_stage) {
                                          plan.stages.emplace_back();
                                          plan.stages.back().active.resize(
                                                objects.size());
                                    }
                                    plan.deferred_elements.push_back(
                                          {oi, binding.pid, deferred_stage});
                              }
            }
            set<pair<size_t,size_t> > scheduled_state;
            for (const auto&call : state_calls)
                  if (scheduled_state.insert(call).second)
                        plan.stages[0].before_calls.push_back({call.first, call.second});
            map<pair<size_t,size_t>, unsigned> call_stages;
            for (size_t wi = 0; wi < work.size(); ++wi)
                  for (const auto&call : item_calls[wi])
                        if (!scheduled_state.count(call)) {
                              auto found = call_stages.find(call);
                              if (found == call_stages.end()
                                  || work[wi].stage < found->second)
                                    call_stages[call] = work[wi].stage;
                        }
            for (const auto&entry : call_stages)
                  plan.stages[entry.second].before_calls.push_back(
                        {entry.first.first, entry.first.second});
            for (size_t wi = 0; wi < work.size(); ++wi) {
                  vvp_z3_plan_item_s planned = work[wi].item;
                  planned.ordered = !item_args[wi].empty()
                        || work[wi].minimum_stage > 0;
                  for (const Ref&ref : work[wi].refs)
                        if (active_ref(ref) && levels[ref] < work[wi].stage)
                              planned.ordered = true;
                  plan.stages[work[wi].stage].items.push_back(planned);
            }
      }
      Z3_del_context(ctx);
      return true;
fail:
      Z3_del_context(ctx);
      plan.stages.clear();
      plan.deferred_elements.clear();
      return false;
}

/* Both passes use the same storage registry and replay each actual object's
 * RNG stream. No independently solved child value becomes a state pin. */
bool vvp_z3_randomize_graph(const vector<vvp_z3_object_s>&objects)
{
      if (objects.empty()) return true;
      bool constrained = false;
      bool compact_wide_randc = false;
      for (const auto&owner : objects)
	    compact_wide_randc |= z3_has_compact_wide_randc_(
		  owner.object->get_defn());
      for (const auto&owner : objects)
            constrained |= !owner.inherited_ir.empty() || !owner.extra_ir.empty()
                  || !owner.planned_class_ir.empty()
                  || (owner.include_class_constraints
                      && owner.object->has_active_constraints());
      if (!constrained && !compact_wide_randc) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(0);
#endif
            return true;
      }
      if (!compact_wide_randc && objects.size() == 1
          && z3_t1_single_object_scope_(objects.front())) {
            const auto&owner = objects.front();
            if (z3_t1_apply_cached_(owner.object->get_defn(), owner.object,
                  owner.extra_ir, owner.slot_vals, owner.selection(),
                  owner.include_class_constraints, &owner.object_vals,
                  &owner.class_slot_vals)) {
#ifdef VVP_PERF_STATS
                  vvp_perf_stats_randomize_tier(1);
#endif
                  return true;
            }
      }
      z3_object_graph_t graph(objects);
      graph.select_storage_owners();
      const auto&root = objects.front();
      z3_rng_stream_t root_rng(root.object);
      if (!compact_wide_randc && objects.size() == 1
          && z3_t2_apply_cached_(root.object->get_defn(), root.object,
                root.extra_ir, root.slot_vals, root.selection(),
                root.include_class_constraints, &root.object_vals,
                &root.class_slot_vals, &graph, root_rng)) {
#ifdef VVP_PERF_STATS
            vvp_perf_stats_randomize_tier(2);
#endif
            return true;
      }
#ifdef VVP_PERF_STATS
      bool tier4 = false;
      for (const auto&owner : objects)
            tier4 |= !owner.inherited_ir.empty()
                  || !owner.planned_class_ir.empty()
                  || z3_t4_owner_(owner.object->get_defn(), owner.object,
                                  owner.extra_ir);
      vvp_perf_stats_randomize_tier(tier4 ? 4 : 3);
#endif
      map<vvp_cobject*, unique_ptr<z3_rng_stream_t> > streams;
      vector<Z3Builder::DynForeach> dyn;
      static const vector<string> no_extra;
      static const vector<uint64_t> no_slots;
      static const vector<vvp_vector4_t> no_class_slots;
      int result = z3_solve_pass_(root.object->get_defn(), root.object,
            root_rng, no_extra, no_slots, no_class_slots, nullptr, &dyn, root.selection(),
            true, &graph, &streams);
      if (result == Z3PASS_FAILED || dyn.empty()) return result != Z3PASS_FAILED;
      map<pair<unsigned,unsigned>, uint64_t> sizes;
      for (const auto&loop : dyn) {
            const auto&property = graph.properties.at(loop.pidx);
            sizes[make_pair(loop.pidx, loop.leaf)] = cobj_darray_size(
		  property.object, property.pid, loop.leaf);
      }
	// Rand dynamic arrays of dynamic arrays: after the outer size, solve
	// the row sizes, then expand the elements over the rows.
      bool have_rows = false;
      for (const auto&loop : dyn) if (loop.rows) have_rows = true;
      if (have_rows) {
            map<pair<unsigned,unsigned>, uint64_t> outer;
            for (const auto&loop : dyn) {
                  if (!loop.rows) continue;
                  const auto&property = graph.properties.at(loop.pidx);
                  outer[make_pair(loop.pidx, 0u)] = cobj_darray_size(
			property.object, property.pid, 0);
            }
            root_rng.rewind();
            for (auto&stream : streams) stream.second->rewind();
            int rr = z3_solve_pass_(root.object->get_defn(), root.object,
                  root_rng, no_extra, no_slots, no_class_slots, &outer,
                  nullptr, root.selection(), true, &graph, &streams,
                  nullptr, true);
            if (rr == Z3PASS_FAILED) return false;
            for (const auto&loop : dyn) {
                  if (!loop.rows) continue;
                  const auto&property = graph.properties.at(loop.pidx);
                  uint64_t rows = outer[make_pair(loop.pidx, 0u)];
                  sizes[make_pair(loop.pidx, 0u)] = rows;
                  for (uint64_t row = 0; row < rows; ++row)
                        sizes[make_pair(loop.pidx, (unsigned)(row + 1))] =
                              cobj_darray_size(property.object, property.pid,
                                               row + 1);
            }
      }
      root_rng.rewind();
      for (auto&stream : streams) stream.second->rewind();
      int final_result = z3_solve_pass_(root.object->get_defn(), root.object,
            root_rng, no_extra, no_slots, no_class_slots, &sizes, nullptr, root.selection(),
            true, &graph, &streams);
      if (final_result != Z3PASS_FAILED) return true;
      if (objects.size() != 1) return false;
      for (const auto&loop : dyn)
            if (loop.nested || loop.rows) return false;
      vector<map<pair<unsigned,unsigned>,uint64_t> > candidates;
      root_rng.rewind();
      for (auto&stream : streams) stream.second->rewind();
      int candidate_status = z3_solve_pass_(root.object->get_defn(),
            root.object, root_rng, no_extra, no_slots, no_class_slots,
            nullptr, nullptr, root.selection(), true, &graph, &streams,
            nullptr, false, &candidates, true);
      if (candidate_status == Z3PASS_FAILED) return false;
      vector<map<pair<unsigned,unsigned>,uint64_t> > feasible;
      vector<uint64_t> weights;
      for (const auto&candidate : candidates) {
            if (candidate == sizes) continue;
            uint64_t count = 0;
            root_rng.rewind();
            for (auto&stream : streams) stream.second->rewind();
            int probe = z3_solve_pass_(root.object->get_defn(),
                  root.object, root_rng, no_extra, no_slots, no_class_slots,
                  &candidate, nullptr, root.selection(), true, &graph,
                  &streams, nullptr, false, nullptr, false, true, &count);
            if (probe != Z3PASS_FAILED) {
                  feasible.push_back(candidate);
                  weights.push_back(count ? count : 1);
            }
      }
      while (!feasible.empty()) {
            map<pair<unsigned,unsigned>,uint64_t> candidate;
            root_rng.rewind();
            for (auto&stream : streams) stream.second->rewind();
            if (!z3_pick_weighted_size_candidate_(feasible, weights,
                  root_rng, candidate)) break;
            root_rng.rewind();
            for (auto&stream : streams) stream.second->rewind();
            int retry = z3_solve_pass_(root.object->get_defn(),
                  root.object, root_rng, no_extra, no_slots, no_class_slots,
                  &candidate, nullptr, root.selection(), true, &graph,
                  &streams);
            if (retry != Z3PASS_FAILED) return true;
      }
      return false;
}

bool vvp_z3_randomize_scope(const string&ir,
			    const vector<string>&targets,
			    const vector<unsigned>&widths,
			    const vector<uint64_t>&slot_vals,
			    const vector<vector<uint64_t> >&object_vals,
			    const vector<vector<bool> >&object_known,
			    vector<string>&values)
{
      values.clear();
      if (targets.size() != widths.size())
	    return false;

      Z3_config cfg = Z3_mk_config();
      Z3_set_param_value(cfg, "model", "true");
      Z3_context ctx = Z3_mk_context(cfg);
      Z3_del_config(cfg);

      Z3Builder builder(ctx, nullptr, nullptr);
      Z3_optimize opt = Z3_mk_optimize(ctx);
      Z3_optimize_inc_ref(ctx, opt);
      builder.opt = opt;

      string sub = substitute_slots(ir, slot_vals);
      sub = substitute_scope_object_slots(sub, object_vals, object_known);
      Z3_ast assertion = parse_constraint_ir(sub, builder);
      if (!builder.state_errors.empty()) {
            fprintf(stderr, "ERROR: constraint state read: %s.\n",
                    builder.state_errors.front().c_str());
            Z3_optimize_dec_ref(ctx, opt);
            Z3_del_context(ctx);
            return false;
      }
      if (z3_dyndbg()) {
	    fprintf(stderr, "Z3 scope IR: %s\n", sub.c_str());
	    fprintf(stderr, "Z3 scope hard: %s\n",
		    Z3_ast_to_string(ctx, assertion));
	    for (size_t i = 0 ; i < builder.pending_soft.size() ; i += 1)
		  fprintf(stderr, "Z3 scope soft[%zu]: %s\n", i,
			  Z3_ast_to_string(ctx, builder.pending_soft[i].a));
      }
      Z3_optimize_assert(ctx, opt, assertion);
      Z3_ast any_state_error = nullptr;
      if (!builder.state_checks.empty()) {
	    any_state_error = constraint_state_error_disjunction_(
		  builder, 0, builder.state_checks.size());
	    Z3_optimize_assert(ctx, opt,
			      Z3_mk_not(ctx, any_state_error));
      }

	// Ensure even a variable absent from the constraint is represented:
	// every argument of std::randomize is randomized, not only those
	// named in the with-clause.
      for (unsigned idx = 0 ; idx < widths.size() ; idx += 1)
	    builder.get_prop_var(idx, widths[idx] ? widths[idx] : 32);

	// Reuse the class solver's soft/dist representation. Dist alternatives
	// share one weighted group; explicit soft constraints are separate,
	// reverse-priority groups (last declaration has highest priority).
      auto soft_dropped = [&](const Z3Builder::SoftAssert&sa) -> bool {
	    for (const Z3Builder::VarRef&ref : sa.refs)
		  if (builder.soft_ref_disabled(ref, sa.priority)) return true;
	    return false;
      };
      for (const auto&sa : builder.pending_soft) {
	    if (sa.from_soft_kw || soft_dropped(sa)) continue;
	    char weight[32];
	    snprintf(weight, sizeof(weight), "%u", sa.weight);
	    Z3_symbol grp = Z3_mk_string_symbol(ctx, "dist");
	    Z3_optimize_assert_soft(ctx, opt, sa.a, weight, grp);
      }
      for (size_t si = builder.pending_soft.size() ; si-- > 0 ; ) {
	    const auto&sa = builder.pending_soft[si];
	    if (!sa.from_soft_kw || soft_dropped(sa)) continue;
	    char weight[32], group[32];
	    snprintf(weight, sizeof(weight), "%u", sa.weight);
	    snprintf(group, sizeof(group), "soft%u", (unsigned)si);
	    Z3_optimize_assert_soft(ctx, opt, sa.a, weight,
				   Z3_mk_string_symbol(ctx, group));
      }

      auto binary_bv = [&](const string&bits) -> Z3_ast {
	    size_t pos = 0;
	    unsigned first = (unsigned)(bits.size() % 64);
	    if (first == 0) first = 64;
	    Z3_ast out = nullptr;
	    while (pos < bits.size()) {
		  unsigned take = pos == 0 ? first : 64;
		  uint64_t chunk = 0;
		  for (unsigned i = 0 ; i < take ; i += 1)
			chunk = (chunk << 1) | (bits[pos + i] == '1' ? 1 : 0);
		  Z3_ast atom = Z3_mk_unsigned_int64(ctx, chunk,
						 Z3_mk_bv_sort(ctx, take));
		  out = out ? Z3_mk_concat(ctx, out, atom) : atom;
		  pos += take;
	    }
	    return out;
      };

	/* A dist is a weighted draw, not an optimization target: the soft
	   group above alone always lands on the heaviest value. Draw it
	   exactly (IEEE 1800-2017/2023 18.5.4), like a class randomize(). */
      if (!builder.dist_specs.empty()) {
	    uint64_t seed = UINT64_C(0xcbf29ce484222325);
	    for (const string&target : targets)
		  for (char ch : target)
			seed = (seed ^ (unsigned char)ch) * UINT64_C(0x100000001b3);
	    for (uint64_t slot : slot_vals)
		  seed = (seed ^ slot) * UINT64_C(0x100000001b3);
	    z3_rng_stream_t dist_rng(seed);
	    Z3_solver base = Z3_mk_simple_solver(ctx);
	    Z3_solver_inc_ref(ctx, base);
	    Z3_solver_assert(ctx, base, assertion);
	    if (any_state_error)
		  Z3_solver_assert(ctx, base, Z3_mk_not(ctx, any_state_error));
	    std::set<Z3_ast> resolved;
	    bool dist_failed = false;
	    for (const auto&spec : builder.dist_specs) {
		  if (!(spec.exact_supported || spec.requires_large_exact)
		      || resolved.count(spec.subject)) continue;
		  bool indeterminate = false;
		  uint64_t chosen = 0;
		  if (z3_resolve_dist_exact(ctx, base, opt, spec, dist_rng, chosen,
					    false, false, &indeterminate))
			resolved.insert(spec.subject);
		  else if (spec.requires_large_exact && indeterminate) {
			fprintf(stderr, "ERROR: exact dist sampling failed: the large-range "
				"feasible set cannot be resolved exactly for this subject "
				"and constraint shape.\n");
			dist_failed = true;
			break;
		  }
	    }
	    Z3_solver_dec_ref(ctx, base);
	    if (dist_failed) {
		  Z3_optimize_dec_ref(ctx, opt);
		  Z3_del_context(ctx);
		  return false;
	    }
      }

      for (auto&pv : builder.prop_vars) {
	    string target = pv.idx < targets.size() ? targets[pv.idx] : "0";
	    if (target.empty()) target = "0";
	    if (target.size() < pv.width)
		  target.insert(target.begin(), pv.width - target.size(), '0');
	    else if (target.size() > pv.width)
		  target.erase(0, target.size() - pv.width);
	    Z3_ast rv = binary_bv(target);
	    if (pv.width <= 64) {
		  Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx, pv.var, rv));
		  continue;
	    }
	    // See z3_minimize_diversity_: a full-width objective is very slow.
	    Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
		  Z3_mk_extract(ctx, pv.width - 1, pv.width - 64, pv.var),
		  Z3_mk_extract(ctx, pv.width - 1, pv.width - 64, rv)));
	    Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
		  Z3_mk_extract(ctx, 63, 0, pv.var), Z3_mk_extract(ctx, 63, 0, rv)));
      }

      Z3_lbool result = Z3_optimize_check(ctx, opt, 0, nullptr);
      if (result == Z3_L_FALSE) {
	    if (any_state_error) {
		  Z3_solver diagnostic = Z3_mk_simple_solver(ctx);
		  Z3_solver_inc_ref(ctx, diagnostic);
		  Z3_solver_assert(ctx, diagnostic, assertion);
		  Z3_solver_assert(ctx, diagnostic, any_state_error);
		  if (Z3_solver_check(ctx, diagnostic) == Z3_L_TRUE) {
			Z3_model model = Z3_solver_get_model(ctx, diagnostic);
			Z3_model_inc_ref(ctx, model);
			for (const auto&check : builder.state_checks) {
			      Z3_ast value = nullptr;
			      if (!Z3_model_eval(ctx, model, check.error, 1, &value)
			          || !value
			          || Z3_get_bool_value(ctx, Z3_simplify(ctx, value))
			                         != Z3_L_TRUE) continue;
			      fprintf(stderr,
				    "ERROR: constraint state read: %s.\n",
				    check.message.c_str());
			      break;
			}
			Z3_model_dec_ref(ctx, model);
		  }
		  Z3_solver_dec_ref(ctx, diagnostic);
	    }
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }

      if (result == Z3_L_UNDEF) {
            fprintf(stderr, "ERROR: scope randomization solver returned UNKNOWN; "
                    "no valid randomized result was produced.\n");
            Z3_optimize_dec_ref(ctx, opt);
            Z3_del_context(ctx);
            return false;
      }

      values = targets;
      if (result == Z3_L_TRUE) {
	    Z3_model model = Z3_optimize_get_model(ctx, opt);
	    Z3_model_inc_ref(ctx, model);
	    if (z3_dyndbg())
		  fprintf(stderr, "Z3 scope model: %s\n",
			  Z3_model_to_string(ctx, model));
	    for (auto&pv : builder.prop_vars) {
		  Z3_ast val = nullptr;
		  if (pv.idx < values.size()
		      && Z3_model_eval(ctx, model, pv.var, true, &val)) {
			const char*raw = Z3_get_numeral_binary_string(ctx, val);
			if (raw) {
			      string bits(raw);
			      if (bits.size() < pv.width)
				    bits.insert(bits.begin(), pv.width - bits.size(), '0');
			      else if (bits.size() > pv.width)
				    bits.erase(0, bits.size() - pv.width);
			      values[pv.idx] = bits;
			}
		  }
	    }
	    Z3_model_dec_ref(ctx, model);
      }

      Z3_optimize_dec_ref(ctx, opt);
      Z3_del_context(ctx);
      return true;
}

/* Expand each qv:N:W[:s] membership operand to the current elements of
 * container slot N at their full width (IEEE 1800-2017/2023 11.4.13). An
 * X/Z element becomes qbad (a guard-aware 18.3 error); an empty container
 * stays qempty, which is false rather than vacuously true. */
/* (qelem qe:<slot>:<width>[:s] <index>) reads one element of a caller
 * queue/darray captured as an object slot, selected by a possibly symbolic
 * index (the iterator of a dynamic foreach). Expand it to a chain
 * (ite (eq <index> c:i:32) <element i> ... c:0) over the container's current
 * elements. A missing or four-state element selects qbad, which the solver
 * reports as an 18.3 error rather than inventing a value. Returns false when
 * P does not start such a form. */

static bool expand_qelem_form_(const char*&p,
      const vector<vector<vvp_vector4_t> >&object_words, string&result)
{
      if (strncmp(p, "(qelem qe:", 10) != 0 && strncmp(p, "(qelem qb:", 10) != 0)
	    return false;
      bool two_state = p[8] == 'b';
      const char*q = p + 10;
      unsigned slot = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
      if (*q != ':') return false;
      q += 1;
      unsigned width = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
      bool is_signed = false;
      if (q[0] == ':' && q[1] == 's') { is_signed = true; q += 2; }
      if (*q != ' ' || !width || width > 64) return false;
      q += 1;
      const char*index_begin = q;
      if (*q == '(') {
	    int depth = 0;
	    do {
		  if (*q == '(') depth += 1;
		  else if (*q == ')') depth -= 1;
		  q += 1;
	    } while (*q && depth > 0);
      } else {
	    while (*q && !isspace((unsigned char)*q) && *q != ')') q += 1;
      }
      if (*q != ')') return false;
      string index_ir(index_begin, q - index_begin);
      string suffix = is_signed ? ":s" : "";
      string missing = two_state ? "c:0:" + to_string(width) + suffix
				    : "xbad:" + to_string(width) + suffix;
      string expanded = missing;
      if (slot < object_words.size()
	  && object_words[slot].size() <= QELEM_MAX_ELEMENTS) {
	    const vector<vvp_vector4_t>&words = object_words[slot];
	    shared_ptr<qsel_table_s> table(new qsel_table_s);
	    table->missing = missing;
	    for (size_t i = 0 ; i < words.size() ; i += 1)
		  table->elements.push_back(
			words[i].size() && vec4_is_two_state_(words[i])
			? vec4_ir_constant_(words[i], width, is_signed)
			: missing);
	    expanded = qsel_text_(table, width, is_signed, index_ir);
      }
      result += expanded;
      p = q + 1;
      return true;
}

string vvp_z3_substitute_object_value_slots(const string&ir,
      const vector<vector<vvp_vector4_t> >&object_words)
{
      string result;
      const char*p = ir.c_str();
      while (*p) {
	    if (expand_qelem_form_(p, object_words, result)) continue;
	    bool at_token = p[0] == 'q' && p[1] == 'v' && p[2] == ':'
		  && (p == ir.c_str() || !isalnum((unsigned char)p[-1]));
	    if (!at_token) {
		  result += *p++;
		  continue;
	    }
	    const char*q = p + 3;
	    unsigned slot = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
	    unsigned width = 32;
	    bool is_signed = false;
	    if (*q == ':') {
		  q++;
		  width = (unsigned)strtoul(q, const_cast<char**>(&q), 10);
		  if (*q == ':' && q[1] == 's') { is_signed = true; q += 2; }
	    }
	    string suffix = is_signed ? ":s" : "";
	    if (slot >= object_words.size() || object_words[slot].empty()) {
		  result += "qempty:" + to_string(width) + suffix;
	    } else {
		  const vector<vvp_vector4_t>&words = object_words[slot];
		  for (size_t i = 0 ; i < words.size() ; i += 1) {
			if (i) result += " ";
			result += words[i].size() && vec4_is_two_state_(words[i])
			      ? vec4_ir_constant_(words[i], width, is_signed)
			      : "qbad:" + to_string(width) + suffix;
		  }
	    }
	    p = q;
      }
      return result;
}

/* A guarded read beyond the candidate queue size is harmless only when the
 * complete hard formula cannot observe its value at that size. Compare the
 * formula with a copy using independent values for every missing element.
 * UNSAT proves independence for all assignments, not just one Z3 model. */
static Z3_lbool scope_queue_absent_dependency_(Z3_context ctx, Z3_ast hard,
					       Z3_ast exact,
					       const vector<Z3Builder::AbsentElem>& absent)
{
      if (absent.empty()) return Z3_L_FALSE;
      vector<Z3_ast> from, to;
      for (const auto&elem : absent) {
	    from.push_back(elem.var);
	    to.push_back(Z3_mk_fresh_const(ctx, "absent",
			Z3_get_sort(ctx, elem.var)));
      }
      Z3_ast changed = Z3_substitute(ctx, hard, (unsigned)from.size(),
					     from.data(), to.data());
      Z3_solver proof = Z3_mk_simple_solver(ctx);
      Z3_solver_inc_ref(ctx, proof);
      Z3_solver_assert(ctx, proof, Z3_mk_xor(ctx, hard, changed));
      Z3_lbool result = Z3_solver_check_assumptions(ctx, proof, 1, &exact);
      Z3_solver_dec_ref(ctx, proof);
      return result;
}

bool vvp_z3_randomize_scope_queue(const string&ir,
			    unsigned element_width, uint64_t declared_max,
			    uint64_t current_size,
			    const vector<unsigned>&scalar_widths,
			    const vector<string>&scalar_targets,
			    const vector<uint64_t>&slot_vals,
			    const vector<vector<uint64_t> >&object_vals,
			    const vector<vector<bool> >&object_known,
			    uint64_t diversity_seed,
			    vector<string>&scalar_values,
			    vector<string>&elements)
{
	  scalar_values.clear();
      elements.clear();
      if (!element_width || element_width > 65536
	  || scalar_widths.size() != scalar_targets.size()) {
	    fprintf(stderr, "ERROR: scope queue element width is unsupported.\n");
	    return false;
      }
      for (unsigned width : scalar_widths)
	    if (!width || width > 65536) {
		  fprintf(stderr, "ERROR: scope randomization scalar width is unsupported.\n");
		  return false;
	    }

      auto props_valid = [&](const Z3Builder&builder) {
	    for (const auto&pv : builder.prop_vars)
		  if (pv.idx >= scalar_widths.size()
		      || pv.width != scalar_widths[pv.idx]) return false;
	    return true;
      };

      string sub = substitute_slots(ir, slot_vals);
      sub = substitute_scope_object_slots(sub, object_vals, object_known);
      size_t size_refs = 0;
      for (size_t pos = 0; pos < ir.size();) {
	    if (ir.compare(pos, 11, "(dynforeach") == 0) {
		  unsigned depth = 0;
		  size_t end = pos;
		  do {
			if (ir[end] == '(') ++depth;
			else if (ir[end] == ')') --depth;
			++end;
		  } while (end < ir.size() && depth);
		  pos = end;
		  continue;
	    }
	    if (ir.compare(pos, 4, "s:0:") == 0) {
		  ++size_refs;
		  pos += 4;
	    } else ++pos;
      }
      Z3_config cfg = Z3_mk_config();
      Z3_set_param_value(cfg, "model", "true");
      Z3_context ctx = Z3_mk_context(cfg);
      Z3_del_config(cfg);
      Z3_optimize opt = Z3_mk_optimize(ctx);
      Z3_optimize_inc_ref(ctx, opt);
      Z3Builder first(ctx, nullptr, nullptr);
      first.opt = opt;
      first.strict_ir = true;
      Z3_ast hard = parse_constraint_ir(sub, first);
      for (unsigned i = 0; i < scalar_widths.size(); ++i)
	    first.get_prop_var(i, scalar_widths[i]);
      bool valid = first.state_errors.empty() && first.state_checks.empty()
	    && first.pending_soft.empty()
	    && first.size_vars.size() == 1 && first.size_vars[0].idx == 0
	    && props_valid(first);
      if (!valid) {
	    fprintf(stderr, "ERROR: scope queue randomization requires one exact "
		    "size and supported hard constraints.\n");
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
	// Scope randomization follows the array randomization rule in 18.4: a
	// dynamic-array/queue size without a size constraint stays unchanged, but
	// all existing elements still participate in this shared solve. The two
	// s:0 tokens in the generated tautology ensure the size variable exists;
	// any additional occurrence outside a foreach body comes from the user's
	// with-clause. A size read inside foreach is state, not a size constraint.
	if (size_refs == 2) {
	    string size_token = "s:0:" + first.size_vars[0].container_type;
	    string fixed_size = "(eq " + size_token + " c:"
		  + to_string(current_size) + ":32)";
	    sub += " " + fixed_size;
	    Z3_ast fixed = Z3_mk_eq(ctx, first.size_vars[0].var,
		  Z3_mk_unsigned_int64(ctx, current_size,
			Z3_mk_bv_sort(ctx, 32)));
	    Z3_ast both[2] = { hard, fixed };
	    hard = Z3_mk_and(ctx, 2, both);
	}
      Z3_optimize_assert(ctx, opt, hard);
      Z3_lbool status = Z3_optimize_check(ctx, opt, 0, nullptr);
      if (status != Z3_L_TRUE) {
	    if (status == Z3_L_UNDEF)
		  fprintf(stderr, "ERROR: scope queue size solver returned UNKNOWN.\n");
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
      Z3_model model = Z3_optimize_get_model(ctx, opt);
      Z3_model_inc_ref(ctx, model);
      uint64_t size = 0;
      bool size_valid = z3_eval_uint64(ctx, model,
				      first.size_vars[0].var, size);
      Z3_model_dec_ref(ctx, model);
      if (!size_valid) {
	    fprintf(stderr, "ERROR: scope queue size has no integral model.\n");
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
      /* Probe enumerable sizes with equality assumptions and choose
	 uniformly among the feasible candidates. If a size-only queue
	 constraint also admits values beyond the enumeration window, the
	 solver chooses a seeded supported size directly below. Constraints
	 involving elements retain the exact candidate checks because their
	 feasible sizes depend on the expanded element variables. */
      {
	    Z3_solver probe = Z3_mk_simple_solver(ctx);
	    Z3_solver_inc_ref(ctx, probe);
	    Z3_solver_assert(ctx, probe, hard);
	    const bool full_candidates = !first.dyn_foreach.empty()
		  || !first.elem_vars.empty();
	    Z3_solver full_probe = nullptr;
	    if (full_candidates) {
		  full_probe = Z3_mk_simple_solver(ctx);
		  Z3_solver_inc_ref(ctx, full_probe);
	    }
	    Z3_sort s32 = Z3_mk_bv_sort(ctx, 32);
	    uint64_t window = declared_max && declared_max < ENUM_DOMAIN_CAP
		  ? declared_max : ENUM_DOMAIN_CAP;
	    vector<uint64_t> feasible;
	    bool unknown = false;
	    bool unsupported = false;
	    bool sampled_size = false;
	    uint64_t sampled_value = 0;
	    const bool queue_size_only =
		  !first.size_vars[0].container_type.empty()
		  && first.size_vars[0].container_type[0] == 'Q'
		  && first.dyn_foreach.empty() && first.elem_vars.empty()
		  && first.absent_elems.empty();
	    auto check_candidate = [&](uint64_t v) -> Z3_lbool {
		  Z3_ast eq = Z3_mk_eq(ctx, first.size_vars[0].var,
				       Z3_mk_unsigned_int64(ctx, v, s32));
		  Z3_lbool r = Z3_solver_check_assumptions(ctx, probe, 1, &eq);
		  if (full_candidates) {
			/* The size pass omits foreach bodies, but remains a cheap
			   necessary condition for the fully expanded candidate. */
			if (r != Z3_L_TRUE) return r;
			map<pair<unsigned,unsigned>,uint64_t> candidate_sizes;
			candidate_sizes[make_pair(0u, 0u)] = v;
			Z3Builder candidate(ctx, nullptr, nullptr);
			candidate.strict_ir = true;
			candidate.dyn_sizes = &candidate_sizes;
			Z3_ast candidate_hard = parse_constraint_ir(sub, candidate);
			bool valid_candidate = candidate.state_errors.empty()
			      && candidate.state_checks.empty()
			      && candidate.pending_soft.empty()
			      && candidate.size_vars.size() == 1
			      && candidate.size_vars[0].idx == 0
			      && props_valid(candidate);
			for (const auto&ev : candidate.elem_vars)
			      valid_candidate = valid_candidate && ev.idx == 0
				&& ev.width == element_width && ev.elem < v;
			if (!valid_candidate) {
			      unsupported = true;
			      return Z3_L_FALSE;
			}
			Z3_solver_push(ctx, full_probe);
			Z3_solver_assert(ctx, full_probe, candidate_hard);
			r = Z3_solver_check_assumptions(ctx, full_probe, 1, &eq);
			Z3_solver_pop(ctx, full_probe, 1);
			/* A missing direct element has a type-specific default value.
			   Admit this size only when the formula provably ignores it. */
			if (r == Z3_L_TRUE && !candidate.absent_elems.empty()) {
			      Z3_lbool dependency = scope_queue_absent_dependency_(
				ctx, candidate_hard, eq, candidate.absent_elems);
			      if (dependency == Z3_L_TRUE) unsupported = true;
			      else if (dependency == Z3_L_UNDEF) unknown = true;
			}
		  }
		  return r;
	    };
	    for (uint64_t v = 0; v <= window && !unknown && !unsupported; ++v) {
		  Z3_lbool r = check_candidate(v);
		  if (r == Z3_L_TRUE) feasible.push_back(v);
		  else if (r == Z3_L_UNDEF) unknown = true;
	    }
	    bool beyond = false;
	    if (!unknown && !unsupported) {
		  Z3_ast gt = Z3_mk_bvugt(ctx, first.size_vars[0].var,
					  Z3_mk_unsigned_int64(ctx, window, s32));
		  if (declared_max && declared_max < UINT32_MAX) {
			Z3_ast le = Z3_mk_bvule(ctx, first.size_vars[0].var,
				Z3_mk_unsigned_int64(ctx, declared_max, s32));
			Z3_ast both[2] = { gt, le };
			gt = Z3_mk_and(ctx, 2, both);
		  }
		  Z3_lbool r = Z3_solver_check_assumptions(ctx, probe, 1, &gt);
		  if (r == Z3_L_UNDEF) unknown = true;
		  else beyond = r == Z3_L_TRUE;
		  if (beyond && full_candidates) {
			/* The preliminary size formula may admit a large value that
			   its foreach body rejects. Exhaust a sparse wide domain before
			   deciding that a feasible size lies beyond the window. */
			vector<uint64_t> sparse;
			Z3_solver_push(ctx, probe);
			Z3_solver_assert(ctx, probe, gt);
			bool complete = z3_enumerate_sparse_wide_domain_(ctx,
				probe, first.size_vars[0].var, 32, sparse);
			Z3_solver_pop(ctx, probe, 1);
			if (complete) {
			      beyond = false;
			      uint64_t expansion = 0;
			      for (uint64_t v : sparse) {
				/* ponytail: The 16384-element expansion ceiling keeps
				   sparse probing bounded. Lift it after replacing per-size
				   foreach expansion with a symbolic feasibility proof. */
				if (v > 65536 || expansion + v > 16384) {
				      beyond = true;
				      break;
				}
				expansion += v;
				Z3_lbool candidate = check_candidate(v);
				if (unsupported || unknown) break;
				if (candidate == Z3_L_TRUE) feasible.push_back(v);
				else if (candidate == Z3_L_UNDEF) unknown = true;
			      }
			}
		  }
		}
	    /* A size-only queue constraint can have a feasible size domain much
	       larger than the enumeration window. In that case, ask the solver
	       directly for a seeded size model within the existing allocation
	       limit. This preserves the constraints and avoids treating an
	       enumerable domain as a language requirement. */
	    if (beyond && queue_size_only && !unknown && !unsupported) {
		  uint64_t limit = declared_max && declared_max < 65536
			? declared_max : 65536;
		  Z3_solver sample = Z3_mk_simple_solver(ctx);
		  Z3_solver_inc_ref(ctx, sample);
		  Z3_solver_assert(ctx, sample, hard);
		  Z3_ast max_size = Z3_mk_unsigned_int64(ctx, limit, s32);
		  Z3_solver_assert(ctx, sample,
			  Z3_mk_bvule(ctx, first.size_vars[0].var, max_size));
		  Z3_params params = Z3_mk_params(ctx);
		  Z3_params_inc_ref(ctx, params);
		  Z3_params_set_uint(ctx, params, Z3_mk_string_symbol(ctx, "random_seed"),
				     (unsigned)diversity_seed);
		  Z3_solver_set_params(ctx, sample, params);
		  Z3_params_dec_ref(ctx, params);
		  Z3_lbool sample_status = Z3_solver_check(ctx, sample);
		  if (sample_status == Z3_L_TRUE) {
			Z3_model sample_model = Z3_solver_get_model(ctx, sample);
			Z3_model_inc_ref(ctx, sample_model);
			sampled_size = z3_eval_uint64(ctx, sample_model,
				  first.size_vars[0].var, sampled_value);
			Z3_model_dec_ref(ctx, sample_model);
			if (sampled_size) beyond = false;
		  } else if (sample_status == Z3_L_UNDEF) {
			unknown = true;
		  }
		  Z3_solver_dec_ref(ctx, sample);
	    }
	    /* A size fixed beyond the window (`size() == 65537', or above a
	       declared maximum) is unique: keep it so the limit check below
	       reports it exactly. */
	    bool unique_beyond = false;
	    if (!unknown && !unsupported && !sampled_size && feasible.empty()
		&& size > window) {
		  Z3_ast other = Z3_mk_not(ctx, Z3_mk_eq(ctx,
			first.size_vars[0].var,
			Z3_mk_unsigned_int64(ctx, size, s32)));
		  Z3_lbool r = Z3_solver_check_assumptions(ctx, probe, 1, &other);
		  if (r == Z3_L_UNDEF) unknown = true;
		  else unique_beyond = r == Z3_L_FALSE;
	    }
	    if (unique_beyond) {
		  if (size > 65536 || (declared_max && size > declared_max))
			feasible.push_back(size);
		  else {
			Z3_lbool r = check_candidate(size);
			if (r == Z3_L_TRUE) feasible.push_back(size);
			else if (r == Z3_L_UNDEF) unknown = true;
		  }
		  beyond = false;
	    }
	    if (full_probe) Z3_solver_dec_ref(ctx, full_probe);
	    Z3_solver_dec_ref(ctx, probe);
	    if (unsupported) {
		  fprintf(stderr, "ERROR: scope queue element constraint is "
			  "unsupported or outside the solved size.\n");
		  Z3_optimize_dec_ref(ctx, opt);
		  Z3_del_context(ctx);
		  return false;
	    }
	    if (unknown || beyond || (feasible.empty() && !sampled_size)) {
		  if (beyond && full_candidates && !unknown)
			fprintf(stderr, "ERROR: scope queue cannot prove whether "
				"sizes beyond the enumerable range (1024) "
				"satisfy element constraints.\n");
		  else fprintf(stderr, "ERROR: scope queue size %s.\n",
			  unknown ? "solver returned UNKNOWN"
			  : beyond ? "may exceed the enumerable range (1024); "
				     "bound it with a constraint"
			  : "has no feasible value");
		  Z3_optimize_dec_ref(ctx, opt);
		  Z3_del_context(ctx);
		  return false;
	    }
	    uint64_t mix = diversity_seed + UINT64_C(0x9e3779b97f4a7c15);
	    mix = (mix ^ (mix >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
	    mix = (mix ^ (mix >> 27)) * UINT64_C(0x94d049bb133111eb);
	    mix ^= mix >> 31;
	    size = sampled_size ? sampled_value
		  : feasible[mix % feasible.size()];
	    diversity_seed = mix ? mix : UINT64_C(0x9e3779b97f4a7c15);
      }
      /* An allocation ceiling is an explicit unsupported result, never a
	 * constraint added to the solver or a clamp on a satisfied model. */
      if (size > 65536 || (declared_max && size > declared_max)) {
	    fprintf(stderr, "ERROR: scope queue solved size %llu exceeds the "
		    "supported or declared limit.\n", (unsigned long long)size);
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
      Z3_optimize_dec_ref(ctx, opt);

      opt = Z3_mk_optimize(ctx);
      Z3_optimize_inc_ref(ctx, opt);
      Z3Builder final(ctx, nullptr, nullptr);
      final.opt = opt;
      final.strict_ir = true;
      map<pair<unsigned,unsigned>,uint64_t> sizes;
      sizes[make_pair(0u, 0u)] = size;
      final.dyn_sizes = &sizes;
      hard = parse_constraint_ir(sub, final);
      for (unsigned i = 0; i < scalar_widths.size(); ++i)
	    final.get_prop_var(i, scalar_widths[i]);
      valid = final.state_errors.empty() && final.state_checks.empty()
	    && final.pending_soft.empty()
	    && final.size_vars.size() == 1 && final.size_vars[0].idx == 0
	    && props_valid(final);
      for (const auto&ev : final.elem_vars)
	    valid = valid && ev.idx == 0 && ev.width == element_width
		  && ev.elem < size;
      if (!valid) {
	    fprintf(stderr, "ERROR: scope queue element constraint is unsupported "
		    "or outside the solved size.\n");
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
      Z3_optimize_assert(ctx, opt, hard);
      Z3_ast exact = Z3_mk_eq(ctx, final.get_size_var(0,
				first.size_vars[0].container_type),
		Z3_mk_unsigned_int64(ctx, size, Z3_mk_bv_sort(ctx, 32)));
      Z3_lbool dependency = scope_queue_absent_dependency_(
	    ctx, hard, exact, final.absent_elems);
      if (dependency != Z3_L_FALSE) {
	    fprintf(stderr, dependency == Z3_L_UNDEF
		  ? "ERROR: scope queue missing-element proof returned UNKNOWN.\n"
		  : "ERROR: scope queue element constraint is unsupported or "
		    "outside the solved size.\n");
	    Z3_optimize_dec_ref(ctx, opt);
	    Z3_del_context(ctx);
	    return false;
      }
      Z3_optimize_assert(ctx, opt, exact);
	// Keep scalar arguments in this same final model as the container's
	// elements. This makes cross-argument with-constraints one solve and
	// leaves all destination writes conditional on its success.
      auto scalar_bv = [&](const string&bits) -> Z3_ast {
	    size_t pos = 0;
	    unsigned first_bits = (unsigned)(bits.size() % 64);
	    if (first_bits == 0) first_bits = 64;
	    Z3_ast out = nullptr;
	    while (pos < bits.size()) {
		  unsigned take = pos == 0 ? first_bits : 64;
		  uint64_t chunk = 0;
		  for (unsigned i = 0; i < take; ++i)
			chunk = (chunk << 1) | (bits[pos + i] == '1' ? 1 : 0);
		  Z3_ast atom = Z3_mk_unsigned_int64(ctx, chunk,
						 Z3_mk_bv_sort(ctx, take));
		  out = out ? Z3_mk_concat(ctx, out, atom) : atom;
		  pos += take;
	    }
	    return out;
      };
      for (const auto&pv : final.prop_vars) {
	    string target = scalar_targets[pv.idx];
	    if (target.size() < pv.width)
		  target.insert(target.begin(), pv.width - target.size(), '0');
	    else if (target.size() > pv.width)
		  target.erase(0, target.size() - pv.width);
	    Z3_ast preferred = scalar_bv(target);
	    if (pv.width <= 64)
		  Z3_optimize_minimize(ctx, opt,
			Z3_mk_bvxor(ctx, pv.var, preferred));
	    else {
		  Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
			Z3_mk_extract(ctx, pv.width - 1, pv.width - 64, pv.var),
			Z3_mk_extract(ctx, pv.width - 1, pv.width - 64, preferred)));
		  Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx,
			Z3_mk_extract(ctx, 63, 0, pv.var),
			Z3_mk_extract(ctx, 63, 0, preferred)));
	    }
      }
      /* An element the constraints already pin (`dst[i] == src[i]') needs no
	 diversity objective; each objective costs the optimizer a full lexicographic
	 round, which made a few hundred pinned elements take minutes. */
      vector<bool> pinned(size, false);
      if (size <= 4096) {
	    Z3_solver fs = Z3_mk_simple_solver(ctx);
	    Z3_solver_inc_ref(ctx, fs);
	    Z3_solver_assert(ctx, fs, hard);
	    Z3_solver_assert(ctx, fs, exact);
	    if (Z3_solver_check(ctx, fs) == Z3_L_TRUE) {
		  Z3_model fm = Z3_solver_get_model(ctx, fs);
		  Z3_model_inc_ref(ctx, fm);
		  for (uint64_t i = 0; i < size; ++i) {
			Z3_ast var = final.get_elem_var(0, element_width, (unsigned)i);
			Z3_ast value = nullptr;
			if (!Z3_model_eval(ctx, fm, var, true, &value)) continue;
			Z3_ast differs = Z3_mk_not(ctx, Z3_mk_eq(ctx, var, value));
			pinned[i] = Z3_solver_check_assumptions(ctx, fs, 1, &differs)
			      == Z3_L_FALSE;
		  }
		  Z3_model_dec_ref(ctx, fm);
	    }
	    Z3_solver_dec_ref(ctx, fs);
      }
      for (uint64_t i = 0; i < size; ++i) {
	    Z3_ast var = final.get_elem_var(0, element_width, (unsigned)i);
	    string target(element_width, '0');
	    for (unsigned b = 0; b < element_width; ++b) {
		  diversity_seed ^= diversity_seed << 13;
		  diversity_seed ^= diversity_seed >> 7;
		  diversity_seed ^= diversity_seed << 17;
		  target[element_width - 1 - b] = diversity_seed & 1 ? '1' : '0';
	    }
	    Z3_ast preferred = nullptr;
	    for (size_t pos = 0; pos < target.size();) {
		  unsigned take = (unsigned)std::min<size_t>(64, target.size() - pos);
		  uint64_t bits = 0;
		  for (unsigned j = 0; j < take; ++j)
			bits = (bits << 1) | (target[pos + j] == '1');
		  Z3_ast part = Z3_mk_unsigned_int64(ctx, bits,
					Z3_mk_bv_sort(ctx, take));
		  preferred = preferred ? Z3_mk_concat(ctx, preferred, part) : part;
		  pos += take;
	    }
	    if (!pinned[i])
		  Z3_optimize_minimize(ctx, opt, Z3_mk_bvxor(ctx, var, preferred));
      }
      status = Z3_optimize_check(ctx, opt, 0, nullptr);
      if (status == Z3_L_TRUE) {
	    model = Z3_optimize_get_model(ctx, opt);
	    Z3_model_inc_ref(ctx, model);
	    scalar_values.assign(scalar_widths.size(), string());
	    for (const auto&pv : final.prop_vars) {
		  Z3_ast value = nullptr;
		  if (!Z3_model_eval(ctx, model, pv.var, true, &value)) break;
		  const char*bits = Z3_get_numeral_binary_string(ctx, value);
		  if (!bits) break;
		  string word(bits);
		  if (word.size() < pv.width)
			word.insert(word.begin(), pv.width - word.size(), '0');
		  else if (word.size() > pv.width)
			word.erase(0, word.size() - pv.width);
		  scalar_values[pv.idx] = word;
	    }
	    for (uint64_t i = 0; i < size; ++i) {
		  Z3_ast var = final.get_elem_var(0, element_width, (unsigned)i);
		  Z3_ast value = nullptr;
		  if (!Z3_model_eval(ctx, model, var, true, &value)) break;
		  const char*bits = Z3_get_numeral_binary_string(ctx, value);
		  if (!bits) break;
		  string word(bits);
		  if (word.size() < element_width)
			word.insert(word.begin(), element_width - word.size(), '0');
		  elements.push_back(word);
	    }
	    Z3_model_dec_ref(ctx, model);
      } else if (status == Z3_L_UNDEF) {
	    fprintf(stderr, "ERROR: scope queue element solver returned UNKNOWN.\n");
      }
      bool ok = status == Z3_L_TRUE && elements.size() == size
	    && scalar_values.size() == scalar_widths.size();
      for (const string&value : scalar_values)
	    ok = ok && value.size() > 0;
      if (!ok) elements.clear();
      Z3_optimize_dec_ref(ctx, opt);
      Z3_del_context(ctx);
      return ok;
}

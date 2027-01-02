#ifndef IVL_vpi_priv_H
#define IVL_vpi_priv_H
/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
 * Copyright (c) 2016 CERN Michele Castellana (michele.castellana@cern.ch)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

# include  "sv_vpi_user.h"
# include  "vvp_net.h"
# include  "config.h"
#ifndef vpiJoinType
# define vpiJoinType 603
#endif
#ifndef vpiExpanded
# define vpiExpanded 25
#endif

# include  <map>
# include  <memory>
# include  <list>
# include  <set>
# include  <string>
# include  <vector>

/* Annex K/M object and relation values not yet exported by the public
   Icarus VPI headers. VPI_IODECL_LEGACY is the vpiIODecl value
   sv_vpi_user.h used before it took the Annex K value; applications
   built against it still iterate modport ports with it. */
#define VPI_IODECL_TYPE vpiIODecl
#define VPI_IODECL_LEGACY 604
#define VPI_REF_OBJ_TYPE 608
#define VPI_ACTUAL_RELATION 700
#define VPI_REF_DIRECTION 6

/*
 * Added to use some "vvp_fun_modpath_src"
 * and "vvp_fun_modpath" classes definitions
 */
#include  "delay.h"


class class_type;
class __vpiScope;
class vvp_fun_signal_object;
struct vpi_frame_binding;
class vvp_darray;
class vvp_fun_arrayport;
class vvp_fun_force_array;
class vvp_fun_signal_base;
class vpiPortInfo;
struct vvp_udp_s;
struct vvp_toggle_point;

typedef struct __vpiArray* vvp_array_t;

/*
 * This header file contains the internal definitions that the vvp
 * program uses to implement the public interface in the vpi_user.h
 * header file elsewhere.
 */

#if defined(__MINGW32__) || defined (__CYGWIN__)
extern vpip_routines_s vpi_routines;
#endif

/*
 * Routines/definitions used to build the file/line number tracing object.
 */
#define _vpiFileLine    0x1000003
#define _vpiDescription 0x1000004

extern bool show_file_line;
extern bool code_is_instrumented;

extern vpiHandle vpip_build_file_line(const char*description,
                                      long file_idx, long lineno);
/* The statement type a %file_line identity text names (vpiForce,
   vpiRelease, vpiAssignStmt or vpiDeassign), or 0 for ordinary text. */
extern int vpip_force_statement_type(const char*text);
extern vpiHandle vpip_build_force_statement(int type, long file_idx,
                                             long lineno);
/* vpiLhs and vpiRhs of a force, release, assign or deassign statement,
   by its identity or its statement tree node; nil for anything else. */
extern vpiHandle vpip_force_conn_relation(vpiHandle stmt, int code);
/* The %file_line identity of a statement tree node that has one. */
extern vpiHandle vpip_force_conn_identity(vpiHandle node);

/*
 * vpi_type_values returns the text form of the vpi type. If the type name
 * is unknown, then return the number stringified. Note that the return
 * value may return to a static buffer.
 */
extern const char* vpi_type_as_string(PLI_INT32 code);

/*
 * Return the port direction as a string.
 */
extern const char* direction_as_string(int dir);

/*
 * Private VPI properties that are only used in the cleanup code.
 */
#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
#define _vpiFromThr 0x1000001
#define _vpiDisplayRoles 0x1000009
#   define _vpiNoThr   0
#   define _vpiString  1
#   define _vpiVThr    2
#   define _vpiWord    3
#   define _vpi_at_PV  4
#   define _vpi_at_A   5
#   define _vpi_at_APV 6
#   define _vpiObj     7
#endif


/*
 * The vpi_mode_flag contains the major mode for VPI use. This is used
 * to generate error messages when vpi functions are called
 * incorrectly.
 */
enum vpi_mode_t {
      VPI_MODE_NONE =0,
	/* The compiler is calling a register function. */
      VPI_MODE_REGISTER,
	/* The compiler is calling a compiletf function. */
      VPI_MODE_COMPILETF,
	/* The compiler is calling a calltf function. */
      VPI_MODE_CALLTF,
	/* We are in the midst of a RWSync callback. */
      VPI_MODE_RWSYNC,
	/* We are in a ROSync callback. */
      VPI_MODE_ROSYNC
};
extern vpi_mode_t vpi_mode_flag;

/*
 * This structure is the very base of a vpiHandle. Every handle
 * structure is derived from this class so that the library can
 * internally pass the derived types as pointers to one of these.
 */
class __vpiHandle {
    public:
      inline __vpiHandle() { }
	// The destructor is virtual so that dynamic types will work.
      virtual ~__vpiHandle();

      virtual int get_type_code(void) const =0;
      virtual int get_vpi_type_code(void) const { return get_type_code(); }
      virtual int interconnect_vpi_type(void) const { return 0; }
      virtual bool is_typedef_typespec(void) const { return false; }
      virtual bool is_unpacked_aggregate_net() const { return false; }
      virtual __vpiScope* class_member_declaration_scope() const { return nullptr; }
	// The net that holds this object's value, for the signal-like
	// handles (__vpiSignal, __vpiRealVar and __vpiBaseVar), or nil.
      virtual vvp_net_t*backing_net() { return 0; }
      virtual int vpi_get(int code);
      virtual int64_t vpi_get64(int code);
      virtual char* vpi_get_str(int code);

      virtual void vpi_get_value(p_vpi_value val);
      virtual vpiHandle vpi_put_value(p_vpi_value val, int flags);
      virtual vpiHandle vpi_handle(int code);
      virtual vpiHandle vpi_iterate(int code);
      virtual vpiHandle vpi_index(int idx);
      virtual unsigned vpi_inst_array_rank() const { return 0; }
      virtual vpiHandle vpi_inst_array_lookup(const PLI_INT32*, unsigned) const
      { return 0; }
      virtual void vpi_get_delays(p_vpi_delay del);
      virtual void vpi_put_delays(p_vpi_delay del);

	// Objects may have destroyer functions of their own. If so,
	// then this virtual method will return a POINTER to that
	// function. The pointer is used to "delete" the object, which
	// is why the function itself cannot be a method.
      typedef int (*free_object_fun_t)(vpiHandle);
      virtual free_object_fun_t free_object_fun(void);
};


/*
 * The vpiHandle for an iterator has this structure. The definition of
 * the methods lives in vpi_iter.c
 *
 * The args and nargs members point to the array of vpiHandle objects
 * that are to be iterated over. The next member is the index of the
 * next item to be returned by a vpi_scan.
 *
 * The free_args_flag member is true if when this iterator object is
 * released it must also free the args array.
 */
/*
 * The part every iterator object shares (IEEE 1800-2023 37.84):
 * vpi_iterate records the type of object the iterator was asked to scan,
 * which is its vpiIteratorType.
 */
struct __vpiIteratorBase : public __vpiHandle {
      int get_type_code(void) const override { return vpiIterator; }
      int vpi_get(int code) override
      { return code == vpiIteratorType ? iterator_type : vpiUndefined; }
      int iterator_type = vpiUndefined;
      vpi_frame_binding* frame_binding = nullptr;
};

struct __vpiIterator : public __vpiIteratorBase {
      __vpiIterator();
      vpiHandle vpi_handle(int code) override;
      free_object_fun_t free_object_fun(void) override;

      vpiHandle reference;
      vpiHandle *args;
      unsigned  nargs;
      unsigned  next;
      bool free_args_flag;
};

extern vpiHandle vpip_make_iterator(unsigned nargs, vpiHandle*args,
				    bool free_args_flag);

/* VPI compatibility modes (IEEE 1800-2023 36.12, Annex L). vpi/libvpi.c
   passes these numbers through vpip_routines_s, so keep their values. */
enum {
      VPIP_COMPAT_1364v1995 = 0,
      VPIP_COMPAT_1364v2001 = 1,
      VPIP_COMPAT_1364v2005 = 2,
      VPIP_COMPAT_1800v2005 = 3,
      VPIP_COMPAT_1800v2009 = 4,
      VPIP_COMPAT_1800v2012 = 5
};
extern PLI_INT32 vpip_compat_get(int mode, PLI_INT32 property, vpiHandle ref);
extern char* vpip_compat_get_str(int mode, PLI_INT32 property, vpiHandle ref);
extern vpiHandle vpip_compat_iterate(int mode, PLI_INT32 type, vpiHandle ref);

class __vpiDecConst : public __vpiHandle {
    public:
      explicit __vpiDecConst(int val =0);
      __vpiDecConst(const __vpiDecConst&that);
# if __cplusplus >= 201103L
      __vpiDecConst& operator = (const __vpiDecConst&that) = default;
# endif
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;

    public:
      inline int get_value() const { return value; }
      inline void set_value(int val) { value = val; }

    private:
      int value;
};

/* A declared range returned by vpi_iterate(vpiRange, ...). */
class __vpiRange : public __vpiHandle {
    public:
      __vpiRange() : empty(true) { }
      __vpiRange(int left, int right) : left(left), right(right) { }
      int get_type_code(void) const override { return vpiRange; }
      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;

    private:
      __vpiDecConst left;
      __vpiDecConst right;
      const bool empty = false;
};

extern vpiHandle vpip_make_range(int left, int right);
extern vpiHandle vpip_iterate_interconnect_indices(vpiHandle obj);

/* Build runtime handles for built-in scalar and packed vector typespecs. */
extern vpiHandle vpip_make_builtin_typespec(int type_code);
extern vpiHandle vpip_parse_vartype_text(const char* text, unsigned* width,
						 bool* missing);
extern vpiHandle vpip_make_vector_typespec(int type_code, int left, int right,
                                           bool signed_flag);

/*
 * This represents callback handles. There are some private types that
 * are defined and used in vpi_callback.cc. The __vpiCallback are
 * always used in association with vvp_vpi_callback objects.
 */
struct __vpiCallback : public __vpiHandle {
      __vpiCallback();
      ~__vpiCallback() override;
      int get_type_code(void) const override;
      virtual PLI_INT32 remove();

	// Used for listing callbacks.
      struct __vpiCallback*next;

	// user supplied callback data
      struct t_cb_data cb_data;
};

class value_callback : public __vpiCallback {
    public:
      explicit value_callback(p_cb_data data);
	// Return true if the callback really is ready to be called
      virtual bool test_value_callback_ready(void);

    public:
	// user supplied callback data
      struct t_vpi_time cb_time;
      struct t_vpi_value cb_value;
      bool force_range_valid = false;
      unsigned force_base = 0;
      unsigned force_width = 0;
};

struct fsm_state_coverage {
      std::map<std::string, bool> states;
      size_t hits = 0;
      bool enabled = true;
};

extern void vpip_add_fsm_state_coverage(__vpiScope*scope,
                                      vvp_vpi_callback*filter,
                                      bool has_initializer,
                                      std::map<std::string, bool> states);
extern int vpip_fsm_coverage(int op, bool hierarchy, vpiHandle instance,
                            const char*definition, int*available = nullptr);

extern void callback_execute(struct __vpiCallback*cur);
/* Run the cbTchkViolation callbacks for a violation of tchk. */
extern void vpip_tchk_violation(vpiHandle tchk);

struct __vpiSystemTime : public __vpiHandle {
      __vpiSystemTime();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char*vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_handle(int code) override;

      __vpiScope*scope;
};

struct __vpiScopedTime : public __vpiSystemTime {
      __vpiScopedTime();
      char*vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
};
struct __vpiScopedSTime : public __vpiSystemTime {
      __vpiScopedSTime();
      int vpi_get(int code) override;
      char*vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
};
struct __vpiScopedRealtime : public __vpiSystemTime {
      __vpiScopedRealtime();
      int vpi_get(int code) override;
      char*vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
};

/*
 * Scopes are created by .scope statements in the source. These
 * objects hold the items and properties that are knowingly bound to a
 * scope.
 */
class __vpiScope : public __vpiHandle {

    public:
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;

    public:
	// Return the BASE name of the scope. This does not include
	// any of the parent hierarchy.
      inline const char*scope_name() const { return name_; }

      inline const char*scope_def_name() const { return tname_; }
      virtual const char*coverage_definition_key() const { return tname_; }
	// TRUE if this is an automatic func/task/block
      inline bool is_automatic() const { return is_automatic_; }
	// TRUE if this scope owns activation contexts. This is normally the
	// same as automatic lifetime, but a static subroutine with explicitly
	// automatic locals owns contexts only for those locals.
      inline bool has_automatic_context() const
	{ return is_automatic_ || owns_automatic_context_; }
      inline void set_owns_automatic_context()
	{ owns_automatic_context_ = true; }
	// TRUE if this automatic begin/fork scope is collapsed into the
	// enclosing activation frame (".shared" scope types): its
	// automatic locals get context indices in the frame-owning
	// ancestor scope and no %alloc/%free is emitted for it.
      inline bool shares_parent_frame() const { return shares_parent_frame_; }
      inline void set_shares_parent_frame() { shares_parent_frame_ = true; }

    public:
      __vpiScope *scope;
      bool randsequence_production = false;
      unsigned file_idx;
      unsigned lineno;
      unsigned def_file_idx;
      unsigned def_lineno;
      bool is_cell;
      bool toggle_coverage_unavailable = false;
	/* The scope has a system time of its own. */
      __vpiScopedTime scoped_time;
      struct __vpiScopedSTime scoped_stime;
      struct __vpiScopedRealtime scoped_realtime;
	/* Module-array element index, when this scope is an array member. */
      bool has_module_array_index_;
      __vpiDecConst module_array_index_;
	/* Keep an array of internal scope items. */
      std::vector<class __vpiHandle*> intern;
	/* Source statement tree exposed by vpiStmt for tasks/functions. */
      vpiHandle statement_root;
	/* Source loop body exposed by vpiStmt on a declaring for scope. */
      class __vpiStmtNode*loop_body = nullptr;
      bool attach_loop_body(class __vpiStmtNode*body);
      std::vector<vpiHandle> statement_nodes;
      std::map<uint64_t, vpiHandle> statement_node_by_id;
      std::vector<vpiHandle> property_specs;
	/* Set of types */
      std::map<std::string,class_type*> classes;
        /* Keep an array of items to be automatically allocated */
      struct automatic_hooks_s**item;
      unsigned nitem;
        /* Keep a list of live contexts. */
      vvp_context_t live_contexts;
        /* Keep a list of freed contexts. */
      vvp_context_t free_contexts;
	/* Keep a list of threads in the scope. */
      std::set<vthread_t> threads;
	/* Lazily initialized RNG stream for source static procedures
	   owned by this instance. */
      uint64_t source_static_rng_state = 0;
      bool source_static_rng_initialized = false;
      signed int time_units :8;
      signed int time_precision :8;
      int join_type = vpiUndefined;
      int access_type = vpiUndefined;
      int dpi_pure = 0;
      int dpi_context = 0;
      int dpi_cstr = vpiUndefined;
      const char*dpi_c_identifier = 0;
      std::vector<std::pair<const char*, const char*> > imports;

    protected:
      __vpiScope(const char*nam, const char*tnam, bool is_auto_flag =false);

    private:
	/* The scope has a name. */
      const char*name_;
      const char*tname_;
	/* the scope may be "automatic" */
      bool is_automatic_;
	/* Static mixed-lifetime scope (task/function/begin/fork ".ctx")
	   ownership. This does not affect vpiAutomatic or inherited
	   declaration lifetime. */
      bool owns_automatic_context_ = false;
	/* automatic begin/fork scopes collapsed into the enclosing
	   frame (see shares_parent_frame()) */
      bool shares_parent_frame_ = false;
};

/* An elaborated source statement. Statement code addresses are side-table
   entries used by cbStmt dispatch; they do not occupy VVP instructions. */
class __vpiStmtNode : public __vpiHandle {
    public:
      __vpiStmtNode(int type, const char*name, __vpiScope*scope, int blocking);
      ~__vpiStmtNode() override;
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      bool add_child(__vpiStmtNode*child);
      bool attach_expect(__vpiStmtNode*pass, __vpiStmtNode*fail,
			 unsigned line, const char*file);
      bool attach_expect_spec(vpiHandle spec);
      bool attach_condition(char*symbol, vpiHandle expr);
      bool attach_operand(uint64_t code, char*symbol, vpiHandle expr);
      bool attach_repeat(char*symbol, vpiHandle expr);
      bool attach_repeat_control(vpiHandle control);
	/* IEEE 1800-2017 37.64/37.68/37.73 and 2023 37.66/37.70/37.75: the
	   source body of a repeat, forever, while or do-while statement. */
      bool attach_body(__vpiStmtNode*child);
      int stmt_type() const { return type_; }

      __vpiScope*scope_;
      std::vector<struct vvp_code_s*> code_addresses_;
    private:
      int type_;
      int blocking_;
      const char*name_;
      __vpiStmtNode*parent_;
      std::vector<__vpiStmtNode*> children_;
      vpiHandle condition_ = nullptr;
      bool has_condition_ = false;
      struct Expect {
	    vpiHandle pass;
	    vpiHandle fail;
	    unsigned line;
	    std::string file;
	    vpiHandle spec;
      };
      std::unique_ptr<Expect> expect_;
      /* .vpi_3042_operand LHS/RHS relation handles (IEEE 1800 37.62) */
      vpiHandle lhs_ = nullptr;
      vpiHandle rhs_ = nullptr;
      bool has_lhs_ = false;
      bool has_rhs_ = false;
      bool has_repeat_ = false;
      vpiHandle repeat_count_ = nullptr;
      vpiHandle repeat_control_ = nullptr;
      __vpiStmtNode*body_ = nullptr;
};

/* Deferred-report selectors use module/cell hierarchy depth, not the number
   of lexical scope components in a VPI full name. */
extern bool vpip_deferred_assert_scope_matches(__vpiScope*scope,
					       const char*selector,
					       int levels);
/* IEEE 1800-2023 39.4.1: run the assertion system callbacks for reason. */
extern void vpip_fire_assertion_sys_cb(PLI_INT32 reason);
/* IEEE 1800-2023 39.5.1: vpi_control(vpiAssertionSys*, scope); a NULL
   scope means every assertion. Returns 1 when the operation was applied. */
/* IEEE 1800-2017/2023 39.5.2 pass/fail action controls: 633/634 disable and
   enable both pass actions, 635/636 disable and enable the fail action. */
extern PLI_INT32 vpip_assertion_action_control(PLI_INT32 operation,
					       vpiHandle assertion);
/* IEEE 1800-2017/2023 39.5.2 exact-statement pass controls: 637 disables the
   vacuous pass action, 638 enables the nonvacuous pass action, for one
   assertion statement. */
extern PLI_INT32 vpip_assertion_exact_control(PLI_INT32 operation,
					     vpiHandle assertion);
extern PLI_INT32 vpip_assertion_sys_control(PLI_INT32 operation,
					    vpiHandle scope);
extern PLI_INT32 vpip_assertion_enable_control(vpiHandle assertion, bool enable);
extern PLI_INT32 vpip_assertion_lock_control(PLI_INT32 operation,
					     vpiHandle assertion);
/* IEEE 1800-2023 16.14.6 procedural concurrent assertions: a pending
   instance sits on the deferred assertion queue with this bit in its source
   id; the rest is the front end's procedural assertion id. The bit sits
   above every 32-bit deferred source id, so it must be a 64-bit constant:
   `1UL << 40' is undefined where long is 32 bits (LLP64 Windows). */
#define VPIP_PROC_ASSERT_SOURCE (UINT64_C(1) << 40)
extern bool vpip_proc_assert_may_queue(PLI_INT32 pid, __vpiScope*scope);
extern void vpip_proc_assert_matured(PLI_INT32 pid, __vpiScope*scope,
				     const std::vector<vvp_vector4_t>&saved);
extern void vpip_cancel_proc_asserts(PLI_INT32 pid, __vpiScope*module_scope);
/* IEEE 1800-2023 20.11: may a matured deferred report run its action? */
extern PLI_INT32 vpip_violation_state(vpiHandle scope, int type, int what);
extern bool vpip_deferred_action_enabled(unsigned long source_id,
					 __vpiScope*scope, unsigned result);

/* Function return values are carried on the function-call stack and do not
   have a regular signal object in the runtime hierarchy. This handle exposes
   their declaration metadata through the VPI vpiReturn relation. */
class __vpiFunctionReturn : public __vpiHandle {
    public:
      __vpiFunctionReturn(__vpiScope*scope, int func_type, unsigned width,
                          bool is_2state);
      int get_type_code(void) const override { return type_code_; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;

    private:
      __vpiScope*scope_;
      int type_code_;
      unsigned width_;
      bool signed_;
};

class vpiScopeFunction  : public __vpiScope {
    public:
      inline vpiScopeFunction(const char*nam, const char*tnam,
			      bool auto_flag, int func_type, unsigned func_wid, vvp_bit4_t func_init_val)
      : __vpiScope(nam,tnam, auto_flag), func_type_(func_type), func_wid_(func_wid), func_init_val_(func_init_val),
	return_var_(this, func_type, func_wid, func_init_val == BIT4_0)
      { }

      int get_type_code(void) const override { return vpiFunction; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiFuncType:
		  return func_type_;
		case vpiSize:
		  return return_var_.vpi_get(vpiSize);
		default:
		  return __vpiScope::vpi_get(code);
	    }
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == 666) return &return_var_;
	    return __vpiScope::vpi_handle(code);
      }

    public:
      inline unsigned get_func_width(void) const { return func_wid_; }
      inline vvp_bit4_t get_func_init_val(void) const { return func_init_val_; }

    private:
      int func_type_;
      unsigned func_wid_;
      vvp_bit4_t func_init_val_;
      __vpiFunctionReturn return_var_;
};

extern __vpiScope* vpip_peek_current_scope(void);
extern void vpip_attach_to_scope(__vpiScope*scope, vpiHandle obj);
extern void vpip_attach_to_current_scope(vpiHandle obj);
extern void vpip_init_toggle_coverage();
extern int vpip_toggle_signal_property(const struct __vpiSignal*signal, int code);
/* The error state behind vpi_chk_error() (IEEE 1800-2023 38.2), and the
   cbPLIError/cbError callbacks it runs (38.36.3). */
extern void vpip_clear_error(void);
extern void vpip_set_error(PLI_INT32 level, const char*message);
extern void vpip_run_error_callbacks(s_vpi_error_info& last_error);
/* cbSignal (IEEE 1800-2023 38.36.3): the trapped signals and the
   callbacks run at the scheduler's next safe point. */
extern bool vpip_signal_trapped(int signum);
extern void vpip_note_signal(int signum);
extern bool vpip_signal_pending(void);
extern void vpip_run_signal_callbacks(void);
extern "C" void signals_handler(int signum);
/* Continuous assignment objects (IEEE 1800-2023 37.47). */
extern vpiHandle vpip_make_contassign(int flags, int str0, int str1,
				      unsigned file_idx, unsigned lineno,
				      unsigned argc, vpiHandle*argv);
extern void vpip_contassign_set_driver(vpiHandle ref, vvp_net_t*net);
extern const std::vector<vpiHandle>* vpip_primitive_terms(vpiHandle ref);
extern vpiHandle vpip_primitive_term_net(vpiHandle ref, unsigned&base);
extern vpiPortInfo* vpip_find_scope_port(__vpiScope*scope, uint64_t index);
/* vpiDriver, vpiLoad, vpiLocalDriver and vpiLocalLoad of a net, variable,
   bit, array or array word (37.16, 37.21); nil for any other code. */
extern vpiHandle vpip_conn_iterate(int code, vpiHandle ref);
/* The array and canonical word a constant array word handle names. */
extern bool vpip_array_word_of(vpiHandle ref, vpiHandle&array, unsigned&word);
/* The canonical VPI word object, for a constant addressed-word operand. */
extern vpiHandle vpip_array_word_handle(vpiHandle ref);
/* The operands of a lazily evaluated operation (.vpi_expr). */
extern bool vpip_lazy_expr_operands(vpiHandle ref, unsigned&nops,
				    vpiHandle*&ops);
extern bool vpip_lazy_expr_ready(vpiHandle ref);
extern bool vpip_contassign_add_callback(vpiHandle ref,
					 class value_callback*cb);
extern vpiHandle vpip_make_param_assign(__vpiScope*scope,
					       vpiHandle lhs, vpiHandle rhs);
extern __vpiScope* vpip_peek_context_scope(void);
extern unsigned vpip_add_item_to_context(automatic_hooks_s*item,
                                         __vpiScope*scope);
extern vpiHandle vpip_make_root_iterator(int type_code);

extern void compile_stmt_cov_owner(uint64_t enabled);
extern void compile_stmt_cov_point(uint64_t ordinal);
extern void compile_stmt_cov_at(uint64_t ordinal);
extern bool vpip_stmt_coverage_active;
struct vvp_code_s;
extern void vpip_record_stmt_coverage(vvp_code_s* code);
extern vpiHandle vpip_make_class_defn_iterator();
extern vpiHandle vpip_declared_class_typespec(const class_type*type);
/* M12: iterator over all covergroup types (vpi_iterate(vpiCovergroup, 0)). */
extern vpiHandle vpip_make_covergroup_iterator(void);
/* M12B: iterator over all registered assertions (vpi_iterate(vpiAssertion, 0)). */
extern vpiHandle vpip_make_assertion_iterator(void);
/* 39.4.2: every top-level vpiPropertyInst or vpiSequenceInst. */
extern vpiHandle vpip_make_assertion_inst_iterator(int type);
/* Simple immediate-assertion identities registered while the VVP image is
   linked, before VPI start-of-simulation callbacks run. */
extern void vpip_register_immediate_assertion(PLI_INT32 source_id,
					      const char*name,
					      const char*file,
					      PLI_INT32 line,
					      PLI_INT32 assertion_kind,
					      PLI_INT32 start_line,
					      PLI_INT32 start_column,
					      PLI_INT32 end_line,
					      PLI_INT32 end_column,
					      vpiHandle scope);
/* Deferred-immediate assertions register while the VVP image is linked. */
extern void vpip_register_deferred_assertion(unsigned long source_id,
					     unsigned assertion_kind,
					     unsigned file_idx,
					     unsigned line,
					     vpiHandle scope,
					     bool is_final,
					     PLI_INT32 start_line,
					     PLI_INT32 start_column,
					     PLI_INT32 end_line,
					     PLI_INT32 end_column);
extern void vpip_cancel_deferred_assertion(unsigned long source_id,
					   vpiHandle scope);
extern void vpip_deferred_assertion_report(unsigned long source_id,
					   PLI_INT32 reason,
					   vpiHandle scope);
extern PLI_INT32 vpip_reset_assertion(vpiHandle assertion);
/* IEEE 1800-2023 39.5.2 vpiAssertionEnableStep/DisableStep for the attempt
   of `assertion' that starts at *start. Returns 1 when the call applies. */
extern PLI_INT32 vpip_assertion_step_control(vpiHandle assertion,
					     const s_vpi_time*start,
					     bool enable, PLI_INT32 mode);
extern void vpip_make_root_iterator(class __vpiHandle**&table,
				    unsigned&ntable);

/*
 * Signals include the variable types (reg, integer, time) and are
 * distinguished by the vpiType code. They also have a parent scope,
 * a declared name and declaration indices.
 */
struct __vpiSignal : public __vpiHandle {
      vvp_net_t*backing_net() override { return node; }
      int vpi_get(int code) override;
      int get_vpi_type_code(void) const override;
      int interconnect_vpi_type(void) const override;
      int64_t vpi_get64(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int idx) override;

    public:
      unsigned width() const;
      vpiHandle get_index(int index);
      void set_source_location(unsigned file_idx, unsigned lineno)
      { source_file_idx = file_idx; source_lineno = lineno;
        has_source_location = true; }
      unsigned get_source_lineno() const
      { return has_source_location ? source_lineno : 0; }
      unsigned get_source_file_idx() const
      { return source_file_idx; }
      bool has_source_loc() const { return has_source_location; }
      void get_bit_value(const struct __vpiBit*bit, p_vpi_value vp);
      vpiHandle put_bit_value(struct __vpiBit*bit, p_vpi_value vp, int flags);
      void make_bits();

      struct __vpiBit*bits;

      struct packed_range_t {
            int left;
            int right;

            uint64_t width() const
            {
                  int64_t diff = static_cast<int64_t>(left) - right;
                  return (diff < 0 ? -diff : diff) + 1;
            }
      };
      std::vector<packed_range_t> declared_packed_ranges;
      std::vector<packed_range_t> packed_ranges;
      std::vector<vpiHandle> packed_children;
	/* Built-in unpacked-struct aggregate parent/member relations. */
      __vpiSignal* aggregate_parent = nullptr;
      const char* aggregate_name = nullptr;
      bool aggregate_struct_net = false;
      std::vector<vpiHandle> aggregate_children;
      std::vector<const char*> aggregate_member_names;
      bool is_unpacked_aggregate_net() const override
      { return aggregate_struct_net; }
      unsigned packed_depth = 0;
      unsigned packed_base_width = 0;
      unsigned value_base = 0;
      unsigned value_width = 0;
      vpiHandle packed_parent = nullptr;
      __vpiSignal* packed_view_parent = nullptr;
	/* A member view of a tagged union enforces its discriminant before
	   reading or writing the payload. */
      __vpiSignal* tagged_parent = nullptr;
      unsigned tagged_member_index = 0;
      unsigned tagged_payload_width = 0;
      unsigned tagged_tag_width = 0;
      __vpiDecConst packed_index;
      bool has_packed_index = false;
	/* The enum or packed struct/union type (.vartype), or null. */
      vpiHandle typespec = nullptr;
	/* Connected leaf typespecs of an explicitly shaped interconnect,
	   keyed by the canonical bit offset inside the declaration word. */
      std::map<unsigned,vpiHandle> interconnect_leaf_types;
      std::map<unsigned,vpiHandle>* interconnect_leaf_types_owner = nullptr;

    public:
      union { // The scope or parent array that contains me.
	    vpiHandle parent;
	    __vpiScope* scope;
      } within;
      union { // The name of this reg/net, or the index for array words.
            const char*name;
            vpiHandle index;
      } id;
	/* The indices that define the width and access offset. */
      __vpiDecConst msb, lsb;
	/* Flags */
      unsigned signed_flag  : 1;
      unsigned is_netarray  : 1; // This is word of a net array
	/* Effective declared storage lifetime. This can differ from the
	   lexical scope for an explicit static/automatic declaration. */
      unsigned automatic_storage : 1;
      bool is_interconnect = false;
      unsigned interconnect_packed_rank = 0;
      unsigned array_word_addr = 0;
	/* The source declaration used for VPI vpiFile/vpiLineNo. */
      unsigned source_file_idx = 0;
      unsigned source_lineno = 0;
      bool has_source_location = false;
      bool toggle_coverage_declaration = false;
      vvp_toggle_point*toggle_point = nullptr;
      signed char charge_strength = vpiUndefined;
	// IEEE 1800-2017/2023 37.16: declared built-in net kind, or vpiWire
	// for a net that carries no more specific declaration.
      signed char declared_net_type = vpiWire;
	/* The represented value is here. */
      vvp_net_t*node;

    public:
      static void*operator new(std::size_t size);
      static void operator delete(void*); // not implemented
    protected:
      inline __vpiSignal() : bits(NULL) { }
    private: // Not implemented
      static void*operator new[] (std::size_t size);
      static void operator delete[](void*);
};
extern void vpip_trim_packed_base_dimension(__vpiSignal*sig);
extern unsigned vpip_size(__vpiSignal *sig);
extern __vpiScope* vpip_scope(__vpiSignal*sig);
extern vpiHandle vpip_wrap_refobj(vpiHandle formal);
extern vpiHandle vpip_wrap_decl_refobj(vpiHandle decl);
extern vpiHandle vpip_lexical_vif_iter(vpiHandle defn);
extern vpiHandle vpip_find_signal_by_net(vvp_net_t*net);
extern vpiHandle vpip_make_unpacked_struct_net(__vpiScope*scope,
                                               const char*name, unsigned count);
extern vpiHandle vpip_unpacked_struct_member_by_name(vpiHandle base,
                                                     const char*name);

extern vpiHandle vpip_make_int2(const char*name, int msb, int lsb,
                               bool signed_flag, vvp_net_t*vec,
                               bool automatic_storage);
extern vpiHandle vpip_make_int4(const char*name, int msb, int lsb,
                               vvp_net_t*vec, bool automatic_storage);
extern vpiHandle vpip_make_var4(const char*name, int msb, int lsb,
                               bool signed_flag, vvp_net_t*net,
                               bool automatic_storage);
extern vpiHandle vpip_make_time_var(const char*name, int msb, int lsb,
                                   vvp_net_t*net, bool automatic_storage);
extern vpiHandle vpip_make_net4(__vpiScope*scope,
				const char*name, int msb, int lsb,
				bool signed_flag, vvp_net_t*node);

/*
 * This is used to represent a bit in a net/reg.
 */
struct __vpiBit {
      struct as_bit_t : public __vpiHandle {
	    int get_type_code(void) const;
	    int vpi_get(int code);
	    char* vpi_get_str(int code);
	    void vpi_get_value(p_vpi_value val);
	    vpiHandle vpi_put_value(p_vpi_value val, int flags);
	    vpiHandle vpi_handle(int code);
	vpiHandle vpi_iterate(int code);
      } as_bit;

      vpiHandle index;

      union {
	    struct __vpiSignal*parent;
	    struct __vpiBit*bit0;
      };

      inline unsigned get_norm_index() const { return this - bit0; }
      inline struct __vpiSignal*get_parent() const {return (bit0 - 1)->parent; }
      int get_index(void) const;
};

class vpiPortBitInfo;

struct vpiPortComponentInfo {
      vpiPortComponentInfo();
      ~vpiPortComponentInfo();

      unsigned index;
      unsigned width;
      const char *name;
      int left;
      int right;
      unsigned fixture_width;
      unsigned fixture_base;
      unsigned fixture_drivers;
      vvp_net_t *fixture_ref;
      vpiHandle fixture_handle;
      unsigned dut_width;
      unsigned dut_drivers;
      vvp_net_t *dut_ref;
      vpiHandle dut_handle;
      class vvp_island_port*evcd_endpoint = nullptr;
      unsigned evcd_base = 0;
};

class vpiPortInfo  : public __vpiHandle {
    public:
      vpiPortInfo( __vpiScope *parent,
                    unsigned index,
                    int vpi_direction,
                    int vpi_port_type,
                    unsigned width,
                    const char *name,
                    char* buffer );
      ~vpiPortInfo() override;

      int get_type_code(void) const override { return vpiPort; }
      int get_direction(void) { return direction_; }
      unsigned get_index(void) { return index_; }
      int get_width(void) { return width_; }
      void add_port_bit(vpiPortBitInfo* port_bit) { port_bits_.push_back(port_bit); }
      void add_evcd_component(vpiPortComponentInfo*component)
      { evcd_components_.push_back(component); }

      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vvp_net_t* get_port(void) const { return ref_; }
      vpiHandle vpi_iterate(int code) override;

      std::vector<vpiPortBitInfo*> port_bits_;
      std::vector<vpiPortComponentInfo*> evcd_components_;

	/* The actual connected to this port (vpiHighConn), resolved in
	   place after construction; argc 0 when it is unconnected. */
      unsigned high_argc_ = 0;
      vpiHandle*high_argv_ = nullptr;
	/* For an interface port: the interface instance it is bound to
	   (resolved in place), then the selected modport's name as a
	   string constant (if any), and its two vpiRefObj connections. */
      unsigned iface_argc_ = 0;
      vpiHandle*iface_argv_ = nullptr;
      vpiHandle iface_refs_[2] = { nullptr, nullptr };
      __vpiScope*parent_scope(void) const { return parent_; }
	/* A port expression formal (vpiLowConn), resolved in place. */
      unsigned low_argc_ = 0;
      vpiHandle*low_argv_ = nullptr;

    private:
      vpiHandle low_conn_(void);
      __vpiScope *parent_;
      unsigned  index_;
      int       direction_;
      int       vpi_port_type_;
      unsigned  width_;
      const char *name_;
      vvp_net_t *ref_;
};

class vpiPortBitInfo  : public __vpiHandle {
    public:
      vpiPortBitInfo(vpiPortInfo *parent,
                     unsigned bit);
      ~vpiPortBitInfo() override;

      int get_type_code(void) const override { return vpiPortBit; }
      unsigned get_bit(void) const { return bit_; }

      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;

    private:
      vpiPortInfo *parent_;
      unsigned bit_;
};

/*
 * This is used by system calls to represent a bit/part select of
 * a simple variable or constant array word.
 */
struct __vpiPV : public __vpiHandle {
      __vpiPV();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;

      vpiHandle parent;
      vpiHandle typespec = nullptr;
      vvp_net_t*net;
      vpiHandle sbase;
      vpiHandle base_expr;
      vpiHandle width_expr;
      int64_t tbase;
      unsigned width;
      bool indexed;
      bool own_base_expr;
};
extern vpiHandle vpip_make_PV(char*name, int64_t base, int width);
extern vpiHandle vpip_make_PV(char*name, char*symbol, int width);
extern vpiHandle vpip_make_PV(char*name, vpiHandle handle, int width);
extern vpiHandle vpip_make_PV(char*name, int64_t base, int width,
                              bool indexed);
extern vpiHandle vpip_make_PV(char*name, char*symbol, int width,
                              bool indexed);
extern vpiHandle vpip_make_PV(char*name, vpiHandle handle, int width,
                              bool indexed);

struct __vpiModPathTerm : public __vpiHandle {
      __vpiModPathTerm();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;

      vpiHandle expr;
	/* The value returned by vpi_get(vpiEdge, ...); */
      int edge;
};

struct __vpiModPath;

struct __vpiModPathSrc : public __vpiHandle {
      __vpiModPathSrc();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int idx) override;
      void vpi_get_delays(p_vpi_delay del) override;
      void vpi_put_delays(p_vpi_delay del) override;
      free_object_fun_t free_object_fun(void) override;

      struct __vpiModPath *dest;
      int   type;
      bool ifnone;
      std::string condition_text;

	/* This is the input expression for this modpath. */
      struct __vpiModPathTerm path_term_in;

	/* This is the input net for the modpath. signals on this net
	   are used to determine the modpath. They are *not* propagated
	   anywhere. */
      vvp_net_t *net;
} ;


struct __vpiDelayDevice;

struct __vpiDelayTerm : public __vpiHandle {
      __vpiDelayTerm(__vpiDelayDevice*device, bool input);
      int get_type_code(void) const override { return vpiDelayTerm; }
      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      void vpi_get_value(p_vpi_value val) override;

    private:
      __vpiDelayDevice*device_;
      bool input_;
};

struct __vpiDelayDevice : public __vpiHandle {
      __vpiDelayDevice(__vpiScope*scope, int delay_type);
      int get_type_code(void) const override { return vpiDelayDevice; }
      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;
      virtual const vvp_vector4_t& term_value(bool input) const = 0;
      virtual vpiHandle term_iterate(bool input, int code) = 0;

      __vpiScope*const scope;
      __vpiDelayTerm delay_term_in;
      __vpiDelayTerm delay_term_out;

    private:
      const int delay_type_;
};

/* A .modpath destination stage is one delay device shared by its
   timing-selection probes (the individual vpiModPath handles). */
struct __vpiModPath : public __vpiDelayDevice {
      __vpiModPath(__vpiScope*scope, class vvp_fun_modpath*modpath);
      const vvp_vector4_t& term_value(bool input) const override;
      vpiHandle term_iterate(bool input, int code) override;

	/* The sources, in .modpath record order (for .pathexpr). */
      std::vector<struct __vpiModPathSrc*> srcs;

      class vvp_fun_modpath*modpath;

      /* The source object or named net at a stage boundary, with its
         corresponding canonical range in the stage's vector. */
      struct connection {
	    vpiHandle obj;
	    unsigned base, width, net_base;
	    bool output;
      };
      std::vector<connection> connections;
      struct __vpiModPathTerm path_term_out;
};


/*
 * The Function is used to create the vpiHandle
 * for vpiModPath && vpiModPathIn objects
 */

/* A specparam of scope changed at run time (SDF LABEL, IEEE 1800 32.4.3):
   re-evaluate the path delays of that scope that use specparams. */
extern void vpip_specparam_changed(__vpiScope*scope);

extern struct __vpiModPathSrc* vpip_make_modpath_src(struct __vpiModPath*path,
                                                     vvp_net_t *net) ;

/*
 *
 * The vpiInterModPath vpiHandle will define
 * a vpiInterModPath of record .intermodpath as defined
 * in the IEEE 1364
 *
 */

struct __vpiInterModPath : public __vpiHandle {
      explicit __vpiInterModPath(bool stage_owned = false);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      void vpi_get_delays(p_vpi_delay del) override;
      void vpi_put_delays(p_vpi_delay del) override;
      free_object_fun_t free_object_fun(void) override;

      __vpiScope   *scope ;

      class vvp_fun_intermodpath*intermodpath;

      vvp_net_t *net;

      vpiPortInfo* port1;
      vpiPortInfo* port2;

    private:
      const bool stage_owned_;
};

/* The device and its handles belong to the one inserted delay stage. */
struct __vpiInterModPathDelay : public __vpiDelayDevice {
      __vpiInterModPathDelay(vvp_net_t*net, vvp_fun_intermodpath*fun,
			    vpiPortInfo*source, vpiPortInfo*load);
      const vvp_vector4_t& term_value(bool input) const override;
      vpiHandle term_iterate(bool input, int code) override;

      __vpiInterModPath path;
      const vpiHandle actual;
      const vpiHandle formal;
};

extern void vpip_index_intermodpath(__vpiInterModPathDelay*device);
extern void vpip_attach_contassign_delay(class vvp_fun_delay*fun);

/*
 * The Function is used to create the vpiHandle
 * for vpiInterModPath
 */

extern struct __vpiInterModPath* vpip_make_intermodpath(vvp_net_t *net, vpiPortInfo* port1, vpiPortInfo* port2);
extern "C" vpiHandle vpip_interconnect_ports_connected(vpiHandle source,
                                                       vpiHandle load,
                                                       bool point_to_point);
extern "C" bool vpip_interconnect_port_uses_part_select(vpiHandle port);
extern "C" bool vpip_interconnect_through_net(vpiHandle net,
                                               vpiHandle load);
extern "C" vpiHandle vpip_interconnect_net_to_load(vpiHandle net,
                                                   vpiHandle load);

/* Reset the bounded loader-side accounting for .port_info/evcd records. */
extern void vpip_reset_port_info_evcd_budget(void);

/*
 * These methods support the vpi creation of events. The name string
 * passed in will be saved, so the caller must allocate it (or not
 * free it) after it is handed to this function.
 */
class __vpiNamedEvent : public __vpiHandle {

    public:
      __vpiNamedEvent(__vpiScope*scope, const char*name,
		      bool automatic_storage);
      __vpiNamedEvent(__vpiScope*scope, const char*name,
                      bool automatic_storage, unsigned array_base,
                      int array_msb, int array_lsb, unsigned array_count);
      ~__vpiNamedEvent() override;

      __vpiNamedEvent(const __vpiNamedEvent&) = delete;
      __vpiNamedEvent& operator=(const __vpiNamedEvent&) = delete;

      int get_type_code(void) const override;
      __vpiScope*get_scope(void) const { return scope_; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int index) override;

      inline void add_vpi_callback(__vpiCallback*cb)
      { cb->next = callbacks_;
	callbacks_ = cb;
      }

      void run_vpi_callbacks(void);

	/* The functor, used for %set operations. */
      vvp_net_t*funct;

    private:
	/* base name of the event object */
      const char*name_;
	/* Parent scope of this object. */
      __vpiScope*scope_;
	/* Effective declared storage lifetime, which can override scope_. */
      bool automatic_storage_;
	/* Array metadata is present only on a vpiNamedEventArray handle. */
      bool is_array_ = false;
      bool is_array_member_ = false;
      unsigned array_base_ = 0;
      unsigned array_offset_ = 0;
      int array_msb_ = 0;
      int array_lsb_ = 0;
      unsigned array_count_ = 0;
      __vpiDecConst index_value_;
      std::vector<__vpiNamedEvent*> array_members_;
	/* List of callbacks interested in this event. */
      __vpiCallback*callbacks_;
};

extern vpiHandle vpip_make_named_event(const char*name, vvp_net_t*f,
			       bool automatic_storage);
extern vpiHandle vpip_make_named_event_array(const char*name,
                                             unsigned array_base,
                                             int array_msb, int array_lsb,
                                             unsigned array_count,
                                             bool automatic_storage);
extern vpiHandle vpip_make_process_handle(vthread_t thread);

/*
 * Memory is an array of bits that is accessible in N-bit chunks, with
 * N being the width of a word. The memory word handle just points
 * back to the memory and uses an index to identify its position in
 * the memory.
 */

extern bool is_net_array(vpiHandle obj);

/*
 * These are the various variable types.
 */
struct __vpiRealVar : public __vpiHandle {
      __vpiRealVar();
      vvp_net_t*backing_net() override { return net; }
      int get_type_code(void) const override;
      int interconnect_vpi_type(void) const override
      { return is_interconnect ? vpiInterconnectNet : 0; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;

      union { // The scope or parent array that contains me.
	    vpiHandle parent;
	    __vpiScope* scope;
      } within;
	/* The name of this variable, or the index for array words. */
      union {
            const char*name;
            vpiHandle index;
      } id;
      unsigned is_netarray  : 1; // This is word of a net array
      unsigned is_wire      : 1; // This is a wire, not a variable
      unsigned automatic_storage : 1;
      bool is_interconnect = false;
      unsigned array_word_addr = 0;
      vvp_net_t*net;
};

extern __vpiScope* vpip_scope(__vpiRealVar*sig);
extern vpiHandle vpip_make_real_var(const char*name, vvp_net_t*net,
                                    bool automatic_storage);
extern vpiHandle vpip_make_real_net(__vpiScope*scope,
				    const char*name, vvp_net_t*net);

class __vpiBaseVar : public __vpiHandle {

    public:
      __vpiBaseVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                   bool automatic_storage = false);
#ifdef CHECK_WITH_VALGRIND
      ~__vpiBaseVar() override;
#endif
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;

      inline vvp_net_t* get_net() const { return net_; }
      inline bool automatic_storage() const { return automatic_storage_; }
      vvp_net_t*backing_net() override { return net_; }

    protected:
      __vpiScope* scope_;
      const char*name_;

    private:
      vvp_net_t*net_;
      bool automatic_storage_;
};

class __vpiStringVar : public __vpiBaseVar {

    public:
      __vpiStringVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                     bool automatic_storage);

      int get_type_code(void) const override;
      int vpi_get(int code) override;
      vpiHandle vpi_handle(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
};

extern vpiHandle vpip_make_string_var(const char*name, vvp_net_t*net,
                                      bool automatic_storage);

struct __vpiArrayBase {
      __vpiArrayBase() : vals_words(NULL), vals_words_capacity(0) {}
      virtual ~__vpiArrayBase() {}

      virtual unsigned get_size(void) const = 0;
      virtual vpiHandle get_left_range() = 0;
      virtual vpiHandle get_right_range() = 0;
      virtual __vpiScope*get_scope() const = 0;

      virtual int get_word_size() const = 0;
      virtual int get_word_has_actual() { return 0; }
      virtual vpiHandle get_word_prefix() { return 0; }
      virtual char*get_word_str(struct __vpiArrayWord*word, int code) = 0;
      virtual void get_word_value(struct __vpiArrayWord*word, p_vpi_value vp) = 0;
      virtual void put_word_value(struct __vpiArrayWord*word, p_vpi_value vp,
                                    int flags) = 0;
      virtual vpiHandle get_iter_index(struct __vpiArrayIterator*iter, int idx) = 0;
      virtual vvp_fun_signal_base*get_callback_functor() const { return 0; }
	// Convert the canonical zero-based storage word to its declared
	// unpacked index. Dynamic containers use the zero-based default;
	// fixed arrays and fixed class-member views override it.
      virtual int get_word_declared_index(unsigned idx) const
	{ return (int)idx; }
	// The word's vpiIndex: its declared index, or for a word of a
	// multidimensional array its rightmost index (IEEE 1800-2023 37.17
	// details 5 and 18).
      virtual int get_word_vpi_index(unsigned idx) const
	{ return get_word_declared_index(idx); }

	// Packed aggregate element metadata and slice access shared by fixed,
	// dynamic, queue and associative array word member views.
      virtual vpiHandle word_typespec() const { return 0; }
      virtual bool word_is_automatic() const { return false; }
      virtual bool word_is_net() const { return false; }
      virtual bool word_is_forceable() const { return false; }
      virtual bool word_get_slice(unsigned word, unsigned base,
				  unsigned width, vvp_vector4_t&out)
	{ (void)word; (void)base; (void)width; (void)out; return false; }
      virtual bool word_put_slice(unsigned word, unsigned base,
				  unsigned width, const vvp_vector4_t&val,
				  int flags)
	{ (void)word; (void)base; (void)width; (void)val; (void)flags;
	  return false; }
      std::map<std::string, vpiHandle> packed_views;

    // vpi_iterate is already defined by vpiHandle, so to avoid problems with
    // classes inheriting from vpiHandle and vpiArrayBase just share the common
    // code in the following function
      vpiHandle vpi_array_base_iterate(int code);

      virtual void make_vals_words();

      struct __vpiArrayWord*vals_words;
      unsigned vals_words_capacity;
};

/*
* The vpiArray object holds an array of vpi objects that themselves
* represent the words of the array. The vpi_array_t is a pointer to
* a struct __vpiArray.
*
* The details of the implementation depends on what this is an array
* of. The easiest case is if this is an array of nets.
*
* - Array of Nets:
* If this represents an array of nets, then the nets member points to
* an array of vpiHandle objects. Each vpiHandle is a word. This is
* done because typically each word of a net array is simultaneously
* driven and accessed by other means, so there is no advantage to
* compacting the array in any other way.
*
* - Array of vector4 words.
* In this case, the nets pointer is nil, and the vals4 member points
* to a vvl_vector4array_t object that is a compact representation of
* an array of vvp_vector4_t vectors.
*
* - Array of real variables
* The vals member points to a dynamic array objects that has an
* array of double variables. This is very much like the way the
* vector4 array works.
*/
struct __vpiArray : public __vpiArrayBase, public __vpiHandle {
      enum value_kind_t {
            ARRAY_VALUE_NONE,
            ARRAY_VALUE_VEC4,
            ARRAY_VALUE_INTEGRAL,
            ARRAY_VALUE_REAL,
            ARRAY_VALUE_STRING,
            ARRAY_VALUE_OBJECT
      };

      int get_type_code(void) const override
      { return virtual_interface_array_ ? vpiArrayVar : vpiMemory; }
      int interconnect_vpi_type(void) const override
      { return is_interconnect_ ? vpiInterconnectArray : 0; }
      bool is_virtual_interface_array() const
      { return virtual_interface_array_; }
      unsigned get_size() const override { return array_count; }
      vpiHandle get_left_range() override { assert(nets == 0); return &msb; }
      vpiHandle get_right_range() override { assert(nets == 0); return &lsb; }
      __vpiScope*get_scope() const override { return scope; }

      int get_word_size() const override;
      vpiHandle word_typespec() const override;
      bool word_is_automatic() const override { return automatic_storage; }
      bool word_is_net() const override { return nets != 0; }
      bool word_is_forceable() const override
	{ return is_forceable_vec4_array(); }
      bool word_get_slice(unsigned word, unsigned base, unsigned width,
			  vvp_vector4_t&out) override;
      bool word_put_slice(unsigned word, unsigned base, unsigned width,
			  const vvp_vector4_t&val, int flags) override;
      char*get_word_str(struct __vpiArrayWord*word, int code) override;
      void get_word_value(struct __vpiArrayWord*word, p_vpi_value vp) override;
      void put_word_value(struct __vpiArrayWord*word, p_vpi_value vp, int flags) override;

      vpiHandle word_handle(unsigned flat);
      vpiHandle get_iter_index(struct __vpiArrayIterator*iter, int idx) override;
      int get_word_declared_index(unsigned idx) const override
	{ return (int)idx + first_addr.get_value(); }
      int get_word_vpi_index(unsigned idx) const override;

	// A fixed array with two or more unpacked dimensions is stored flat,
	// row-major, each dimension from its low bound (IEEE 1800-2023
	// 21.4.3). VPI sees it by dimension (37.17, 38.19): these map a flat
	// word to its declared indexes, leftmost first.
      bool is_multidim() const { return unpacked_ranges.size() > 1; }
      void word_indices(unsigned flat, std::vector<int>&indices) const;
      std::string word_index_text(unsigned flat) const; // "1][5"
	// The vpiIndex handles of word FLAT, rightmost first.
      void word_index_handles(unsigned flat, std::vector<vpiHandle>&out);
      vpiHandle index_const(int value);
      std::map<int, vpiHandle> index_consts;
      std::map<std::string, vpiHandle> subarrays;

      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int idx) override;
      bool mark_interconnect();
      vpiHandle interconnect_word_parent(unsigned address);
      vpiHandle interconnect_index(vpiHandle parent, unsigned depth,
                                   unsigned base, unsigned count, int index);

      void set_word(unsigned idx, unsigned off, const vvp_vector4_t&val);
      void set_word(unsigned idx, double val);
      void set_word(unsigned idx, const std::string&val);
      void set_word(unsigned idx, const vvp_object_t&val);

	// A compact static variable array has no vvp_net_t filter for each
	// word. Implement force/release directly on the array storage instead.
	// The public entry points expect an in-range word and packed range; the
	// opcode handlers perform signed-offset clipping and reject automatic or
	// non-integral arrays before calling them.
      void force_word(unsigned idx, unsigned off, const vvp_vector4_t&val);
      void force_link_word(unsigned idx, unsigned off, unsigned wid,
			   vvp_net_t*source, unsigned source_base);
      void release_word(unsigned idx, unsigned off, unsigned wid);
      bool is_forceable_vec4_array() const;
      void add_packed_force_callback(value_callback*cb, unsigned word,
                                     unsigned base, unsigned width);
      void run_packed_force_callbacks(int reason, unsigned word,
                                      unsigned base, unsigned width);

      vvp_vector4_t get_word(unsigned address);
      double get_word_r(unsigned address);
      void get_word_obj(unsigned address, vvp_object_t&val);
      bool peek_word_obj(unsigned address, vvp_object_t&val);
      std::string get_word_str(unsigned address);

	// R11: 1-deep per-word driven-value history, the array twin of
	// vvp_wire_vec4's. %load/preponed takes a signal and ignores any
	// word index, so an unpacked-array element could not be sampled at
	// all; this records the value each word held when the current time
	// step began, for the words that changed during it. The map is
	// cleared at the first write of each new step, so it costs one
	// entry per word actually written per step and nothing when the
	// history is off.
      void enable_sample_hist();
      vvp_vector4_t get_word_preponed(unsigned address);
    private:
      struct force_word_state_t {
	    vvp_vector4_t value;
	    vvp_vector2_t mask;
      };

      vvp_vector4_t get_word_raw_(unsigned address);
      void set_word_raw_(unsigned address, const vvp_vector4_t&value);
      vvp_vector4_t apply_force_(unsigned address,
				 const vvp_vector4_t&raw) const;
      __vpiArray*canonical_value_owner_()
      { return value_owner_ ? value_owner_ : this; }
      const __vpiArray*canonical_value_owner_() const
      { return value_owner_ ? value_owner_ : this; }
      void notify_word_change_(unsigned long address, vvp_context_t frame,
                               const vvp_vector4_t*sample = nullptr);
      void unlink_force_range_(unsigned address, unsigned off, unsigned wid);
      void update_force_link_(unsigned address, unsigned base, unsigned wid,
			      unsigned source_base,
			      const vvp_vector2_t&active,
			      const vvp_vector4_t&value);

      void hist_snapshot_word_(unsigned address);
      bool hist_enabled_ = false;
      vvp_time64_t hist_time_ = 0;
      bool hist_valid_ = false;
      std::map<unsigned, vvp_vector4_t> hist_prev_;
      std::map<unsigned, force_word_state_t> force_words_;
      std::vector<vvp_net_t*> force_links_;
      struct packed_force_callback_t {
            value_callback*cb;
            unsigned word;
            unsigned base;
            unsigned width;
      };
      std::list<packed_force_callback_t> packed_force_callbacks_;
#ifdef CHECK_WITH_VALGRIND
      friend void memory_delete(vpiHandle item);
#endif

	// .array/alias records share their word storage. Keep force overlays,
	// live-force adapters and sampling history on the same canonical object
	// as well, and retain every VPI view so a change reaches callbacks and
	// read ports registered through any alias.
      __vpiArray*value_owner_ = nullptr;
      std::vector<__vpiArray*> value_views_;
      struct word_ref_relay_t {
            vvp_net_t*relay;
            vvp_context_t frame;
            uint64_t generation;
      };
      std::multimap<unsigned, word_ref_relay_t> word_ref_relays_;

      friend class vvp_fun_force_array;
      friend class vvp_ref_signal_aa;
    public:

      void alias_word(unsigned long addr, vpiHandle word, int msb, int lsb);
      void attach_word(unsigned addr, vpiHandle word);
      void attach_word_edge_probe(unsigned addr, vvp_net_t*probe);
      __vpiScope*word_context_scope() const;
      void attach_word_ref_relay(unsigned addr, vvp_net_t*relay,
                                 vvp_context_t frame, uint64_t generation);
      void detach_word_ref_relay(unsigned addr, vvp_net_t*relay);
      void word_change(unsigned long addr);
      void word_change_local_(unsigned long addr);

      const char*name; /* Permanently allocated string */
	/* Built-in unpacked-struct member relation (separate from the word
	   parent, which remains this array handle). */
      vpiHandle aggregate_parent = nullptr;
      const char* aggregate_name = nullptr;
      __vpiDecConst first_addr;
      __vpiDecConst last_addr;
      __vpiDecConst msb;
      __vpiDecConst lsb;
      unsigned vals_width;
	// The declared element type of an unpacked array, when it is an enum
	// or packed aggregate. Array word handles expose this through vpiTypespec.
      vpiHandle typespec = nullptr;
	// The declared fixed-array typespec exposed by the array handle itself.
      vpiHandle array_typespec = nullptr;
	// If this is a net array, nets lists the handles.
      vpiHandle*nets;
	// If this is a var array, then these are used instead of nets.
      vvp_vector4array_t*vals4;
      vvp_darray        *vals;

      vvp_fun_arrayport*ports_;
      struct word_edge_probe_t {
	    unsigned addr;
	    vvp_net_t*probe;
	    bool wildcard_state;
      };
      std::vector<word_edge_probe_t>word_edge_probes_;
      struct __vpiCallback *vpi_callbacks;
      bool signed_flag;
      bool swap_addr;
	// The declared element kind and effective storage lifetime are
	// independent of the lexical scope for explicit static/automatic
	// declarations (IEEE 1800-2023 6.21).
      value_kind_t value_kind;
      bool automatic_storage;
      bool toggle_coverage_declaration = false;
      vvp_toggle_point*toggle_point = nullptr;
      void attach_toggle_point(vvp_toggle_point* point);
      void sample_toggle_word_(unsigned address,
			       const vvp_vector4_t*word = nullptr);
      bool virtual_interface_array_ = false;
      signed char charge_strength = vpiUndefined;
	// IEEE 1800-2017/2023 37.16: declared built-in net kind, or vpiWire
	// for a net that carries no more specific declaration.
      signed char declared_net_type = vpiWire;
	// Declared `integer` (.array/i), distinct from a 32-bit signed reg
	// array only for the IEEE 1364 VPI compatibility modes (36.12.1).
      bool integer_array = false;
	// For a static unpacked array whose element is an object-backed
	// unpacked struct, this is the element's class definition. Elements
	// start nil; get_word_obj() lazily constructs (and caches) a default
	// element object on first access, so `arr[i].field = ...` addresses a
	// real object even when the element was never whole-assigned. Left
	// null for class-handle arrays, whose elements correctly stay nil.
      class class_type*element_defn_ = nullptr;

	// A fixed unpacked array whose word is itself a queue/darray/assoc has
	// no object-signal functor on which to keep declaration metadata. Carry
	// the complete immutable word layout here so every slot assignment and
	// lazy reload rebinds nested queue bounds to the destination declaration.
      vvp_container_layout_t element_container_layout_;

      std::vector<__vpiSignal::packed_range_t> packed_ranges;
      std::vector<__vpiSignal::packed_range_t> unpacked_ranges;

private:
      bool is_interconnect_ = false;
      __vpiDecConst interconnect_left_, interconnect_right_;
      std::map<std::pair<unsigned, unsigned>, std::unique_ptr<__vpiHandle>>
            interconnect_views_;
      int index_of_word_(unsigned address) const;
      unsigned array_count;
      __vpiScope*scope;

friend vpiHandle vpip_make_array(const char*label, const char*name,
                                 int first_addr, int last_addr,
                                 bool signed_flag);
friend void compile_array_alias(char*label, char*name, char*src);
};

/* A constant packed index-select into a compact fixed-array word. */
struct __vpiArrayPackedView : public __vpiHandle {
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int idx) override;

      __vpiArray*array = nullptr;
      vpiHandle packed_parent = nullptr;
      unsigned word = 0;
      unsigned base = 0;
      unsigned width = 0;
      unsigned depth = 0;
      std::vector<int> indices;
};

/* A partial index select of a multidimensional unpacked array, such as
 * vm[1] of `logic vm [1:0][5:4]`: an array of the remaining dimensions
 * (IEEE 1800-2023 37.17 details 26 and 28, 38.19). */
struct __vpiSubArray : public __vpiHandle {
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle vpi_index(int idx) override;

      __vpiArray*array = nullptr;
      std::vector<int> indices;   // leftmost first
      unsigned base = 0;          // first flat word
      unsigned count = 0;         // words in the slice
};

	// Select index IDX of dimension INDICES.size() under the prefix
	// INDICES: a subarray, or the word when it is the last dimension.
extern vpiHandle vpip_array_dim_index(__vpiArray*array,
				      const std::vector<int>&indices, int idx);

extern vpiHandle vpip_array_word_packed_index(vpiHandle word, int idx);
extern vpiHandle vpip_array_word_member_by_name(vpiHandle base, const char*name);
extern vpiHandle vpip_array_word_member_iter(vpiHandle base);

	// The vpiIndex handle of a net-array word whose id.index is ID_INDEX.
	// A word of a multidimensional array gets its rightmost index; ALL,
	// if given, receives every index rightmost first, and TEXT the name
	// index text ("1][5").
extern vpiHandle vpip_net_word_index(vpiHandle array, vpiHandle id_index,
				     std::vector<vpiHandle>*all = 0,
				     std::string*text = 0);
extern void compile_packed_dims(char*label, char*layout);
extern vpiHandle vpip_array_word_bit_iter(vpiHandle ref);

class __vpiDarrayVar : public __vpiBaseVar, public __vpiArrayBase {
    public:
      __vpiDarrayVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                     bool automatic_storage = false);

	// Record the declared signedness of the element type. Integral
	// dynamic-array/queue elements are stored as unsigned vec4 words at
	// run time (the C++ element type does not survive the vec4 read),
	// so %p and vpiDecStrVal need this to render negative values
	// correctly instead of as large unsigned numbers.
      void set_element_signed(bool flag) { element_signed_ = flag; }
      bool element_signed() const { return element_signed_; }
      vpiHandle array_typespec = 0;
      vpiHandle element_typespec = 0;
      // A nested container's typespec belongs to its packed vector leaf.
      // The immediate VPI word is an object and has no such typespec.
      vpiHandle packed_leaf_typespec = nullptr;
      unsigned declared_element_width = 0;
      int declared_array_type() const { return default_array_type_; }
      void set_declared_array_type(int kind) { default_array_type_ = kind; }
      virtual const vvp_container_layout_s*container_layout() const;
      void set_assoc_readmem_type(unsigned element_width,
				  unsigned index_width,
				  bool index_signed)
      {
	    readmem_element_width_ = element_width;
	    readmem_index_width_ = index_width;
	    readmem_index_signed_ = index_signed;
      }
      bool assoc_readmem_legal() const;
      unsigned assoc_readmem_element_width() const
      { return readmem_element_width_; }
      unsigned assoc_readmem_index_width() const
      { return readmem_index_width_; }
      bool assoc_readmem_index_signed() const
      { return readmem_index_signed_; }
      bool assoc_readmem_put(const struct t_vpi_vecval*key,
			     unsigned key_width, p_vpi_value value);
      int assoc_readmem_in_range(const struct t_vpi_vecval*key,
				 unsigned key_width, int start, int stop,
				 bool has_start, bool has_stop) const;
      int assoc_writemem_key(unsigned position, int start, int stop,
				 bool has_start, bool has_stop,
				 char*buffer, unsigned buffer_size) const;

      int get_type_code() const override { return vpiArrayVar; }
      unsigned get_size() const override;
      vpiHandle get_left_range() override;
      vpiHandle get_right_range() override;
      __vpiScope*get_scope() const override { return scope_; }
      // Internal coverage resolution reads a module-scope array at the
      // covergroup's construction point, then stores only its bin snapshot.
      vvp_darray*get_vvp_darray_value() const { return get_vvp_darray(); }

      int get_word_size() const override;
      vpiHandle word_typespec() const override;
      bool word_is_automatic() const override { return automatic_storage(); }
      bool word_get_slice(unsigned word, unsigned base, unsigned width,
			  vvp_vector4_t&out) override;
      bool word_put_slice(unsigned word, unsigned base, unsigned width,
			  const vvp_vector4_t&val, int flags) override;
      char*get_word_str(struct __vpiArrayWord*word, int code) override;
      void get_word_value(struct __vpiArrayWord*word, p_vpi_value vp) override;
      void put_word_value(struct __vpiArrayWord*word, p_vpi_value vp, int flags) override;

      vpiHandle get_iter_index(struct __vpiArrayIterator*iter, int idx) override;
      inline vpiHandle vpi_iterate(int code) override { return vpi_array_base_iterate(code); }

      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_index(int index) override;

      void vpi_get_value(p_vpi_value val) override;
      vvp_fun_signal_base*get_callback_functor() const override;

    protected:
      virtual vvp_darray*get_vvp_darray() const;
      virtual const class vvp_assoc_base*get_vvp_assoc() const;
      bool assoc_order_signed() const;
      __vpiDecConst left_range_, right_range_;
	// M12: reported when the live object cannot decide (null
	// handle): vpiDynamicArray for darrays, vpiQueueArray for
	// queue-declared variables.
      int default_array_type_ = vpiDynamicArray;
      bool element_signed_ = false;
      unsigned readmem_element_width_ = 0;
      unsigned readmem_index_width_ = 0;
      bool readmem_index_signed_ = false;
};

extern vpiHandle vpip_make_darray_var(const char*name, vvp_net_t*net,
                                      bool automatic_storage,
                                      bool element_signed = false,
                                      unsigned element_width = 0);

/* A persistent VPI word handle for a constant element of a local
 * dynamic array or queue. */
class __vpiDarrayVthrW : public __vpiHandle {
    public:
      __vpiDarrayVthrW(char*label, unsigned index);
      int get_type_code(void) const override { return vpiMemoryWord; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      __vpiDarrayVar* container() const;
      unsigned word_index() const { return index_; }
      vpiHandle typespec = nullptr;
    private:
      vpiHandle word_handle_() const;
      vpiHandle container_;
      unsigned index_;
      mutable vpiHandle word_;
};

extern vpiHandle vpip_make_vthr_DW(char*label, unsigned index);

/* M12: queues (and associative arrays declared through the queue
 * path) share the full darray element-access machinery. */
class __vpiQueueVar : public __vpiDarrayVar {

    public:
      __vpiQueueVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                    bool automatic_storage, unsigned element_width,
                    unsigned assoc_index_width, bool assoc_index_signed);
};

extern vpiHandle vpip_make_queue_var(const char*name, vvp_net_t*net,
                                     bool automatic_storage,
				     bool element_signed = false,
				     unsigned element_width = 0,
				     unsigned assoc_index_width = 0,
				     bool assoc_index_signed = false);

class __vpiCobjectVar : public __vpiBaseVar {

    public:
      __vpiCobjectVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                      bool automatic_storage, bool virtual_interface = false,
                      bool virtual_interface_modport = false);

      int get_type_code(void) const override;
      int vpi_get(int code) override;
      int64_t vpi_get64(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
	// M12: iterate the live object's members (vpiMember).
      vpiHandle vpi_iterate(int code) override;
	// M12: find one member handle by property name (used by
	// vpi_handle_by_name dotted-path descent). Returns nil when
	// the object is null or has no such property.
      vpiHandle member_by_name(const char*name);
      void set_source_location(unsigned file_idx, unsigned lineno)
      { source_file_idx_ = file_idx; source_lineno_ = lineno;
        has_source_location_ = true; }
      unsigned get_source_lineno() const
      { return has_source_location_ ? source_lineno_ : 0; }
      unsigned get_source_file_idx() const { return source_file_idx_; }
      bool has_source_loc() const { return has_source_location_; }
      void set_interface_typespec(vpiHandle type) { interface_typespec_ = type; }
      void set_typespec(vpiHandle type) { typespec_ = type; }
      void set_declared_net_type(int type) { declared_net_type_ = type; }
      bool is_nettype_net() const { return declared_net_type_ == vpiNettypeNet; }
      bool is_unpacked_aggregate_net() const override { return is_nettype_net(); }
      bool toggle_coverage_declaration = false;
      const class_type* declared_class_type() const;
      vvp_fun_signal_object* signal_object_fun() const;

    private:
      int declared_net_type_ = vpiUndefined;
      bool virtual_interface_;
      bool virtual_interface_modport_;
      vpiHandle interface_typespec_ = nullptr;
      vpiHandle typespec_ = nullptr;
      unsigned source_file_idx_ = 0;
      unsigned source_lineno_ = 0;
      bool has_source_location_ = false;
      std::vector<vpiHandle> members_;
      const class class_type* members_defn_ = nullptr;
      void refresh_members_();
};

extern vpiHandle vpip_make_cobject_var(const char*name, vvp_net_t*net,
                                       bool automatic_storage,
                                       bool virtual_interface = false,
                                       bool virtual_interface_modport = false);
extern vpiHandle vpip_make_interface_typespec(const char*defname, const char*modport);

/* M12-5: resolve one member name on a class VARIABLE handle or a
   nested class MEMBER handle (returns nil for anything else). */
extern vpiHandle vpip_class_member_by_name(vpiHandle base, const char*name);
/* IEEE 1800-2023 37.26: a member of a packed struct/union variable. */
extern vpiHandle vpip_packed_member_by_name(vpiHandle base, const char*name);

/* Return the canonical declaring-scope storage handle for a static class
 * member (or its fixed-array word proxy). Non-static/non-member handles
 * return null. The returned handle is used only as a callback attachment
 * target; callback data retains the user's original member-view handle. */
extern vpiHandle vpip_class_member_static_storage(vpiHandle obj);

/* Attach an array callback described by DATA to a distinct canonical fixed
 * array/word TARGET while preserving DATA->obj as the reported VPI object. */
extern value_callback*vpip_array_word_change_target(p_cb_data data,
					     vpiHandle target);
extern value_callback*vpip_array_change_target(p_cb_data data,
										     vpiHandle target);

/* Attach a class-property integral, real, or string callback described by
 * DATA to the owning class-handle signal while comparing the selected
 * property value. */
extern value_callback*vpip_class_property_change_target(p_cb_data data,
                                                        vpiHandle target);


/* Phase 51: VPI handle targeting a specific string property of a
 * class instance. tgt-vvp emits this for class string property
 * lvalues passed to sysfuncs such as `$value$plusargs`.
 *
 * L33: prop_idx is now a path of prop_cnt indices rather than a single
 * index, so a nested class-property chain (e.g. obj.inner.s) can be
 * addressed as a writable VPI lvalue too -- every index but the last is
 * an intermediate object-typed property hop, and the last is the leaf
 * string property. prop_cnt is always >= 1; a single-entry path is the
 * original direct-property case. */
extern vpiHandle vpip_make_cobject_property_string_var(char*label,
                                                       unsigned prop_cnt,
                                                       long*prop_idx);
/* #2745: an element of a fixed-array, dynamic-array or queue string class
   property; INDEX_LABEL names the handle that yields the element index. */
extern vpiHandle vpip_make_cobject_property_string_elem(char*label,
                                                         unsigned prop_cnt,
                                                         long*prop_idx,
                                                         char*index_label);
/* L35: real class property handle (mirrors the string variant). */
extern vpiHandle vpip_make_cobject_property_real_var(char*label,
                                                      unsigned prop_cnt,
                                                      long*prop_idx);
extern vpiHandle vpip_make_cobject_property_real_elem(char*label,
                                                        unsigned prop_cnt,
                                                        long*prop_idx,
                                                        char*index_label);
/* L34: prop_idx is now a path of prop_cnt indices, same as the string
 * variant above (and for the same reason -- a nested integral class
 * property chain, e.g. obj.inner.n, needs the identical property-aware
 * write-back). prop_cnt is always >= 1; a single-entry path is the
 * original direct-property case. */
extern vpiHandle vpip_make_cobject_property_vec_var(char*label,
                                                    unsigned width,
                                                    unsigned flags,
                                                    unsigned prop_cnt,
                                                    long*prop_idx);
/* #2475, #2745: an element of a fixed-array, dynamic-array or queue class
   property; INDEX_LABEL names the handle that yields the element index.
   FLAGS: bit 0 signed, bit 1 two-state. */
extern vpiHandle vpip_make_cobject_property_vec_elem(char*label,
                                                     unsigned width,
                                                     unsigned flags,
                                                     unsigned prop_cnt,
                                                     long*prop_idx,
                                                     char*index_label);

/* A stack-backed scalar destination for synchronous VPI built-in calls. */
extern vpiHandle vpip_make_positional_element(uint64_t object_depth,
					      uint64_t index_depth,
					      uint64_t type, uint64_t width,
					      uint64_t flags, uint64_t capacity);
#ifdef CHECK_WITH_VALGRIND
extern bool vpip_delete_positional_element(vpiHandle arg);
#endif

/*
 * When a loaded VPI module announces a system task/function, one
 * __vpiUserSystf object is created to hold the definition of that
 * task/function. The distinction between task and function is stored
 * in the vpi_systf_data structure data that was supplied by the
 * external module.
 *
 * When the compiler encounters a %vpi_call statement, it creates a
 * __vpiSysTaskCall to represent that particular call. The call refers
 * to the definition handle so that when the %vpi_call instruction is
 * encountered at run-time, the definition can be located and used.
 *
 * The vpiSysTaskCall handles both functions and tasks, as the two are
 * extremely similar. The different VPI type is reflected in a
 * different vpi_type pointer in the base structure. The only
 * additional part is the vbit/vwid that is used by the put of the
 * system function call to place the values in the vthread bit space.
 */
struct __vpiUserSystf : public __vpiHandle {
      __vpiUserSystf();
      int get_type_code(void) const override;

      s_vpi_systf_data info;
      bool is_user_defn;
};

extern vpiHandle vpip_make_systf_iterator(void);

extern struct __vpiUserSystf* vpip_find_systf(const char*name);


struct __vpiSysTaskCall : public __vpiHandle {

      __vpiScope* scope;
      struct __vpiUserSystf*defn;
      unsigned nargs;
      vpiHandle*args;
	/* Stack consumed by this call */
      unsigned vec4_stack;
      unsigned real_stack;
      unsigned string_stack;
      unsigned object_stack;
	/* Display argument roles ('f', 's' or 'v'), or null when the call is
	 * not classified (IEEE 1800-2017/2023 21.2.1). */
      char*display_roles;
	/* Support for vpi_get_userdata. */
      void*userdata;
	// This is set if this is a structural call to a function
      class    vvp_net_t*fnet;
      unsigned file_idx;
      unsigned lineno;
      bool put_value;
    protected:
      inline __vpiSysTaskCall()
      {
	    vec4_stack = 0;
	    real_stack = 0;
	    string_stack = 0;
	    object_stack = 0;
	    display_roles = 0;
      }
};

extern struct __vpiSysTaskCall*vpip_cur_task;

/*
 * The persistent flag to vpip_make_string_const causes the created
 * handle to be persistent. This is necessary for cases where the
 * string handle may be reused, which is the normal case.
 *
 * When constructing with a string, the class takes possession of the
 * text value string, and will delete it in the constructor.
 */

vpiHandle vpip_make_string_const(char*text, bool persistent =true);
vpiHandle vpip_make_string_param(const char*name, char*value, bool local_flag,
                                 long file_idx, long lineno);

struct __vpiBinaryConst : public __vpiHandle {
      __vpiBinaryConst();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_handle(int code) override
      { return code == vpiTypespec ? typespec : nullptr; }

      vvp_vector4_t bits;
      vpiHandle typespec = nullptr;
	/* TRUE if this constant is signed. */
      unsigned signed_flag :1;
	/* TRUE if this constant has an explicit size (i.e. 19'h0 vs. 'h0) */
      unsigned sized_flag  :1;
};

vpiHandle vpip_make_binary_const(unsigned wid, const char*bits, char*type_label = nullptr);
vpiHandle vpip_make_binary_const(const vvp_vector4_t&bits, bool signed_flag);
vpiHandle vpip_make_binary_param(const char*name, const vvp_vector4_t&bits,
				 bool signed_flag, bool local_flag,
				 long file_idx, long lineno);

class __vpiRealConst : public __vpiHandle {
    public:
      explicit __vpiRealConst(double);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;

      double value;
};

vpiHandle vpip_make_real_const(double value);
vpiHandle vpip_make_real_param(const char*name, double value, bool local_flag,
                               long file_idx, long lineno);

class __vpiNullConst : public __vpiHandle {
    public:
      explicit __vpiNullConst();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;
};

vpiHandle vpip_make_null_const();

class __vpiNullOp : public __vpiHandle {
    public:
      int get_type_code(void) const override;
      int vpi_get(int code) override;
};

vpiHandle vpip_make_null_op();

/*
 *  This one looks like a constant, but really is a vector in the current
 *  thread.
 */

vpiHandle vpip_make_vthr_word(unsigned base, const char*type);
vpiHandle vpip_make_vthr_str_stack(unsigned depth);
vpiHandle vpip_make_vthr_vec4_stack(unsigned depth, bool signed_flag, unsigned wid,
                                   vpiHandle typespec = nullptr);
void vpip_bind_part_typespec(vpiHandle item, char*label);
extern bool vpip_bind_item_typespec(vpiHandle item, char*label);
vpiHandle vpip_make_vthr_obj_stack(unsigned depth, char*type = 0);

/* Identify the direct typed-stack handles accepted as deferred VPI action
 * arguments. The deferred runtime uses this to prove that the call's stack
 * metadata describes exactly the values it snapshots before the source
 * thread is modified. */
enum vpip_vthr_stack_kind_t {
      VPIP_VTHR_STACK_NONE = 0,
      VPIP_VTHR_STACK_VEC4,
      VPIP_VTHR_STACK_REAL,
      VPIP_VTHR_STACK_STRING,
      VPIP_VTHR_STACK_OBJECT
};
extern bool vpip_get_vthr_stack_ref(vpiHandle ref,
                                    vpip_vthr_stack_kind_t*kind,
                                    unsigned*depth);

vpiHandle vpip_make_vthr_A(char*label, unsigned index);
vpiHandle vpip_make_vthr_A(char*label, char*symbol);
vpiHandle vpip_make_vthr_A(char*label, vpiHandle handle);
vpiHandle vpip_make_vthr_APV(char*label, unsigned index, unsigned bit, unsigned wid);

/*
 * This function is called before any compilation to load VPI
 * modules. This gives the modules a chance to announce their
 * contained functions before compilation commences. It is called only
 * once per module.
 */
extern "C" void vpip_load_module(const char*name);

extern "C" void vpip_clear_module_paths();
extern "C" void vpip_add_module_path(const char *path);
extern "C" void vpip_add_env_and_default_module_paths();

/*
 * The vpip_build_vpi_call function creates a __vpiSysTaskCall object
 * and returns the handle. The compiler uses this function when it
 * encounters a %vpi_call or %vpi_func statement.
 *
 * The %vpi_call instruction has as its only parameter the handle that
 * is returned by the vpip_build_vpi_call. This includes all the
 * information needed by vpip_execute_vpi_call to actually execute the
 * call. However, the vpiSysTaskCall that is the returned handle,
 * holds a parameter argument list that is passed in here.
 *
 * The val_type and return_width fields are used if this turns out to
 * be a system function. In that case, the val_type encodes the return
 * type (-vpiRealVal, -vpiVectorVal) and if a vector the return_width
 * has the vector width.
 *
 * Note that the argv array is saved in the handle, and should should
 * not be released by the caller.
 */
extern vpiHandle vpip_build_vpi_call(const char*name,
				     int val_type, unsigned return_width,
				     class vvp_net_t*fnet,
				     bool func_as_task_err,
				     bool func_as_task_warn,
				     unsigned argc,
				     vpiHandle*argv,
				     unsigned vec4_stack,
				     unsigned real_stack,
				     unsigned string_stack,
				     unsigned object_stack,
				     long file_idx,
				     long lineno,
				     const char*display_roles = 0);

extern vthread_t vpip_current_vthread;
extern vthread_t vpip_lazy_callback_vthread;
struct vpi_frame_binding {
      __vpiScope*scope;
      vvp_context_t context;
      uint64_t generation;
      bool active;
      std::map<vpiHandle, vpiHandle> handles;
      explicit vpi_frame_binding(__vpiScope*s)
      : scope(s), context(0), generation(0), active(true) { }
};

extern vpiHandle vpip_make_frame_handle(__vpiScope*scope, vpiHandle parent);
extern void vpip_retire_frame_handle(vpiHandle frame);
extern void vpip_set_frame_statement(vpiHandle frame, vpiHandle stmt);
extern void vpip_bind_frame_context(vpiHandle frame, vvp_context_t context);
extern vvp_context_t vpip_frame_bound_context(vpiHandle frame);

extern void vpip_execute_vpi_call(vthread_t thr, vpiHandle obj);


/*
 * These are functions used by the compiler to prepare for compilation
 * and to finish compilation in preparation for execution.
 */

vpiHandle vpip_sim_time(__vpiScope*scope, bool is_stime);
vpiHandle vpip_sim_realtime(__vpiScope*scope);

extern int vpip_get_time_precision(void);
extern void vpip_set_time_precision(int pres);

extern __vpiScope*vpip_timescale_scope_from_handle(vpiHandle obj);

extern int vpip_time_units_from_handle(vpiHandle obj);
extern int vpip_time_precision_from_handle(vpiHandle obj);

extern double vpip_scaled_time_from_handle(vvp_time64_t time, vpiHandle obj);

extern void vpip_time_to_timestruct(struct t_vpi_time*ts, vvp_time64_t ti);
extern vvp_time64_t vpip_timestruct_to_time(const struct t_vpi_time*ts);

extern double vpip_time_to_scaled_real(vvp_time64_t ti, const __vpiScope*sc);
extern vvp_time64_t vpip_scaled_real_to_time64(double val, const __vpiScope*sc);

/*
 * These functions are used mostly as compile time to strings into
 * permallocated memory. The vpip_string function is the most general,
 * it allocates a fresh string no matter what. The vpip_name_string
 * allocates a string and keeps a pointer in the hash, and tries to
 * reuse it if it can. This us useful for handle names, which may be
 * reused in different scopes.
 */
extern const char* vpip_string(const char*str);
extern const char* vpip_name_string(const char*str);
extern vpiHandle vpip_get_udp_handle(vvp_udp_s*defn);


/*
 * This function is used to make decimal string versions of various
 * vectors. The input format is a vvp_vector4_t, and the result is
 * written into buf, without overflowing nbuf.
 */
extern unsigned vpip_vec4_to_dec_str(const vvp_vector4_t&vec4,
				     char *buf, unsigned int nbuf,
				     int signed_flag);

extern std::string vpip_format_packed_value(vpiHandle typespec,
                                            vvp_vector4_t value,
                                            bool assignment_pattern = false);
extern std::string vpip_format_integral_literal(const vvp_vector4_t&value,
                                               bool is_signed);
extern std::string vpip_format_integral_decimal(const vvp_vector4_t&value,
                                               bool is_signed);

/*
 * Render an object-backed struct/class instance as `'{name:value, ...}` for
 * %p and object string-value fetches. Walks the class definition's properties
 * and reads each from the live instance (real -> %g, string -> quoted, nested
 * object -> recurse, packed leaf -> named assignment pattern).
 * The declaration layout follows the recursion to the packed leaf and
 * distinguishes a nil container slot ('{}) from a null class handle.
 * The depth guard bounds recursion through cyclic object graphs.
 */
extern std::string vvp_format_cobject_p(const vvp_object_t&obj, int depth = 0,
                                        bool element_signed = false,
                                        const vvp_container_layout_s*layout = nullptr,
                                        vpiHandle packed_leaf = nullptr,
                                        bool assoc_index_signed = false);


extern void vpip_vec4_to_hex_str(const vvp_vector4_t&bits, char*buf,
				 unsigned nbuf);

extern void vpip_vec4_to_oct_str(const vvp_vector4_t&bits, char*buf,
				 unsigned nbuf);

extern void vpip_bin_str_to_vec4(vvp_vector4_t&val, const char*buf);
extern void vpip_oct_str_to_vec4(vvp_vector4_t&val, const char*str);
extern void vpip_dec_str_to_vec4(vvp_vector4_t&val, const char*str);
extern void vpip_hex_str_to_vec4(vvp_vector4_t&val, const char*str);

extern vvp_vector4_t vec4_from_vpi_value(s_vpi_value*vp, unsigned wid);
extern bool vpip_vec4_to_int64_saturated(const vvp_vector4_t&vec,
                                             bool is_signed, int64_t&value);
extern double real_from_vpi_value(s_vpi_value*vp);
/* False (after reporting the error) when VP cannot be put to a real. */
extern bool vpip_real_put_format_ok(const s_vpi_value*vp);

extern void vpip_vec4_get_value(const vvp_vector4_t&word_val, unsigned width,
				bool signed_flag, s_vpi_value*vp);
extern void vpip_vec2_get_value(const vvp_vector2_t&word_val, unsigned width,
				bool signed_flag, s_vpi_value*vp);
extern void vpip_real_get_value(double real, s_vpi_value*vp);
extern void vpip_string_get_value(const std::string&val, s_vpi_value*vp);

/*
 * Function defined in vpi_signal.cc to manage vpi_get_* persistent
 * storage.
 */
enum vpi_rbuf_t {
      RBUF_VAL =0,
	/* Storage for *_get_value() */
      RBUF_STR,
	/* Storage for *_get_str() */
      RBUF_DEL
	/* Delete the storage for both buffers. */
};
extern void *need_result_buf(unsigned cnt, vpi_rbuf_t type);
/* following two routines use need_result_buf(, RBUF_STR) */
extern char *simple_set_rbuf_str(const char *s1);
/* vpiDecompile (IEEE 1800-2023 37.42, 37.59) for objects without text. */
extern char *vpip_decompile_str(vpiHandle ref);
extern char *generic_get_str(int code, vpiHandle ref, const char *name, const char *index);

/* A routine to find the enclosing module. */
extern vpiHandle vpip_module(__vpiScope*scope);

extern int vpip_delay_selection;

/* A flag to disable output to MCD bit 0. */
extern bool vpip_mcd0_disable;

inline uint64_t vlg_round_to_u64(double rval)
{
      // Directly casting a negative double to an unsigned integer types is
      // undefined behavior and behaves differently on different architectures.
      // Cast to signed integer first to get the behavior we want.
      return static_cast<uint64_t>(static_cast<int64_t>(std::round(rval)));
}

#endif /* IVL_vpi_priv_H */

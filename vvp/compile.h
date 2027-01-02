#ifndef IVL_compile_H
#define IVL_compile_H
/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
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

# include  <cstdio>
# include  <fstream>
# include  <list>
# include  <utility>
# include  <vector>
# include  "parse_misc.h"
# include  "sv_vpi_user.h"
# include  "vvp_net.h"

class __vpiScope;

/*
 * The file names are kept in this vector. Entry 0 is "N/A" and 1 is
 * for interactive commands.
 */
extern std::vector<const char*> file_names;

/*
 * The functions described here are the compile time support
 * functions. Various bits of the compile process are taken care of
 * here. What is called when is mostly controlled by the parser.
 *
 * Before compilation takes place, the compile_init function must be
 * called once to set stuff up.
 */

extern void compile_init(void);

extern void compile_cleanup(void);
extern void compile_resolve_pending_label(const char*label);
extern bool compile_runtime_resolve_array(vvp_code_t code, const char*op);
extern void compile_runtime_cleanup(void);

extern bool verbose_flag;

/*
 * If this file opened, then write debug information to this
 * file. This is used for debugging the VVP runtime itself.
 */
extern std::ofstream debug_file;

/*
 *  Connect a list of symbols to a contiguous set of ipoints.
 *  Constants C<?> are handled by setting the ival of the ipoint.
 */
extern void inputs_connect(vvp_net_t*fdx, unsigned argc, struct symb_s*argv);
extern void input_connect(vvp_net_t*fdx, unsigned port, char*label);

/*
 * This function is an expansion of the inputs_connect function. It
 * uses the inputs_connect function, but it creates vvp_wide_fun_t
 * nodes to handle arbitrary width nodes, and connects those nodes to
 * the vvp_wide_fun_core object passed in.
 */
extern void wide_inputs_connect(vvp_wide_fun_core*core,
				unsigned argc, struct symb_s*argv);

extern vvp_net_t* vvp_net_lookup(const char*label);
extern vpiHandle vvp_lookup_handle(const char*label);
extern vvp_net_t* create_constant_node(const char*value);
extern void compile_vpi_source_location(char*label, uint64_t file_idx,
                                        uint64_t lineno);
extern void compile_vpi_charge_strength(char*label, uint64_t strength);
extern void compile_vpi_net_type(char*label, uint64_t net_type);
extern void compile_unpacked_struct_net(char*label, char*name, uint64_t count);
extern void compile_unpacked_struct_net_member(char*label, uint64_t idx, char*name, char*child_label);
extern void compile_vpi_interconnect(char*label, uint64_t packed_rank);
extern bool compile_lookup_code_scope(const char*label, vvp_code_t*code,
                                      __vpiScope**scope, bool exact = false);

/*
 * DPI export (IEEE 1800-2017 35.5). compile_export_dpi registers one
 * exported SV subroutine from a :export_dpi directive: the exported C
 * name, the TD_ thread-definition label, the return signature letter
 * ('v' void, 'i'/'I' unsigned/signed integer, 'r' real), the per-argument
 * signature string, the return-net label ("" for void/task) and a
 * space-separated list of argument labels. Scalar nets and fixed-array
 * storage are resolved immediately (the VPI symbol table is discarded
 * after link); the TD_ entry is resolved lazily at first call.
 *
 * A given C name may be registered more than once: a module that exports a
 * subroutine and is instantiated N times yields N records, one per instance
 * (distinct TD_ label and per-instance argument nets). dpi_export_count
 * returns how many, and dpi_export_lookup fills *out for the index-th
 * record; the runtime dispatcher (vthread.cc) picks the instance whose
 * scope matches the active svScope (H.9). Returns false if the name is
 * unknown or the index is out of range.
 */
struct dpi_export_info_s {
      const char*td_label;
      char ret_sig;
      const char*arg_sig;
      class vvp_net_t*ret_net;
      class vvp_net_t*const*arg_nets;
      struct __vpiArray*const*arg_arrays;
      unsigned nargs;
};
extern void compile_export_dpi(char*c_name, char*td_label, char*ret_sig,
			       char*arg_sig, char*ret_net, char*arg_nets);
extern unsigned dpi_export_count(const char*c_name);
extern bool dpi_export_lookup(const char*c_name, unsigned index,
			      struct dpi_export_info_s*out);

/*
 *  Add a functor to the symbol table
 */
extern void define_functor_symbol(const char*label, vvp_net_t*ipt);


/*
 * This is a count of errors encountered during compilation. If this
 * is non-zero, then simulation is not recommended.
 */
extern unsigned compile_errors;

extern const char* module_path;
extern void compile_load_vpi_module(char*name);

extern void compile_vpi_time_precision(long pre);
extern bool compile_coverage_design(const char*signature);
extern void compile_vpi_primitive(char*label, char*name, long prim_type,
				  long input_count, long strength0,
				  long strength1, char*udp_name);
extern void compile_vpi_primitive_term(char*primitive_label,
				       long direction, long term_index,
				       long width, char*expression_label,
				       char*net_label = nullptr, uint64_t base = 0);

/*
 * This function is called by the parser to compile a functor
 * statement. The strings passed in are allocated by the lexor, but
 * this function will free them. (Or save them permanently.) This
 * includes the argv array and the strings it references.
 *
 * The argc and argv are a list of char* that are the port parameters
 * of the functor. The compile should match those port parameters up
 * to existing functors to manage the linking.
 */
extern void compile_vif_proxy(char*label, char*valid_label, unsigned width,
                              char*root, unsigned root_word, unsigned member,
                              unsigned word, unsigned path_count, long*path);
extern void compile_struct_leaf(char*label, char*root, char*kind,
                                uint64_t width, unsigned path_count, long*path,
                                bool array_word = false, uint64_t word = 0);
extern void compile_event_valid(char*event_label, char*valid_label);

extern void compile_functor(char*label, char*type, unsigned width,
			    unsigned ostr0, unsigned ostr1,
			    unsigned argc, struct symb_s*argv);


/*
 * This is called by the parser to make a resolver. This is a special
 * kind of functor; a strength aware functor. It has up to 4 inputs
 * that are blended to make a resolved output. The type string selects
 * a resolution algorithm.
 */
extern void compile_resolver(char*label, char*type,
			     unsigned argc, struct symb_s*argv);

/*
 * The charge storage of a trireg net (vvp_fun_trireg in resolv.h). The
 * symbols are the resolved drivers, then the decay-time net if mode bit 1
 * is set, then the tran island port if mode bit 2 is set.
 */
extern void compile_trireg(char*label, unsigned wid, unsigned charge,
			   unsigned mode, vvp_time64_t decay,
			   vvp_time64_t rise, vvp_time64_t fall,
			   unsigned argc, struct symb_s*argv);

extern void compile_concat(char*label, unsigned w0, unsigned w1,
			   unsigned w2, unsigned w3,
			   unsigned argc, struct symb_s*argv);

extern void compile_concat8(char*label, unsigned w0, unsigned w1,
			    unsigned w2, unsigned w3,
			    unsigned argc, struct symb_s*argv);

extern void compile_substitute(char*label, unsigned width,
			       unsigned soff, unsigned swidth,
			       unsigned argc, struct symb_s*argv);
extern void compile_substitute_var(char*label, unsigned width,
				   unsigned swidth, bool signed_flag,
				   unsigned argc, struct symb_s*argv);

/*
 * Arrange for the system task/function call to have its compiletf
 * function called.
 */
extern void compile_compiletf(struct __vpiSysTaskCall*);

/*
 * Compile delay nodes of various form.
 */
extern void compile_delay(char*label, unsigned width,
                          vvp_delay_t*del, struct symb_s input,
			  bool per_bit = false,
			  bool whole_vector = false);
extern void compile_delay(char*label, unsigned width,
                          unsigned argc, struct symb_s*argv,
			  bool ignore_decay, bool per_bit = false,
			  bool whole_vector = false);

extern void compile_member_delay(char*label, uint64_t width, uint64_t whole,
				 char*input, struct delay_operand_s*operands);
extern void compile_delay_expr(char*label, uint64_t width, uint64_t whole_vector,
			       struct symb_s input,
			       struct delay_expr_operand_s*operands);

/*
 * This is called by the parser to create a part select node.
 * See the PART SELECT STATEMENT section in the README.txt
 */
extern void compile_part_select(char*label, char*src,
				unsigned base, unsigned wid,
                                bool event_synchronous = false,
                                bool force_rhs_slice = false,
                                bool event_direct = false);
extern void compile_part_select_pv(char*label, char*src,
				   unsigned base, unsigned wid,
				   unsigned vec_wid);
extern void compile_part_select_var(char*label, char*src,
                                    char*var, unsigned wid, bool is_signed);

/*
 * This is called by the parser to make the various arithmetic and
 * comparison functors.
 */
extern void compile_arith_pow(char*label, long width, bool signed_flag,
			      bool base_signed,
			      unsigned argc, struct symb_s*argv);
extern void compile_arith_abs(char*label,
			      unsigned argc, struct symb_s*argv);
extern void compile_arith_cast_int(char*label, long width,
			           unsigned argc, struct symb_s*argv);
extern void compile_arith_cast_real(char*label, bool signed_flag,
                                    bool binary32,
                                    unsigned argc, struct symb_s*argv);

extern void compile_arith_cast_vec2(char*label, long width,
				    unsigned argc, struct symb_s*argv);
extern void compile_arith_div(char*label, long width, bool signed_flag,
			      unsigned argc, struct symb_s*argv);
extern void compile_arith_mod(char*label, long width, bool signed_flag,
			      unsigned argc, struct symb_s*argv);
extern void compile_arith_mult(char*label, long width,
			       unsigned argc, struct symb_s*argv);
extern void compile_arith_sum(char*label, long width,
			      unsigned argc, struct symb_s*argv);
extern void compile_arith_sub(char*label, long width,
			      unsigned argc, struct symb_s*argv);
extern void compile_cmp_eeq(char*label, long width,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_nee(char*label, long width,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_eq(char*label, long width,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_eqx(char*label, long width,
			    unsigned argc, struct symb_s*argv);
extern void compile_cmp_eqz(char*label, long width,
			    unsigned argc, struct symb_s*argv);
extern void compile_cmp_ne(char*label, long width,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_ge(char*label, long width, bool signed_flag,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_gt(char*label, long width, bool signed_flag,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_weq(char*label, long width,
			   unsigned argc, struct symb_s*argv);
extern void compile_cmp_wne(char*label, long width,
			   unsigned argc, struct symb_s*argv);

extern void compile_arith_mult_r(char*label, unsigned argc,
                                 struct symb_s*argv);
extern void compile_arith_pow_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_arith_div_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_arith_mod_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_arith_sum_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_arith_sub_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_cmp_eq_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_cmp_ne_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_cmp_ge_r(char*label, unsigned argc, struct symb_s*argv);
extern void compile_cmp_gt_r(char*label, unsigned argc, struct symb_s*argv);

extern void compile_dff(char*label, unsigned width, bool negedge,
			struct symb_s arg_d,
			struct symb_s arg_c,
			struct symb_s arg_e);

extern void compile_dff_aclr(char*label, unsigned width, bool negedge,
			     struct symb_s arg_d,
			     struct symb_s arg_c,
			     struct symb_s arg_e,
			     struct symb_s arg_a);
extern void compile_dff_aset(char*label, unsigned width, bool negedge,
			     struct symb_s arg_d,
			     struct symb_s arg_c,
			     struct symb_s arg_e,
			     struct symb_s arg_a,
			     char*asc_value);
extern void compile_dff_aclr_aset(char*label, unsigned width, bool negedge,
				  bool aset_priority,
				  struct symb_s arg_d,
				  struct symb_s arg_c,
				  struct symb_s arg_e,
				  struct symb_s arg_aclr,
				  struct symb_s arg_aset,
				  char*aset_value);

extern void compile_latch(char*label, unsigned width,
			  struct symb_s arg_d,
			  struct symb_s arg_e);

extern void compile_enum2_type(char*label, long width, bool signed_flag,
			      std::list<struct enum_name_s>*names);
extern void compile_enum4_type(char*label, long width, bool signed_flag,
			      std::list<struct enum_name_s>*names);
extern void compile_enum_base_type(char*label, long base_type_code);

struct __vpiModPath;
extern __vpiModPath* compile_modpath(char*label,
                                     unsigned width,
				     unsigned pulse_flags,
				     struct symb_s drv,
				     struct symb_s dest);
extern void compile_modpath_conn(char*stage, uint64_t base, uint64_t width,
				 uint64_t type, char*symbol, uint64_t index);
extern void compile_modpath_src(__vpiModPath*dst,
				char edge,
				const struct symb_s&src,
				struct numbv_s&vals,
				const struct symb_s&condit_src,
				const struct symb_s&path_term_in);
extern void compile_modpath_src(__vpiModPath*dst,
				char edge,
				const struct symb_s&src,
				struct numbv_s&vals,
				const struct symb_s&condit_src,
				const struct symb_s&path_term_in,
				const char*condition_text);
extern void compile_modpath_src(__vpiModPath*dst,
				char edge,
				const struct symb_s&src,
				struct numbv_s&vals,
				int condit_src, /* match with '0' */
				const struct symb_s&path_term_in,
				bool ifnone);
  /* The last modpath source drives only the destination bits
     [dbase, dbase+dwid) and is triggered only by the source bits
     [sbase, sbase+swid) (IEEE 1800 30.4.2). A width of 0 is all. */
  /* The PATHPULSE$ reject and error limits of the last modpath source
     (IEEE 1800 30.7.1). */
extern void compile_modpath_src_pulse(__vpiModPath*dst, uint64_t reject,
				      uint64_t error);
extern void compile_modpath_src_part(__vpiModPath*dst,
				     unsigned dbase, unsigned dwid,
				     unsigned sbase, unsigned swid);

extern void compile_reduce_and(char*label, const struct symb_s&arg, bool signed_xz);
extern void compile_reduce_or(char*label, const struct symb_s&arg, bool signed_xz);
extern void compile_reduce_xor(char*label, const struct symb_s&arg, bool signed_xz);
extern void compile_reduce_nand(char*label, const struct symb_s&arg, bool signed_xz);
extern void compile_reduce_nor(char*label, const struct symb_s&arg, bool signed_xz);
extern void compile_reduce_xnor(char*label, const struct symb_s&arg, bool signed_xz);

extern void compile_extend_signed(char*label, long width, struct symb_s arg);
extern void compile_sample(char*label, struct symb_s arg);
extern void compile_mixed_var(char*label, uint64_t width, uint64_t two_state,
                              char*mask, char*input);
extern void compile_reactive(char*label, struct symb_s arg);

extern void compile_sfunc(char*label, char*name, char*format_string,
			  long file_idx, long lineno,
			  unsigned argc, struct symb_s*argv,
                          char*trigger_label);

extern void compile_repeat(char*label, long width, long repeat,
			   struct symb_s arg);

extern void compile_shift(char*label, uint64_t width, bool right, bool sign_fill,
			  uint64_t flags, unsigned argc, struct symb_s*argv);

extern void compile_timescale(long units, long precision);
/* M12: modport declaration inside an interface scope. M12-6: each
   following (port name, VPI direction) pair attaches to the modport
   just declared. */
extern void compile_modport_decl(char*name);
extern void compile_modport_port(char*name, uint64_t dir);
extern void compile_nettype_decl(char*name, char*alias, char*with);
extern void compile_property_decl(char*name);
extern void compile_property_decl_label(char*label, char*name);
extern void compile_property_formal_decl(char*name, int direction);
extern void compile_property_formal_type(int kind, char*text);
extern void compile_property_formal_expr(unsigned prop_idx, unsigned formal_idx,
					 unsigned argc, vpiHandle*argv);
extern void compile_property_formal_event(unsigned prop_idx, unsigned formal_idx,
					  char*condition_label);
extern void compile_seq_formal_decl(char*name, int direction);
extern void compile_seq_formal_type(int kind, char*text);
extern void compile_seq_formal_expr(unsigned seq_idx, unsigned formal_idx,
				    unsigned argc, vpiHandle*argv);
extern void compile_seq_formal_event(unsigned seq_idx, unsigned formal_idx,
				     char*condition_label);
extern void compile_prop_inst(char*label, char*decl_label);
extern void compile_clocking_decl(char*label, int named, char*name);
extern void compile_clocking_event(char*parent_label, unsigned argc,
                                   vpiHandle*argv);
extern void compile_clocking_props(int input_edge, int output_edge);
extern void compile_clocking_property_decl(char*name);
extern void compile_clocking_property_decl_label(char*label, char*name);
extern void compile_clocking_property_formal_expr(char*label,
						    unsigned formal_idx,
						    unsigned argc,
						    vpiHandle*argv);
extern void compile_clocking_property_formal_event(char*label,
						     unsigned formal_idx,
						     char*condition_label);
extern void compile_clocking_prop_inst(char*label, char*decl_label);
extern void compile_clocking_seq_inst(char*label, char*decl_label);
extern void compile_clocking_io_decl(int direction, char*name, char*target);
extern void compile_clocking_io_decl_label(char*block_label, int direction,
					   char*name, char*target,
					   char*expr_label);
extern void compile_typedef(char*name, long type, char*defname, char*modport);

extern void compile_vpi_symbol(const char*label, vpiHandle obj);
extern vpiHandle compile_vpi_symbol_lookup(const char*label);
extern void compile_vpi_lookup(vpiHandle *objref, char*label);

/* The .tchk timing-check record (IEEE 1800-2023 37.40): the object, then
   its reference and data terms in that order, its limits, and its
   notifier. A null sig is the absent data term of a one-signal check. */
extern void compile_param_storage(char*label, char*var);
extern void compile_param_vartype(char*label, char*text);
  /* .pathexpr: the delay expressions of source idx of a .modpath. */
extern void compile_pathexpr(char*label, unsigned idx,
			     std::vector<char*>&exprs);

struct __vpiTchk;
extern __vpiTchk* compile_tchk(char*label, int type, long file_idx,
			       long lineno);
extern void compile_tchk_term(__vpiTchk*tchk, char*sig, bool has_bit,
			      long bit, unsigned edge, char*condit,
			      char*text);
extern void compile_tchk_limit(__vpiTchk*tchk, char*var, char*value,
			       char*shift);
extern void compile_tchk_notifier(__vpiTchk*tchk, char*notifier);

extern void compile_param_string(char*label, const char*name, char*value,
                                 bool local_flag,
                                 long file_idx, long lineno);
extern void compile_param_logic(char*label, const char*name, char*value,
				bool signed_flag, bool local_flag,
                                long file_idx, long lineno);
extern void compile_param_real(char*label, const char*name, char*value,
                               bool local_flag,
                               long file_idx, long lineno);
extern void compile_param_assign_logic(char*label, char*value,
				       bool signed_flag);
extern void compile_param_assign_string(char*label, char*value);
extern void compile_param_assign_real(char*label, char*value);
extern void compile_vpi_attribute(char*label, char*name, uint64_t file_idx,
				 uint64_t line, uint64_t origin, char*kind,
				 bool is_signed, char*value);
extern void compile_decl_attribute(char*label, char*name, uint64_t file_idx,
				    uint64_t line, char*kind, bool is_signed,
				    char*value);
extern void vpip_register_decl_attribute(vpiHandle owner, const char*name,
					 unsigned file_idx, int line,
					 vpiHandle constant, int natural_format,
					 bool defn);

/*
 * The resolv_list_s is the base class for a symbol resolve
 * action. Some function creates an instance of a resolv_list_s object
 * that contains the data pertinent to that resolution request, and
 * executes it with the resolv_submit function. If the operation can
 * complete, then the resolv_submit deletes the object. Otherwise, it
 * pushes it onto the resolv_list for later processing.
 *
 * Derived classes implement the resolve function to perform the
 * actual binding or resolution that the instance requires. If the
 * function succeeds, the resolve method returns true and the object
 * can be deleted any time.
 *
 * The mes parameter of the resolve method tells the resolver that
 * this call is its last chance. If it cannot complete the operation,
 * it must print an error message and return false.
 */
class resolv_list_s {

    public:
      explicit resolv_list_s(char*lab) : label_(lab) {
	    next = NULL;
      }
      virtual ~resolv_list_s();

      resolv_list_s(const resolv_list_s&) = delete;
      resolv_list_s& operator=(const resolv_list_s&) = delete;

      virtual bool resolve(bool mes = false) = 0;

    protected:
      const char*label() const { return label_; }

    private:
      friend void resolv_submit(class resolv_list_s*cur);
      friend void compile_resolve_pending_label(const char*label);
      friend void compile_cleanup(void);

      char*label_;
      class resolv_list_s*next;
};

/*
 * This function schedules a lookup of an indexed label. The ref
 * points to the vvp_net_t that receives the result. The result may
 * be assigned later, if the symbol is defined later in the source
 * file, so the memory that ref points to must persist.
 *
 * The text for the label will be deleted by this function, or the
 * cleanup that completes the binding.
 */
extern void functor_ref_lookup(vvp_net_t**ref, char*lab, bool track_input = false);

/*
 * This function schedules a lookup of the labeled instruction. The
 * code points to a code structure that points to the instruction
 * field that receives the result, and the label is the name to
 * lookup. The lookup will free the label text when it is done.
 *
 * The cptr2 flag tells the lookup to write the code pointer into the
 * cptr2 member of the code, instead of the cptr member.
 */
extern void code_label_lookup(struct vvp_code_s *code, char *label, bool cptr2,
                              bool required = false);
extern void compile_vpi_param_expr(char*param, unsigned argc,
				   vpiHandle*argv);
extern void compile_vpi_force_conn(char*label, uint64_t stmt_id,
				   unsigned long nlval, unsigned argc,
				   vpiHandle*argv);
extern void compile_vpi_force_operand(unsigned node_id,
				      unsigned parent_id, uint64_t stmt_id,
				      long kind, char*label, unsigned argc,
				      vpiHandle*argv);
extern void compile_vpi_port_conn(long index, long flags, unsigned argc,
				  vpiHandle*argv);
extern void compile_vpi_defparam(char*param, long file_idx, long lineno,
				 unsigned argc, vpiHandle*argv);
extern void compile_fsm_state(char*signal, uint64_t has_initializer, char*encodings);
extern void compile_vpi_contassign(char*label, long flags, long str0,
				   long str1, long file_idx, long lineno,
				   char*driver, unsigned argc, vpiHandle*argv);
extern void compile_vpi_alias_stmt(char*label, long file_idx, long lineno,
				   unsigned argc, struct symb_s*argv);
extern void compile_vpi_alias_index(char*label, char*parent, int64_t index,
                                    uint64_t prefix = 0, char*spelling = nullptr);
extern void compile_vpi_alias_member(char*label, char*parent, char*member,
                                     uint64_t offset, uint64_t width,
                                     uint64_t is_signed,
                                     std::vector<std::pair<int,int> >*dims);
extern void compile_vpi_alias_source(char*label, char*leaf, char*parent,
                                     uint64_t width, uint64_t is_signed);
extern void compile_vpi_alias_expr(char*label, uint64_t type, uint64_t op_type,
                                   uint64_t width, char*kind, char*thunk,
                                   char*decompile, const struct argv_s&args);
extern void compile_vpi_alias_expr_lazy_(char*label, uint64_t type,
                                         uint64_t op_type, uint64_t width,
                                         char*kind, char*thunk, char*decompile,
                                         unsigned argc, vpiHandle*argv);
extern void compile_link_vpi_aliases();
extern void compile_vpi_inst_array(char*name, unsigned long nconn,
				   unsigned argc, vpiHandle*argv);
extern void compile_vpi_inst_array_rank(char*name, unsigned long nconn,
					unsigned long rank, unsigned argc,
					vpiHandle*argv);
extern void compile_vpi_inst_array_finish(void);

/* A lazily evaluated VPI argument expression node (.vpi_expr). */
extern void compile_vpi_expr(char*label, long type, long op_type, long width,
			     char*kind, char*thunk, char*decompile,
			     unsigned argc, vpiHandle*argv);
extern void compile_vpi_func_ref(char*label, char kind,
				 unsigned vec4_stack, unsigned real_stack,
				 unsigned string_stack, unsigned object_stack);
extern bool vpip_vpi_func_ref_valid(vpiHandle handle, char kind,
				    unsigned vec4_stack, unsigned real_stack,
				    unsigned string_stack,
				    unsigned object_stack);
extern void compile_vpi_pla_output(char*label, uint64_t width, char*thunk);
extern void compile_vpi_pla_input(char*label, uint64_t width, char*thunk,
				 char*memory_probe, char*input_probe);

/*
 * The `compile_udp_def' function creates a UDP.  The `table' is a
 * NULL terminated array of char*, as assembled by `compile_udp_table'.
 * `compile_udp_table' is called with `table'==NULL to create a new
 * table, or with an existing table to append to.
 *
 * `compile_udp_functor' creates a mode-3 functor referring to the
 * labeled UDP.
 */

extern void compile_udp_def(int sequ, char*label, char *name,
			    unsigned nin, unsigned init, char **table);

extern void compile_udp_functor(char*label, char*type,
			       unsigned argc, struct symb_s*argv,
			       bool instance_delay = false);

extern char **compile_udp_table(char **table, char *row);

/*
 * Memory Instances, Ports, and Initialization
 */

extern void compile_var_array(char*label, char*name,
			      int last, int first,
			      int msb, int lsb, char signed_flag,
			      int storage_flag);
extern void compile_var2_array(char*label, char*name,
			      int last, int first,
			      int msb, int lsb, bool signed_flag,
			      int storage_flag);
extern void compile_real_array(char*label, char*name,
			       int last, int first, int storage_flag,
			       bool shortreal = false);
extern void compile_string_array(char*label, char*name,
				 int last, int first, int storage_flag);
extern void compile_object_array(char*label, char*name,
				 int last, int first, int storage_flag,
				 char*element_type = nullptr,
				 char*container_type = nullptr,
				 bool virtual_interface = false);
extern void compile_net_array(char*label, char*name,
			      int last, int first, int storage_flag);
extern void compile_array_alias(char*label, char*name, char*src);

  /* Index is a net. */
extern void compile_array_port(char*label, char*name, char*addr);
extern void compile_array_port(char*label, char*name, char*addr,
			       char*clock, char*enable, char*data,
			       long negedge);
  /* Index is a constant address */
extern void compile_array_port(char*label, char*name, long addr);
extern vvp_net_t*compile_array_object_port(char*name, unsigned addr);

extern void compile_array_cleanup(void);
extern void compile_packed_dims(char*label, char*layout);
extern bool vvp_parse_assoc_index_suffix(const char*type, unsigned&width,
					bool&is_signed, size_t&base_length);
extern void compile_vartype(char*label, char*text);
extern void compile_packed_vartype(char*label, char*text);
extern void compile_interconnect_vartype(char*label, uint64_t bit, char*text);
extern void compile_packed_typespec_ref(vpiHandle*slot, char*label, unsigned width);
extern void compile_property_vartype(char*label, uint64_t idx, char*text);
extern void compile_type_param(char*label, const char*name, char*type,
                               bool local_flag, long file_idx, long lineno);

/*
 * Compile the .ufunc statement.
 */
extern void compile_ufunc_real(char*label, char*code, unsigned wid,
			  unsigned argc, struct symb_s*argv,
			  unsigned portc, struct symb_s*portv,
			  char*scope_label, char*trigger_label);
extern void compile_ufunc_vec4(char*label, char*code, unsigned wid,
			  unsigned argc, struct symb_s*argv,
			  unsigned portc, struct symb_s*portv,
			  char*scope_label, char*trigger_label);
extern void compile_ufunc_resolver_vec4(char*label, char*code, unsigned wid,
			  unsigned argc, struct symb_s*argv,
			  unsigned portc, struct symb_s*portv,
			  char*scope_label, bool two_state,
			  unsigned islandc, struct symb_s*islandv);
extern void compile_ufunc_resolver_real(char*label, char*code, unsigned wid,
			  unsigned argc, struct symb_s*argv,
			  unsigned portc, struct symb_s*portv,
			  char*scope_label,
			  unsigned islandc, struct symb_s*islandv);
/*
 * Bind the island endpoints of every union resolver record (IEEE 1800
 * 4.9.5 across the enabled switches of a tran island). The link phase
 * calls this once all records, and so all islands, have been defined.
 */
extern void compile_link_island_resolvers(void);

/*
 * The compile_event function takes the parts of the event statement
 * and makes the various objects needed to simulate it. This includes
 * the functor that receives the signals and the event_t that holds
 * the threads.
 */
extern void compile_event(char*label, char*type,
			  unsigned argc, struct symb_s*argv);
extern void compile_event_order(char*label, unsigned argc,
				struct symb_s*argv);
extern void compile_event_order_dynamic(char*label, unsigned nevents);
extern void compile_named_event(char*label, char*type, int lifetime_flag=0,
				bool local_flag=false);
extern void compile_named_event_array(char*label, char*name,
                                      int lifetime_flag, unsigned base,
                                      long msb, long lsb, unsigned count);


/*
 * A code statement is a label, an opcode and up to 3 operands. There
 * are a few lexical types that the parser recognizes of the operands,
 * given by the ltype_e enumeration. The compile_code function takes
 * the label, mnemonic and parsed operands and writes a properly
 * formed instruction into the code space. The label is set into the
 * symbol table with the address of the instruction.
 */

#define OPERAND_MAX 3
enum ltype_e { L_NUMB, L_SYMB, L_STRING };

struct comp_operands_s {
      unsigned argc;
      struct {
	    enum ltype_e ltype;
	    union {
		  uint64_t numb;
		  struct symb_s symb;
		  const char   *text;
	    };
      } argv[OPERAND_MAX];
};

typedef struct comp_operands_s*comp_operands_t;

extern void compile_code(char*label, char*mnem, comp_operands_t opa);

extern void compile_file_line(char*label, long file_idx, long lineno,
                              char*description);

extern void compile_vpi_call(char*label, char*name,
			     bool func_as_task_err, bool func_as_task_warn,
			     long file_idx, long lineno,
			     unsigned argc, vpiHandle*argv,
			     unsigned vec4_stack,
			     unsigned real_stack,
			     unsigned string_stack,
			     unsigned object_stack,
			     unsigned defer_observed = 0,
			     const char*display_roles = 0);

/* Compile a function call. The vbit and vwid encode the return
   type. If the vwid >0, the return type is a vector. If the vwid is
   <0, the return type is -vpiRealConst or some other constant subtype
   code that represents the function type. */
extern void compile_vpi_func_call(char*label, char*name,
				  int val_type, unsigned val_wid,
				  long file_idx, long lineno,
				  unsigned argc, vpiHandle*argv,
				  unsigned vec4_stack,
				  unsigned real_stack,
				  unsigned string_stack,
				  unsigned object_stack);
extern void print_vpi_call_errors();

extern void compile_codelabel(char*label);

/*
 * The parser uses these functions to compile .scope statements.
 * The implementations of these live in the vpi_scope.cc file.
 */
extern void compile_scope_decl(char*typ, char*lab, char*nam, char*tnam,
                               char*par, long file_idx, long lineno,
                               long def_file_idx, long def_lineno,
                               long is_cell);
extern void compile_io_decl(long direction, char*name, char*formal);
extern void compile_seq_decl(char*name, char*owner = 0);
extern void compile_seq_decl_label(char*label, char*name);
extern void compile_seq_inst(char*label, char*decl_label);
extern void compile_scope_recall(char*sym);
extern void compile_scope_binding(char*library, char*config);
extern void compile_scope_defkey(char*key);
extern void compile_vpi_process(long type, long subtype, uint64_t root,
				bool has_root);
extern void compile_vpi_class_defn(char*label, uint64_t is_virtual);
extern void compile_vpi_class_method(char*name, uint64_t is_task,
				     uint64_t is_static);
extern void compile_vpi_class_constraint(char*name, uint64_t is_static,
					 uint64_t is_pure, uint64_t is_external);
struct class_member_range {
      bool empty;
      int left;
      int right;
};
using class_member_ranges = std::vector<class_member_range>;
extern void compile_vpi_class_member(char*name, int64_t kind, uint64_t qual,
				     uint64_t is_signed, uint64_t shape,
				     uint64_t size, uint64_t array_kind,
				     char*layout, uint64_t slot,
				     class_member_ranges*ranges);
extern void compile_vpi_class_typespec(char*label, uint64_t concrete);
extern void compile_vpi_class_runtime(char*label, char*scope);
extern void compile_vpi_class_extends(char*base, char*name);
extern void compile_vpi_class_base(char*base, char*builtin_name);
extern void compile_vpi_class_ctor(char*label, unsigned argc, vpiHandle*argv);
extern void compile_vpi_class_param(char*label, uint64_t by_name,
				    unsigned argc, vpiHandle*argv);
extern void compile_vpi_import(char*package, char*name);
extern void compile_stmt_node(uint64_t id, uint64_t parent, uint64_t type,
                              char*name, int blocking);
extern void compile_stmt_at(uint64_t id);
extern void compile_stmt_call(uint64_t id);
extern void compile_stmt_expect(uint64_t id, uint64_t pass_id, uint64_t fail_id,
				uint64_t line, char*file);
extern void compile_stmt_expect_spec(uint64_t id, char*clock_label,
				     char*expr_label);
extern void compile_vpi_stmt_body(uint64_t owner, uint64_t body);
extern void compile_vpi_stmt_for_scope(char*scope_label, uint64_t body_id);
extern void compile_vpi_3041_condition(uint64_t id, char*symbol, vpiHandle expr);
extern void compile_vpi_3042_operand(uint64_t id, uint64_t code, char*symbol,
				     vpiHandle expr);
extern void compile_vpi_3047_repeat(uint64_t id, char*symbol, vpiHandle expr);
extern void compile_vpi_nba_repeat(uint64_t id, uint64_t repeat_file,
				   uint64_t repeat_line, uint64_t event_file,
				   uint64_t event_line, char*symbol, vpiHandle expr,
				   bool array_word = false, uint64_t word = 0);
extern void compile_vpi_operand_lookup(vpiHandle*handle, char*label);

/*
 * The parser uses this function to declare a thread. The start_sym is
 * the start instruction, and must already be defined.
 */
extern void compile_thread(char*start_sym, char*flag, char*flag2, char*flag3);

/*
 * This function is called to create a var vector with the given name.
 *
 * The vpi_type_code argument of compile_variable() is one of the vpi
 * object codes that identify the type: vpiReg, vpiIntegerVar,
 * vpiIntVar, etc.
 */
extern void compile_variable(char*label, char*name,
			     int msb, int lsb, int vpi_type_code,
			     bool signed_flag, bool local_flag,
			     int lifetime_flag, bool decl_init = false);

/*
 * Declare a `ref' subroutine formal (IEEE 1800-2017 13.5.2). It holds
 * no value; %ref/bind points it at the caller's variable and every
 * access is forwarded there.
 */
extern void compile_ref_variable(char*label, char*name,
				 int msb, int lsb, bool local_flag);
extern void compile_ref_variable_2state(char*label, char*name,
                                        int msb, int lsb, bool local_flag);

/*
 * The same, for a `ref' formal whose underlying type is real -- needs a
 * real-flavored VPI handle rather than compile_ref_variable()'s integer
 * one (see the comment at its definition in words.cc).
 */
extern void compile_ref_variable_real(char*label, char*name, bool local_flag);
extern void compile_ref_variable_string(char*label, char*name, bool local_flag);

extern void compile_var_real(char*label, char*name, int lifetime_flag, int binary32);
extern void compile_var_string(char*label, char*name, int lifetime_flag);
extern void compile_var_darray(char*label, char*name, unsigned size,
			       int lifetime_flag, bool element_signed = false,
			       char*element_type = 0,
			       char*container_type = 0);
extern void compile_var_cobject(char*label, char*name, char*type,
				int lifetime_flag,
				bool virtual_interface = false,
				bool virtual_interface_modport = false,
				bool local_flag = false);
extern void compile_var_queue(char*label, char*name, unsigned size,
			      char*type, int lifetime_flag,
			      bool element_signed = false,
			      char*element_type = 0);

/*
 * This function is used to create a scope port
 * Current ONLY module ports are supported and ports exist purely
 * as meta-data for VPI queries (i.e. there is NO corresponding net etc)
 * as elaboration internally eliminates port-nets by directly connecting
 * nets connected through module ports.
 */

extern void compile_port_info( unsigned index, int vpi_direction, int vpi_port_type, unsigned width, const char *name, char* buffer );
extern void compile_port_info_evcd(unsigned port_index,
                                   unsigned component_index,
                                   unsigned width, char *name,
                                   char *left, char *right,
                                   unsigned fixture_width,
                                   unsigned fixture_base,
                                   unsigned fixture_connected,
                                   char *fixture,
                                   unsigned dut_width,
                                   unsigned dut_connected,
                                   char *dut);


/*
 * The compile_net function is called to create a .net vector with a
 * given name.
 *
 * The vpi_type_code argument of compile_net() is one of the vpi
 * object codes for the equivalent variable types. The supported codes
 * are:
 *   vpiLogic  -- 4-value logic
 *   vpiIntVar -- 2-value logic
 *  -vpiLogic  -- 8-value (i.e. strength aware) logic
 */
extern void compile_net(char*label, char*name, int msb, int lsb,
			int vpi_type_code, bool signed_flag, bool local_flag,
			unsigned argc, struct symb_s*argv);

extern void compile_net_real(char*label, char*name,
			     int msb, int lsb, bool local_flag,
			     unsigned argc, struct symb_s*argv);

extern void compile_netw(char*label, char*array_label, unsigned long array_addr,
			 int msb, int lsb, int vpi_type_code, bool signed_flag,
			 unsigned argc, struct symb_s*argv);

extern void compile_netw_real(char*label, char*array_symbol,
			      unsigned long array_addr,
			      int msb, int lsb,
			      unsigned argc, struct symb_s*argv);


extern void compile_island(char*label, char*type);
extern void compile_island_port(char*label, char*island, char*src);
extern void compile_island_import(char*label, char*island, char*src);
extern void compile_island_export(char*label, char*island);
extern void compile_island_cleanup(void);

extern void compile_island_tran(char*label);
extern void compile_island_tranif(int sense, char*island,
				  char*ba, char*bb, char*src, bool resistive,
				  char*desc, bool physical = false,
				  bool user_net = false);
extern void compile_island_tranvp(char*island, char*ba, char*bb,
				  unsigned width, unsigned part, unsigned off);

extern void delete_udp_symbols(void);

extern void compile_class_start(char*lab, char*nam, char*dispatch_prefix,
                                char*super_dispatch_prefix, unsigned nprop);
extern void compile_class_mark_struct(void);
extern void compile_class_mark_union(bool tagged);
extern void compile_class_property(
      unsigned idx, char*nam, char*typ,
      std::vector<std::pair<int,int> >*dimensions);
extern void compile_class_interface(char*dispatch_prefix);
extern void compile_class_static_property(unsigned idx, char*storage);
extern void compile_class_constraint(char*name, char*ir, uint64_t is_static);
extern void compile_class_constraint_dep(uint64_t kind, uint64_t property,
		uint64_t leaf);
extern void compile_class_constraint_call(uint64_t constraint, char*label,
		char*method, uint64_t width, uint64_t is_virtual);
extern void compile_class_covgrp_bin(uint64_t cp_idx, uint64_t prop_idx,
				     uint64_t lo, uint64_t hi,
				     uint64_t kind = 0, uint64_t tuple = 0,
				     uint64_t item_idx = 0,
				     uint64_t trans_repeat = 0,
				     uint64_t trans_min = 1,
				     uint64_t trans_max = 1,
				     uint64_t trans_alt = 0,
				     uint64_t trans_alt_count = 1,
				     uint64_t trans_family = 0xFFFFFFFFu,
				     uint64_t trans_base = 0,
				     uint64_t guard_idx = 0xFFFFFFFFu);
extern void compile_class_covgrp_wide_range(uint64_t idx, uint64_t width,
					    const std::vector<uint64_t>&words);
extern void compile_class_covgrp_dyn_bin(uint64_t cp_idx, uint64_t item_idx,
					 uint64_t kind, uint64_t family,
					 uint64_t array_size, char*name,
					 char*lo_ir, char*hi_ir,
					 uint64_t guard_idx = 0xFFFFFFFFu,
					 char*value_type = 0,
					 uint64_t trans_seq = 0,
					 uint64_t trans_term = 0,
					 uint64_t trans_repeat = 0,
					 uint64_t trans_min = 1,
					 uint64_t trans_max = 1);
extern void compile_class_covgrp_cross(uint64_t family, uint64_t item_idx,
				       uint64_t n_dims, uint64_t retain_auto);
extern void compile_class_covgrp_cross_term(uint64_t family, uint64_t dim,
					    uint64_t term_idx, uint64_t kind,
					    uint64_t source_id,
					    uint64_t source_aux);
extern void compile_class_covgrp_cross_bin(uint64_t family, uint64_t kind,
					   uint64_t target, uint64_t guard_idx,
					   char*name,
					   char*select_ir);
extern void compile_class_covgrp_item(uint64_t at_least, uint64_t weight,
			      uint64_t is_cross, char*name = 0,
			      char*weight_ir = 0,
			      uint64_t guardsrc = 0);
extern void compile_class_covgrp_options(uint64_t merge, uint64_t weight,
      uint64_t weight_prop, uint64_t get_inst, uint64_t get_inst_prop);
extern void compile_class_covgrp_option_values(uint64_t goal_prop,
					       uint64_t goal,
					       uint64_t comment_prop,
					       uint64_t name_prop,
			       char*comment, char*name);
extern void compile_class_covgrp_per_instance(uint64_t value,
      uint64_t property);
extern void compile_class_covgrp_type_weight(uint64_t weight);
extern void compile_class_covgrp_item_type_weight(uint64_t item_idx,
							  uint64_t weight);
extern void compile_class_covgrp_item_type_weight_prop(
	uint64_t item_idx, uint64_t property);
extern void compile_class_covgrp_item_options(uint64_t item_idx,
					      uint64_t at_least_prop,
					      uint64_t weight_prop);
extern void compile_class_covgrp_item_option_irs(uint64_t item_idx,
						 uint64_t auto_bin_max_prop,
						 char*at_least_ir,
						 char*auto_bin_max_ir);
extern void compile_class_covgrp_item_option_values(uint64_t item_idx,
						    uint64_t goal_prop,
						    uint64_t goal,
						    uint64_t comment_prop,
						    uint64_t cross_num_print_missing,
						    char*comment);
extern void compile_class_covgrp_item_guard(uint64_t item_idx,
					    uint64_t has_guard);
extern void compile_class_covgrp_parent(uint64_t prop);
extern void compile_class_covgrp_event(uint64_t prop, uint64_t edge = 0);
extern void compile_class_covgrp_src(uint64_t srcprop, uint64_t guardsrc);
extern void compile_class_covgrp_sample_ir(uint64_t cp, char*ir);
extern void compile_class_done(void);

#endif /* IVL_compile_H */

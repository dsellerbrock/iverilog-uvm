#ifndef IVL_sys_priv_H
#define IVL_sys_priv_H
/*
 * Copyright (c) 2002-2026 Stephen Williams (steve@icarus.com)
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

#include "vpi_config.h"
#include "sv_vpi_user.h"
#include <stddef.h>

/* Internal formatter return. SIZE excludes the buffer terminator. */
extern void vpip_set_counted_string_result(vpiHandle call, const char*value,
					   size_t size);

#define IS_MCD(mcd)     !((mcd)>>31&1)

/*
 * Context structure for PRNG in mt19937int.c
 */
struct context_s {
      int		mti;		/* the array for the state vector */
      unsigned long	mt[1023];	/* mti==N+1 means mt[N] is not init */
};

extern void sgenrand(struct context_s *context, unsigned long seed);
extern unsigned long genrand(struct context_s *context);

extern PLI_UINT64 timerec_to_time64(const struct t_vpi_time*timerec);

extern char *as_escaped(const char *arg);
extern char *get_filename(vpiHandle callh, const char *name, vpiHandle file);
extern char *get_filename_with_suffix(vpiHandle callh, const char*name,
				      vpiHandle file, const char*suff);
extern char *attach_suffix_to_filename(char *path, const char*suff);

extern void check_for_extra_args(vpiHandle argv, vpiHandle callh, const char *name,
                                 const char *arg_str, unsigned opt);

struct timeformat_info_s {
      int units;
      unsigned prec;
      char*suff;
      unsigned width;
};

extern struct timeformat_info_s timeformat_info;
extern void vpip_set_active_timeformat(vpiHandle call);

extern unsigned is_constant_obj(vpiHandle obj);
extern unsigned is_numeric_obj(vpiHandle obj);
extern unsigned is_string_obj(vpiHandle obj);
extern unsigned is_int_var_or_mem(vpiHandle obj);
extern unsigned is_variable(vpiHandle obj);

extern unsigned is_valid_fd_mcd(PLI_UINT32 fd_mcd);
extern unsigned get_fd_mcd_from_arg(PLI_UINT32 *fd_mcd, vpiHandle arg,
                                    vpiHandle callh, const char *name);

extern vpiHandle sys_func_module(vpiHandle obj);
extern int sys_is_design_element(vpiHandle obj);

extern void sys_monitor_fclose(PLI_UINT32 fd_mcd);

/* %p rendering for typed packed values. The result is a VPI string buffer. */
extern const char*vpip_format_packed_p(vpiHandle item);
extern void vpip_report_runtime_error(char*message, char*file, PLI_INT32 line);

/* Private store recipe for a PLA's packed output lvalue. */
struct vpip_pla_writer;
extern struct vpip_pla_writer* vpip_pla_bind_output(vpiHandle output);
extern int vpip_pla_write(struct vpip_pla_writer*writer, p_vpi_value value);
extern void vpip_pla_release_output(struct vpip_pla_writer*writer);
extern int vpip_pla_start(vpiHandle input, struct vpip_pla_writer*writer,
			 unsigned output_width,
			 int (*evaluate)(void*, const s_vpi_vecval*, s_vpi_vecval*),
			 void (*cleanup)(void*), void*data);

/* Private runtime support for associative-array $readmem/$writemem. */
extern int vpip_assoc_readmem_legal(vpiHandle array);
extern unsigned vpip_assoc_readmem_width(vpiHandle array);
extern unsigned vpip_assoc_readmem_index_width(vpiHandle array);
extern int vpip_assoc_string_index(vpiHandle array);
extern int vpip_format_p_push_id(long long id);
extern void vpip_format_p_pop_id(void);
extern const char* vpip_assoc_default_p(vpiHandle array);
extern vpiHandle vpip_assoc_readmem_typespec(vpiHandle array);
extern int vpip_assoc_readmem_in_range(vpiHandle array,
				      const struct t_vpi_vecval*key,
				      unsigned key_width, int start, int stop,
				      int has_start, int has_stop);
extern int vpip_assoc_readmem_put(vpiHandle array,
				 const struct t_vpi_vecval*key,
				 unsigned key_width, p_vpi_value value);
extern int vpip_assoc_writemem_key(vpiHandle array, unsigned position,
				  int start, int stop,
				  int has_start, int has_stop,
				  char*buffer, unsigned buffer_size);

/*
 * Words of a fixed unpacked array by flat position. A multidimensional
 * array (vpiRange gives two or more dimensions) is addressed row-major,
 * each dimension from low to high address (IEEE 1800-2023 21.4.3), as
 * positions 0..size-1, while VPI selects its words dimension by dimension
 * (38.19, 38.20). A one-dimensional array keeps its declared indexes.
 */
struct sys_flat_array {
      vpiHandle array;
      unsigned ndims;       /* 0 for a one-dimensional array */
      PLI_INT32*low;
      PLI_INT32*size;
      PLI_INT32*index;
};
extern void sys_flat_array_init(struct sys_flat_array*fa, vpiHandle array);
extern void sys_flat_array_free(struct sys_flat_array*fa);
	/* The word at ADDR (a flat position, or a declared index), or 0. */
extern vpiHandle sys_flat_array_word(struct sys_flat_array*fa, PLI_INT32 addr);
	/* The address range: 0..size-1, or the declared bounds. */
extern void sys_flat_array_range(struct sys_flat_array*fa,
				 PLI_INT32*left, PLI_INT32*right);
	/* One-off forms of the two above. */
extern vpiHandle sys_array_word(vpiHandle array, PLI_INT32 addr);
extern void sys_array_range(vpiHandle array, PLI_INT32*left, PLI_INT32*right);
	/* The constant select of array word WORD, by all of its indexes. */
extern vpiHandle sys_array_constant_word(vpiHandle word);

/*
 * The standard compiletf routines.
 */
extern PLI_INT32 sys_no_arg_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name);
extern PLI_INT32 sys_one_numeric_arg_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name);
extern PLI_INT32 sys_one_opt_numeric_arg_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name);
extern PLI_INT32 sys_two_numeric_args_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name);
extern PLI_INT32 sys_one_string_arg_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name);

/*
 * The standard put/return a value to the caller routines.
 */
extern void put_integer_value(vpiHandle callh, PLI_INT32 result);
extern void put_scalar_value(vpiHandle callh, PLI_INT32 result);

/*
 * The vpiType of ITEM, with an unpacked struct or union variable
 * (vpiStructVar/vpiUnionVar with vpiPacked 0, IEEE 1800 37.26) reported as
 * vpiClassVar: the system tasks walk those object-backed aggregates through
 * their class-variable path (vpiIsStruct, vpiMember).
 */
extern PLI_INT32 sys_object_vpi_type(vpiHandle item);

#endif /* IVL_sys_priv_H */

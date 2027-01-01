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


# include  "config.h"
# include  "delay.h"
# include  "arith.h"
# include  "compile.h"
# include  "vvp_island.h"
# include  "logic.h"
# include  "resolv.h"
# include  "udp.h"
# include  "symbols.h"
# include  "codes.h"
# include  "schedule.h"
# include  "vpi_priv.h"
# include  "vvp_net_sig.h"
# include  "parse_misc.h"
# include  "statistics.h"
# include  "class_type.h"
# include  "vvp_darray.h"
# include  "vvp_net_sig.h"
# include  "array.h"
# include  "schedule.h"
# include  <iostream>
# include  <list>
# include  <map>
# include  <set>
# include  <sstream>
# include  <string>
# include  <vector>
# include  <cstdlib>
# include  <cstring>
# include  <cassert>
# include  <climits>
# include  <stdint.h>

#ifdef __MINGW32__
#include <windows.h>
#endif

# include  "ivl_alloc.h"

unsigned compile_errors = 0;
static std::vector<vvp_code_t> deferred_assertion_registrations;
static std::vector<vvp_code_t> immediate_assertion_registrations;
static uint64_t decl_attribute_file_count = 0;

static void unresolved_warn_once(const char*kind, const char*label, const char*detail);

static std::string decode_vvp_string_(const char*text)
{
      std::string result;
      const char*end = text ? text + strlen(text) : 0;
      if (!text) return result;
      while (*text) {
	    if (static_cast<size_t>(end - text) >= 4 && text[0] == '\\'
		&& text[1] >= '0' && text[1] <= '7'
		&& text[2] >= '0' && text[2] <= '7'
		&& text[3] >= '0' && text[3] <= '7') {
		  unsigned value = (text[1] - '0') * 64
			+ (text[2] - '0') * 8 + (text[3] - '0');
		  result.push_back(static_cast<char>(value));
		  text += 4;
	    } else {
		  result.push_back(*text++);
	    }
      }
      return result;
}

/* Flag-bearing queue-slice opcodes. The original zero-operand spellings are
 * retained below so VVP files produced by earlier 13.x compilers remain
 * runnable; those legacy instructions interpret both bounds as signed. */
extern bool of_QSLICE_F(vthread_t thr, vvp_code_t code);
extern bool of_QSLICE_LEFT_F(vthread_t thr, vvp_code_t code);
extern bool of_QSLICE_IDX_Q_DOWN(vthread_t thr, vvp_code_t code);
extern bool of_QSLICE_IDX_Q_UP(vthread_t thr, vvp_code_t code);
extern bool of_QSLICE_LAST_F(vthread_t thr, vvp_code_t code);
extern bool of_QSLICE_OFF_F(vthread_t thr, vvp_code_t code);
extern bool of_QSIZE_STACK(vthread_t thr, vvp_code_t code);

/*
 * The opcode table lists all the code mnemonics, along with their
 * opcode and operand types. The table is written sorted by mnemonic
 * so that it can be searched by binary search. The opcode_compare
 * function is a helper function for that lookup.
 */

enum operand_e {
	/* Place holder for unused operand */
      OA_NONE,
	/* The operand is a number, an immediate unsigned integer */
      OA_NUMBER,
	/* The operand is a pointer to an array. */
      OA_ARR_PTR,
	/* The operand is a thread bit index or short integer */
      OA_BIT1,
      OA_BIT2,
	/* The operand is a pointer to code space */
      OA_CODE_PTR,
      OA_CODE_PTR2,
	/* The operand is a variable or net pointer */
      OA_FUNC_PTR,
	/* The operand is a second functor pointer */
      OA_FUNC_PTR2,
	/* The operand is a VPI handle */
      OA_VPI_PTR,
	/* The operand is a second VPI handle */
      OA_VPI_PTR2,
	/* String */
      OA_STRING,
	/* A validated destination-container element encoding. */
      OA_CONTAINER_STRING,
	/* Exact stream-to-container encodings, with an optional queue maximum. */
      OA_STREAM_DAR_STRING,
      OA_STREAM_QUEUE_STRING,
	/* Recursive destination layout for bit-stream casts to structs. */
      OA_STREAM_STRUCT_STRING,
	/* Fields of the descriptor used only by object splice /proto opcodes. */
      OA_CONTAINER_DATA_STRING,
      OA_CONTAINER_DATA_MAX,
      OA_CONTAINER_DATA_NESTED,
      OA_CONTAINER_DATA_PROTO,
	/* The wait_order opcode needs a functor and two code pointers. */
	  OA_WAIT_ORDER_NET,
	  OA_WAIT_ORDER_CODE,
	  OA_WAIT_ORDER_CODE2
};

struct opcode_table_s {
      const char*mnemonic;
      vvp_code_fun opcode;

      unsigned argc;
      enum operand_e argt[OPERAND_MAX];
};

static const struct opcode_table_s opcode_table[] = {
      { "%aa/copy/key/obj", of_AA_COPY_KEY_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/delete/all", of_AA_DELETE_ALL, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/delete/obj", of_AA_DELETE_OBJ, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/delete/str", of_AA_DELETE_STR, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/delete/v", of_AA_DELETE_V, 0, {OA_NONE,       OA_NONE,     OA_NONE} },
      { "%aa/exists/obj", of_AA_EXISTS_OBJ, 1, {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%aa/exists/sig/obj", of_AA_EXISTS_SIG_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/exists/sig/str", of_AA_EXISTS_SIG_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/exists/sig/v", of_AA_EXISTS_SIG_V, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/exists/str", of_AA_EXISTS_STR, 1, {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%aa/exists/v", of_AA_EXISTS_V, 1, {OA_NUMBER,     OA_NONE,     OA_NONE} },
      { "%aa/first/obj", of_AA_FIRST_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/first/sig/obj", of_AA_FIRST_SIG_OBJ, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/first/sig/str", of_AA_FIRST_SIG_STR, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/first/sig/sv", of_AA_FIRST_SIG_SV, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/first/sig/v", of_AA_FIRST_SIG_V, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/first/str", of_AA_FIRST_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/first/sv", of_AA_FIRST_SV, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/first/v", of_AA_FIRST_V, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/last/obj", of_AA_LAST_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/last/sig/obj", of_AA_LAST_SIG_OBJ, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/last/sig/str", of_AA_LAST_SIG_STR, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/last/sig/sv", of_AA_LAST_SIG_SV, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/last/sig/v", of_AA_LAST_SIG_V, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/last/str", of_AA_LAST_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/last/sv", of_AA_LAST_SV, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/last/v", of_AA_LAST_V, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/load/obj/obj", of_AA_LOAD_OBJ_OBJ, 0, {OA_NONE, OA_NONE,     OA_NONE} },
      { "%aa/load/obj/str", of_AA_LOAD_OBJ_STR, 0, {OA_NONE, OA_NONE,     OA_NONE} },
      { "%aa/load/obj/v", of_AA_LOAD_OBJ_V, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/load/r/obj", of_AA_LOAD_R_OBJ, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/load/r/str", of_AA_LOAD_R_STR, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/load/r/v", of_AA_LOAD_R_V, 0, {OA_NONE,       OA_NONE,     OA_NONE} },
      { "%aa/load/sig/obj/obj", of_AA_LOAD_SIG_OBJ_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/load/sig/obj/str", of_AA_LOAD_SIG_OBJ_STR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/load/sig/obj/v", of_AA_LOAD_SIG_OBJ_V, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/load/sig/r/obj", of_AA_LOAD_SIG_R_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/load/sig/str/obj", of_AA_LOAD_SIG_STR_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/load/sig/v/obj", of_AA_LOAD_SIG_V_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/load/str/obj", of_AA_LOAD_STR_OBJ, 0, {OA_NONE, OA_NONE,     OA_NONE} },
      { "%aa/load/str/str", of_AA_LOAD_STR_STR, 0, {OA_NONE, OA_NONE,     OA_NONE} },
      { "%aa/load/str/v", of_AA_LOAD_STR_V, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/load/v/obj", of_AA_LOAD_V_OBJ, 1, {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%aa/load/v/str", of_AA_LOAD_V_STR, 1, {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%aa/load/v/v", of_AA_LOAD_V_V, 1, {OA_BIT1,       OA_NONE,     OA_NONE} },
      { "%aa/loadk/obj/str", of_AA_LOADK_OBJ_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/loadk/obj/v", of_AA_LOADK_OBJ_V, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/loadk/r/obj", of_AA_LOADK_R_OBJ, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/loadk/r/str", of_AA_LOADK_R_STR, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/loadk/r/v", of_AA_LOADK_R_V, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/loadk/v/obj", of_AA_LOADK_V_OBJ, 1, {OA_BIT1,   OA_NONE,     OA_NONE} },
      { "%aa/loadk/v/str", of_AA_LOADK_V_STR, 1, {OA_BIT1,   OA_NONE,     OA_NONE} },
      { "%aa/loadk/v/v", of_AA_LOADK_V_V, 1, {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%aa/loadlv/o/q/obj", of_AA_LOADLV_O_Q_OBJ, 1, {OA_STRING, OA_NONE, OA_NONE} },
      { "%aa/loadlv/o/q/str", of_AA_LOADLV_O_Q_STR, 1, {OA_STRING, OA_NONE, OA_NONE} },
      { "%aa/loadlv/o/q/v",   of_AA_LOADLV_O_Q_V,   1, {OA_STRING, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/obj/obj", of_AA_LOADLV_SIG_OBJ_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/obj/str", of_AA_LOADLV_SIG_OBJ_STR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/obj/v", of_AA_LOADLV_SIG_OBJ_V, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/q/obj", of_AA_LOADLV_SIG_Q_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/q/str", of_AA_LOADLV_SIG_Q_STR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/loadlv/sig/q/v", of_AA_LOADLV_SIG_Q_V, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/new/default/obj", of_AA_NEW_DEFAULT_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/new/default/r", of_AA_NEW_DEFAULT_R, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/new/default/str", of_AA_NEW_DEFAULT_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/new/default/v", of_AA_NEW_DEFAULT_V, 1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%aa/next/obj", of_AA_NEXT_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/next/sig/obj", of_AA_NEXT_SIG_OBJ, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/next/sig/str", of_AA_NEXT_SIG_STR, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/next/sig/sv", of_AA_NEXT_SIG_SV, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/next/sig/v", of_AA_NEXT_SIG_V, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/next/str", of_AA_NEXT_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/next/sv", of_AA_NEXT_SV, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/next/v", of_AA_NEXT_V, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/prev/obj", of_AA_PREV_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/prev/sig/obj", of_AA_PREV_SIG_OBJ, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/prev/sig/str", of_AA_PREV_SIG_STR, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/prev/sig/sv", of_AA_PREV_SIG_SV, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/prev/sig/v", of_AA_PREV_SIG_V, 2, {OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%aa/prev/str", of_AA_PREV_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/prev/sv", of_AA_PREV_SV, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/prev/v", of_AA_PREV_V, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/set/default/obj", of_AA_SET_DEFAULT_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/set/default/r", of_AA_SET_DEFAULT_R, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/set/default/str", of_AA_SET_DEFAULT_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%aa/set/default/v", of_AA_SET_DEFAULT_V, 1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%aa/store/obj/obj", of_AA_STORE_OBJ_OBJ, 0, {OA_NONE, OA_NONE,   OA_NONE} },
      { "%aa/store/obj/str", of_AA_STORE_OBJ_STR, 0, {OA_NONE, OA_NONE,   OA_NONE} },
      { "%aa/store/obj/v", of_AA_STORE_OBJ_V, 0, {OA_NONE,   OA_NONE,   OA_NONE} },
      { "%aa/store/r/obj", of_AA_STORE_R_OBJ, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/store/r/str", of_AA_STORE_R_STR, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%aa/store/r/v", of_AA_STORE_R_V, 0, {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%aa/store/sig/obj/obj", of_AA_STORE_SIG_OBJ_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/store/sig/obj/str", of_AA_STORE_SIG_OBJ_STR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/store/sig/obj/v", of_AA_STORE_SIG_OBJ_V, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/store/sig/r/obj", of_AA_STORE_SIG_R_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/store/sig/str/obj", of_AA_STORE_SIG_STR_OBJ, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%aa/store/sig/v/obj", of_AA_STORE_SIG_V_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/store/str/obj", of_AA_STORE_STR_OBJ, 0, {OA_NONE, OA_NONE,   OA_NONE} },
      { "%aa/store/str/str", of_AA_STORE_STR_STR, 0, {OA_NONE, OA_NONE,   OA_NONE} },
      { "%aa/store/str/v", of_AA_STORE_STR_V, 0, {OA_NONE,   OA_NONE,   OA_NONE} },
      { "%aa/store/v/obj", of_AA_STORE_V_OBJ, 1, {OA_BIT1,   OA_NONE,     OA_NONE} },
      { "%aa/store/v/str", of_AA_STORE_V_STR, 1, {OA_BIT1,   OA_NONE,     OA_NONE} },
      { "%aa/store/v/v", of_AA_STORE_V_V, 1, {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%aa/viv/o/obj", of_AA_VIV_O_OBJ, 1, {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%aa/viv/o/str", of_AA_VIV_O_STR, 1, {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%aa/viv/o/v",   of_AA_VIV_O_V,   1, {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%aa/viv/sig/obj", of_AA_VIV_SIG_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/viv/sig/str", of_AA_VIV_SIG_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%aa/viv/sig/v", of_AA_VIV_SIG_V, 2, {OA_FUNC_PTR, OA_BIT1,     OA_NONE} },
      { "%abs/wr", of_ABS_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%add",    of_ADD,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%add/wr", of_ADD_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%addi",   of_ADDI,   3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%alloc",  of_ALLOC,  1,  {OA_VPI_PTR,  OA_NONE,     OA_NONE} },
      { "%alloc/rs_lane", of_ALLOC_RS_LANE, 2, {OA_VPI_PTR, OA_BIT1, OA_NONE} },
      { "%and",    of_AND,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%and/r",  of_ANDR,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%and/s",  of_AND_S,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%append/qo/obj", of_APPEND_QO_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%append/qo/obj/darray", of_APPEND_QO_OBJ_DARRAY, 1,
	{OA_CONTAINER_STRING, OA_NONE, OA_NONE} },
      { "%append/qo/obj/darray/proto", of_APPEND_QO_OBJ_DARRAY_PROTO, 2,
	{OA_CONTAINER_DATA_STRING, OA_CONTAINER_DATA_PROTO, OA_NONE} },
      { "%append/qo/obj/queue", of_APPEND_QO_OBJ_QUEUE, 2,
	{OA_CONTAINER_DATA_STRING, OA_CONTAINER_DATA_MAX, OA_NONE} },
      { "%append/qo/obj/queue/proto", of_APPEND_QO_OBJ_QUEUE_PROTO, 3,
	{OA_CONTAINER_DATA_STRING, OA_CONTAINER_DATA_MAX,
	 OA_CONTAINER_DATA_PROTO} },
      { "%append/qo/r",   of_APPEND_QO_R,   0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%append/qo/str", of_APPEND_QO_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%append/qo/v",   of_APPEND_QO_V,   1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%append/qobj/obj", of_APPEND_QOBJ_OBJ, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%append/qobj/r",   of_APPEND_QOBJ_R,   2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%append/qobj/str", of_APPEND_QOBJ_STR, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%append/qobj/v",   of_APPEND_QOBJ_V,   3, {OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%assert/register", of_ASSERT_REGISTER, 2, {OA_STRING, OA_VPI_PTR2, OA_NONE} },
      { "%assign/ar",of_ASSIGN_AR,2,{OA_ARR_PTR,OA_BIT1,     OA_NONE} },
      { "%assign/ar/d",of_ASSIGN_ARD,2,{OA_ARR_PTR,OA_BIT1,  OA_NONE} },
      { "%assign/ar/e",of_ASSIGN_ARE,1,{OA_ARR_PTR,OA_NONE,  OA_NONE} },
      { "%assign/prop/v", of_ASSIGN_PROP_V, 3, {OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/bits", of_ASSIGN_PROP_V_BITS, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/bits/ux", of_ASSIGN_PROP_V_BITSUX, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/bits/x", of_ASSIGN_PROP_V_BITSX, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/i", of_ASSIGN_PROP_V_I, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/i/bits/ux", of_ASSIGN_PROP_V_I_BITSUX, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/prop/v/i/bits/x", of_ASSIGN_PROP_V_I_BITSX, 3,
	{OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%assign/vec4",      of_ASSIGN_VEC4,       2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%assign/vec4/a/d",  of_ASSIGN_VEC4_A_D,   3, {OA_ARR_PTR,  OA_BIT1, OA_BIT2} },
      { "%assign/vec4/a/e",  of_ASSIGN_VEC4_A_E,   2, {OA_ARR_PTR,  OA_BIT1, OA_NONE} },
      { "%assign/vec4/d",    of_ASSIGN_VEC4D,      2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%assign/vec4/e",    of_ASSIGN_VEC4E,      1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%assign/vec4/off/d",of_ASSIGN_VEC4_OFF_D, 3, {OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%assign/vec4/off/e",of_ASSIGN_VEC4_OFF_E, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%assign/wr",  of_ASSIGN_WR, 2,{OA_VPI_PTR, OA_BIT1, OA_NONE} },
      { "%assign/wr/d",of_ASSIGN_WRD,2,{OA_VPI_PTR, OA_BIT1, OA_NONE} },
      { "%assign/wr/e",of_ASSIGN_WRE,1,{OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%assoc/check/size", of_ASSOC_CHECK_SIZE, 2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%blend",    of_BLEND,   0,  {OA_NONE,  OA_NONE,     OA_NONE} },
      { "%blend/wr", of_BLEND_WR,0,  {OA_NONE,  OA_NONE,     OA_NONE} },
      { "%box/real", of_BOX_REAL,0,  {OA_NONE,  OA_NONE,     OA_NONE} },
      { "%box/str",  of_BOX_STR, 0,  {OA_NONE,  OA_NONE,     OA_NONE} },
      { "%box/vec4", of_BOX_VEC4,1,  {OA_NUMBER,OA_NONE,     OA_NONE} },
      { "%box/vec4/t", of_BOX_VEC4_T,3,{OA_NUMBER,OA_BIT1,     OA_BIT2} },
      { "%breakpoint", of_BREAKPOINT, 0,  {OA_NONE, OA_NONE, OA_NONE} },
      { "%callf/obj",       of_CALLF_OBJ,       2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/obj/v",     of_CALLF_OBJ_V,     2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/real",      of_CALLF_REAL,      2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/real/v",    of_CALLF_REAL_V,    2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/str",       of_CALLF_STR,       2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/str/v",     of_CALLF_STR_V,     2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/vec4",      of_CALLF_VEC4,      2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/vec4/v",    of_CALLF_VEC4_V,    2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/void",      of_CALLF_VOID,      2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%callf/void/v",    of_CALLF_VOID_V,    2,{OA_CODE_PTR2,OA_VPI_PTR, OA_NONE} },
      { "%cassign/link",    of_CASSIGN_LINK,    2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%cassign/queue",   of_CASSIGN_QUEUE,   2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%cassign/seed",    of_CASSIGN_SEED,    1,{OA_FUNC_PTR,OA_NONE,     OA_NONE} },
      { "%cassign/vec4",    of_CASSIGN_VEC4,    1,{OA_FUNC_PTR,OA_NONE,     OA_NONE} },
      { "%cassign/vec4/off",of_CASSIGN_VEC4_OFF,2,{OA_FUNC_PTR,OA_BIT1,     OA_NONE} },
      { "%cassign/wr",  of_CASSIGN_WR,  1,{OA_FUNC_PTR,OA_NONE,     OA_NONE} },
      { "%cast/vec2/dar", of_CAST_VEC2_DAR, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%cast/vec4/dar", of_CAST_VEC4_DAR, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%cast/vec4/str", of_CAST_VEC4_STR, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%cast2",   of_CAST2,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%clip/vec4/b",of_CLIP_VEC4_BOUND,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%clip/vec4/d",of_CLIP_VEC4_DYNAMIC,2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%cmp/cont", of_CMPCONT, 0, {OA_NONE,    OA_NONE,     OA_NONE} },
      { "%cmp/e",   of_CMPE,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/ne",  of_CMPNE,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/obj", of_CMPOBJ, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/s",   of_CMPS,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/str", of_CMPSTR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/u",   of_CMPU,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/we",  of_CMPWE,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/wne", of_CMPWNE, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/wr",  of_CMPWR,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/x",   of_CMPX,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmp/z",   of_CMPZ,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%cmpi/e",  of_CMPIE,  3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%cmpi/ne", of_CMPINE, 3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%cmpi/s",  of_CMPIS,  3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%cmpi/u",  of_CMPIU,  3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%comb/begin",    of_COMB_BEGIN,    0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%comb/end",      of_COMB_END,      0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%comb/register", of_COMB_REGISTER, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%concat/str",  of_CONCAT_STR,  0,{OA_NONE,  OA_NONE,  OA_NONE} },
      { "%concat/vec4", of_CONCAT_VEC4, 0,{OA_NONE,  OA_NONE,  OA_NONE} },
      { "%concati/str", of_CONCATI_STR, 1,{OA_STRING,OA_NONE,  OA_NONE} },
      { "%concati/vec4",of_CONCATI_VEC4,3,{OA_BIT1,  OA_BIT2,  OA_NUMBER} },
      { "%constraint_mode", of_CONSTRAINT_MODE, 1,{OA_NUMBER, OA_NONE,OA_NONE} },
      { "%constraint_mode/all", of_CONSTRAINT_MODE_ALL, 0,{OA_NONE, OA_NONE,OA_NONE} },
      { "%constraint_mode/get", of_CONSTRAINT_MODE_GET, 1,{OA_NUMBER, OA_NONE,OA_NONE} },
      { "%container/bytes/a",of_CONTAINER_BYTES_A,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%container/bytes/q",of_CONTAINER_BYTES_Q,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%container/layout/q",of_CONTAINER_LAYOUT_Q,1,
	{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%container/to/queue",of_CONTAINER_TO_QUEUE,2,
	{OA_CONTAINER_DATA_STRING,OA_CONTAINER_DATA_MAX,OA_NONE} },
      { "%copyout/context",of_COPYOUT_CONTEXT,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%copyout/enter",of_COPYOUT_ENTER,1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%copyout/leave",of_COPYOUT_LEAVE,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/get_all", of_COVGRP_GET_ALL, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/get_coverage", of_COVGRP_GET_COVERAGE, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/get_coverage/fallback", of_COVGRP_GET_COVERAGE_FALLBACK, 2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%covgrp/get_coverage/fallback/ref", of_COVGRP_GET_COVERAGE_FALLBACK_REF, 2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%covgrp/get_coverage/ref", of_COVGRP_GET_COVERAGE_REF, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/get_inst_coverage", of_COVGRP_GET_INST_COVERAGE, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/get_inst_coverage/ref", of_COVGRP_GET_INST_COVERAGE_REF, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/item/get_coverage", of_COVGRP_ITEM_GET_COVERAGE, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/item/get_coverage/ref", of_COVGRP_ITEM_GET_COVERAGE_REF, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/item/get_inst_coverage", of_COVGRP_ITEM_GET_INST_COVERAGE, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/item/get_inst_coverage/ref", of_COVGRP_ITEM_GET_INST_COVERAGE_REF, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/item/start", of_COVGRP_ITEM_START, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/item/stop", of_COVGRP_ITEM_STOP, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%covgrp/options/init", of_COVGRP_OPTIONS_INIT, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/sample",  of_COVGRP_SAMPLE,   2,{OA_NUMBER, OA_BIT1,OA_NONE} },
      { "%covgrp/sample/all", of_COVGRP_SAMPLE_ALL, 1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%covgrp/sample/dyn", of_COVGRP_SAMPLE_DYN, 3,{OA_BIT1,OA_VPI_PTR,OA_BIT2} },
      { "%covgrp/sample/embedded", of_COVGRP_SAMPLE_EMBEDDED, 3,{OA_VPI_PTR,OA_BIT1,OA_BIT2} },
      { "%covgrp/sample/embedded_prop", of_COVGRP_SAMPLE_EMBEDDED_PROP, 2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%covgrp/start",   of_COVGRP_START,    0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/stop",    of_COVGRP_STOP,     0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/strobe/wait", of_COVGRP_STROBE_WAIT, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%covgrp/type/get_coverage", of_COVGRP_TYPE_GET_COVERAGE, 2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%covgrp/type/get_coverage/ref", of_COVGRP_TYPE_GET_COVERAGE_REF, 2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%cvt/r32",  of_CVT_R32, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%cvt/rv",   of_CVT_RV,  0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%cvt/rv/s", of_CVT_RV_S,0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%cvt/rv32", of_CVT_RV32,0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%cvt/rv32/s",of_CVT_RV32_S,0,{OA_NONE,  OA_NONE,     OA_NONE} },
      { "%cvt/sr", of_CVT_SR, 1,  {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%cvt/ur", of_CVT_UR, 1,  {OA_BIT1,     OA_NONE,     OA_NONE} },
      { "%cvt/vr", of_CVT_VR, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%dar/elem/proto",of_DAR_ELEM_PROTO,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%dar/fill/new",of_DAR_FILL_NEW,2,{OA_BIT1,OA_STRING,OA_NONE} },
      { "%deassign",of_DEASSIGN,3,{OA_FUNC_PTR, OA_BIT1,     OA_BIT2} },
      { "%deassign/wr",of_DEASSIGN_WR,1,{OA_FUNC_PTR, OA_NONE,     OA_NONE} },
      { "%debug/thr",  of_DEBUG_THR,  1,{OA_STRING,   OA_NONE,     OA_NONE} },
      { "%defer/cancel/label",of_DEFER_CANCEL_LABEL,1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%defer/cancel/process",of_DEFER_CANCEL_PROCESS,1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%defer/capture",of_DEFER_CAPTURE,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%defer/enqueue",of_DEFER_ENQUEUE,2,{OA_CODE_PTR2,OA_VPI_PTR,OA_NONE} },
      { "%defer/enqueue/key",of_DEFER_ENQUEUE_KEY,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%defer/enqueue/taskkey",of_DEFER_ENQUEUE_TASK_KEY,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%defer/final",of_DEFER_FINAL,2,{OA_CODE_PTR2,OA_VPI_PTR,OA_NONE} },
      { "%defer/final/key",of_DEFER_FINAL_KEY,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%defer/final/taskkey",of_DEFER_FINAL_TASK_KEY,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%defer/register",of_DEFER_REGISTER,2,{OA_STRING,OA_VPI_PTR2,OA_NONE} },
      { "%delay",  of_DELAY,  2,  {OA_BIT1,     OA_BIT2,     OA_NONE} },
      { "%delayx", of_DELAYX, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%delete/elem",of_DELETE_ELEM,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%delete/o/elem",of_DELETE_O_ELEM,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%delete/o/obj",of_DELETE_O_OBJ,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%delete/obj",of_DELETE_OBJ,1,{OA_FUNC_PTR,OA_NONE,  OA_NONE} },
      { "%delete/tail",of_DELETE_TAIL,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%dim/push", of_DIM_PUSH, 2, {OA_BIT1,   OA_BIT2,     OA_NONE} },
      { "%disable",  of_DISABLE, 1, {OA_VPI_PTR,OA_NONE,     OA_NONE} },
      { "%disable/flow", of_DISABLE_FLOW, 1, {OA_VPI_PTR,OA_NONE, OA_NONE} },
      { "%disable/flow/child", of_DISABLE_FLOW_CHILD, 1, {OA_VPI_PTR,OA_NONE, OA_NONE} },
      { "%disable/fork",of_DISABLE_FORK,0,{OA_NONE,OA_NONE,  OA_NONE} },
      { "%div",      of_DIV,     0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%div/s",    of_DIV_S,   0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%div/wr",   of_DIV_WR,  0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%dpi/call/ptr",  of_DPI_CALL_PTR,  2,{OA_STRING, OA_BIT1,   OA_NONE} },
      { "%dpi/call/real", of_DPI_CALL_REAL, 2,{OA_STRING, OA_BIT1,   OA_NONE} },
      { "%dpi/call/shortreal",of_DPI_CALL_SHORTREAL,2,{OA_STRING,OA_BIT1,OA_NONE} },
      { "%dpi/call/str",  of_DPI_CALL_STR,  2,{OA_STRING, OA_BIT1,   OA_NONE} },
      { "%dpi/call/task", of_DPI_CALL_TASK, 2,{OA_STRING, OA_BIT1,   OA_NONE} },
      { "%dpi/call/task/ack",of_DPI_CALL_TASK_ACK,2,{OA_STRING,OA_BIT1,OA_NONE} },
      { "%dpi/call/vec4", of_DPI_CALL_VEC4, 3,{OA_STRING, OA_BIT1,   OA_BIT2} },
      { "%dpi/call/void", of_DPI_CALL_VOID, 2,{OA_STRING, OA_BIT1,   OA_NONE} },
      { "%dup/obj",  of_DUP_OBJ, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%dup/obj/ref", of_DUP_OBJ_REF, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%dup/real", of_DUP_REAL,0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%dup/str",  of_DUP_STR, 0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%dup/vec4", of_DUP_VEC4,0, {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%end",    of_END,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%evctl",  of_EVCTL,  2,  {OA_FUNC_PTR, OA_BIT1,     OA_NONE} },
      { "%evctl/c",of_EVCTLC, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%evctl/i",of_EVCTLI, 2,  {OA_FUNC_PTR, OA_BIT1,     OA_NONE} },
      { "%evctl/recipe",of_EVCTL_RECIPE,2,{OA_CODE_PTR,OA_BIT1,OA_NONE} },
      { "%evctl/s",of_EVCTLS, 2,  {OA_FUNC_PTR, OA_BIT1,     OA_NONE} },
      { "%evctl/sync", of_EVCTL_SYNC, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%evctl/vif/anyedge",of_EVCTLVIF_ANYEDGE,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/anyedge/i",of_EVCTLVIF_ANYEDGE_I,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/anyedge/s",of_EVCTLVIF_ANYEDGE_S,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/negedge",of_EVCTLVIF_NEGEDGE,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/negedge/i",of_EVCTLVIF_NEGEDGE_I,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/negedge/s",of_EVCTLVIF_NEGEDGE_S,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/posedge",of_EVCTLVIF_POSEDGE,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/posedge/i",of_EVCTLVIF_POSEDGE_I,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%evctl/vif/posedge/s",of_EVCTLVIF_POSEDGE_S,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%event",    of_EVENT,    1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%event/assign",of_EVENT_ASSIGN,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%event/assign/arr",of_EVENT_ASSIGN_ARR,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%event/assign/null",of_EVENT_ASSIGN_NULL,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%event/bridge",of_EVENT_BRIDGE,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%event/bridge/recipe",of_EVENT_BRIDGE_RECIPE,1,{OA_CODE_PTR,OA_NONE,OA_NONE} },
      { "%event/cmp",of_EVENT_CMP,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%event/expr/freeze/jump/v",of_EVENT_EXPR_FREEZE_JUMP_VEC4,2,{OA_CODE_PTR,OA_BIT1,OA_NONE} },
      { "%event/expr/freeze/v",of_EVENT_EXPR_FREEZE_VEC4,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/expr/load/o",of_EVENT_EXPR_LOAD_OBJECT,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/expr/load/v",of_EVENT_EXPR_LOAD_VEC4,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%event/expr/return",of_EVENT_EXPR_RETURN,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/expr/save/o",of_EVENT_EXPR_SAVE_OBJECT,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/expr/save/v",of_EVENT_EXPR_SAVE_VEC4,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/expr/watch/triggered",of_EVENT_EXPR_WATCH_TRIGGERED,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%event/handle/load",of_EVENT_HANDLE_LOAD,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%event/handle/load/arr",of_EVENT_HANDLE_LOAD_ARR,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%event/handle/load/obj",of_EVENT_HANDLE_LOAD_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%event/isnull",of_EVENT_ISNULL,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%event/nb", of_EVENT_NB, 2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%evt/arr",   of_EVT_ARR,    2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%evt/arr/nb",of_EVT_ARR_NB, 3, {OA_NUMBER, OA_BIT1, OA_BIT2} },
      { "%evt/handle",of_EVT_HANDLE,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%evt/handle/nb",of_EVT_HANDLE_NB,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%evt/obj",   of_EVT_OBJ,    1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%evt/obj/nb",of_EVT_OBJ_NB, 2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%evtest",   of_EVTEST,   1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%evtest/arr",of_EVTEST_ARR, 2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%evtest/handle", of_EVTEST_HANDLE, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%evtest/obj",of_EVTEST_OBJ, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%fill/dar/obj/obj", of_FILL_DAR_OBJ_OBJ, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%fill/dar/obj/real",of_FILL_DAR_OBJ_REAL,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%fill/dar/obj/str", of_FILL_DAR_OBJ_STR, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%fill/dar/obj/vec4",of_FILL_DAR_OBJ_VEC4,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%flag_get/vec4", of_FLAG_GET_VEC4, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%flag_inv",      of_FLAG_INV,      1, {OA_BIT1,   OA_NONE, OA_NONE} },
      { "%flag_mov",      of_FLAG_MOV,      2, {OA_BIT1,   OA_BIT2, OA_NONE} },
      { "%flag_or",       of_FLAG_OR,       2, {OA_BIT1,   OA_BIT2, OA_NONE} },
      { "%flag_set/imm",  of_FLAG_SET_IMM,  2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%flag_set/vec4", of_FLAG_SET_VEC4, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%flow/pending/break", of_FLOW_PENDING_BREAK, 1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%flow/pending/continue", of_FLOW_PENDING_CONTINUE, 1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%force/link",    of_FORCE_LINK,2,{OA_FUNC_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%force/link/a",  of_FORCE_LINK_A,2,{OA_ARR_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%force/link/obj",of_FORCE_LINK_OBJ,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%force/link/off",of_FORCE_LINK_OFF,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%force/link/prop",of_FORCE_LINK_PROP,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%force/obj",     of_FORCE_OBJ,     1,{OA_FUNC_PTR, OA_NONE,      OA_NONE} },
      { "%force/prop/r",  of_FORCE_PROP_R,  2,{OA_FUNC_PTR, OA_BIT1,      OA_NONE} },
      { "%force/prop/r/i",of_FORCE_PROP_R_I,3,{OA_FUNC_PTR, OA_BIT1,      OA_BIT2} },
      { "%force/prop/v",  of_FORCE_PROP_V,  3,{OA_FUNC_PTR, OA_BIT1,      OA_BIT2} },
      { "%force/prop/v/i",of_FORCE_PROP_V_I,3,{OA_FUNC_PTR, OA_BIT1,      OA_BIT2} },
      { "%force/vec4",    of_FORCE_VEC4,    1,{OA_FUNC_PTR, OA_NONE,      OA_NONE} },
      { "%force/vec4/a",  of_FORCE_VEC4_A,  2,{OA_ARR_PTR, OA_BIT1,       OA_NONE} },
      { "%force/vec4/off",of_FORCE_VEC4_OFF,2,{OA_FUNC_PTR, OA_BIT1,      OA_NONE} },
      { "%force/vec4/off/d",of_FORCE_VEC4_OFF_D,3,{OA_FUNC_PTR, OA_BIT1,  OA_BIT2} },
      { "%force/wr",      of_FORCE_WR,      1,{OA_FUNC_PTR, OA_NONE,      OA_NONE} },
      { "%fork",   of_FORK,   2,  {OA_CODE_PTR2,OA_VPI_PTR,  OA_NONE} },
      { "%fork/event_begin", of_FORK_EVENT_BEGIN, 1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%fork/event_end", of_FORK_EVENT_END, 2, {OA_VPI_PTR, OA_CODE_PTR2, OA_NONE} },
      { "%fork/p", of_FORK_P, 2,  {OA_CODE_PTR2,OA_VPI_PTR,  OA_NONE} },
      { "%fork/v", of_FORK_V, 2,  {OA_CODE_PTR2,OA_VPI_PTR,  OA_NONE} },
      { "%frame_enter", of_FRAME_ENTER, 1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%frame_exit",  of_FRAME_EXIT,  1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%free",   of_FREE,   1,  {OA_VPI_PTR,  OA_NONE,     OA_NONE} },
      { "%free/rs_lane", of_FREE_RS_LANE, 2, {OA_VPI_PTR, OA_BIT1, OA_NONE} },
      { "%function/deferred/check", of_FUNCTION_DEFERRED_CHECK, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%get_randstate", of_GET_RANDSTATE, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%global/past/defer", of_GLOBAL_PAST_DEFER, 1,{OA_CODE_PTR, OA_NONE, OA_NONE} },
      { "%global/past/load/real", of_GLOBAL_PAST_LOAD_REAL, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%global/past/load/str", of_GLOBAL_PAST_LOAD_STR, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%global/past/load/vec4", of_GLOBAL_PAST_LOAD_VEC4, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%global/past/store/real", of_GLOBAL_PAST_STORE_REAL, 2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%global/past/store/str", of_GLOBAL_PAST_STORE_STR, 2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%global/past/store/vec4", of_GLOBAL_PAST_STORE_VEC4, 2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%hist/on", of_HIST_ON, 1, {OA_FUNC_PTR, OA_NONE,    OA_NONE} },
      { "%hist/on/av", of_HIST_ON_AV, 1, {OA_ARR_PTR, OA_NONE,  OA_NONE} },
      { "%inside/arr", of_INSIDE_ARR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%inside/arr/o", of_INSIDE_ARR_O, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%inside/arr/o/str", of_INSIDE_ARR_O_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%inside/arr/str", of_INSIDE_ARR_STR, 1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%inv",    of_INV,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%ix/add", of_IX_ADD, 3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%ix/getv",of_IX_GETV,2,  {OA_BIT1,     OA_FUNC_PTR, OA_NONE} },
      { "%ix/getv/s",of_IX_GETV_S,2, {OA_BIT1,   OA_FUNC_PTR, OA_NONE} },
      { "%ix/load",of_IX_LOAD,3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%ix/mov", of_IX_MOV, 2,  {OA_BIT1,     OA_BIT2,     OA_NONE} },
      { "%ix/mul", of_IX_MUL, 3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%ix/sub", of_IX_SUB, 3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%ix/vec4",  of_IX_VEC4,  1,  {OA_NUMBER,   OA_NONE, OA_NONE} },
      { "%ix/vec4/s",of_IX_VEC4_S,1,  {OA_NUMBER,   OA_NONE, OA_NONE} },
      { "%jmp",    of_JMP,    1,  {OA_CODE_PTR, OA_NONE,     OA_NONE} },
      { "%jmp/0",  of_JMP0,   2,  {OA_CODE_PTR, OA_BIT1,     OA_NONE} },
      { "%jmp/0xz",of_JMP0XZ, 2,  {OA_CODE_PTR, OA_BIT1,     OA_NONE} },
      { "%jmp/1",  of_JMP1,   2,  {OA_CODE_PTR, OA_BIT1,     OA_NONE} },
      { "%jmp/1xz",of_JMP1XZ, 2,  {OA_CODE_PTR, OA_BIT1,     OA_NONE} },
      { "%jmp/flowbrk", of_JMP_FLOWBRK, 1, {OA_CODE_PTR, OA_NONE, OA_NONE} },
      { "%jmp/flowcont", of_JMP_FLOWCONT, 1, {OA_CODE_PTR, OA_NONE, OA_NONE} },
      { "%jmp/linked",of_JMP_LINKED,2,{OA_CODE_PTR, OA_FUNC_PTR2, OA_NONE} },
      { "%jmp/vif",of_JMP_VIF,2,  {OA_CODE_PTR2,OA_VPI_PTR,  OA_NONE} },
      { "%jmp/wr/e",of_JMP_WR_EQ,3,{OA_CODE_PTR, OA_BIT1,     OA_BIT2} },
      { "%join",   of_JOIN,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%join/detach",of_JOIN_DETACH,1,{OA_NUMBER,OA_NONE,  OA_NONE} },
      { "%load/ar",of_LOAD_AR,2,  {OA_ARR_PTR,  OA_BIT1,     OA_NONE} },
      { "%load/arr/dar", of_LOAD_ARR_DAR, 3, {OA_ARR_PTR, OA_BIT1, OA_BIT2} },
      { "%load/arr/dar/md",of_LOAD_ARR_DAR_MD,2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%load/arr/dar/slice",of_LOAD_ARR_DAR_SLICE,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%load/dar/obj", of_LOAD_DAR_OBJ,  1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%load/dar/obj/vec4",of_LOAD_DAR_OBJ_VEC4,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%load/dar/r",  of_LOAD_DAR_R,    1, {OA_FUNC_PTR, OA_NONE, OA_NONE}},
      { "%load/dar/str",of_LOAD_DAR_STR,  1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%load/dar/vec4",of_LOAD_DAR_VEC4,1, {OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%load/obj",   of_LOAD_OBJ,  1,{OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%load/obja",  of_LOAD_OBJA, 2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%load/obja/peek", of_LOAD_OBJA_PEEK, 2, {OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%load/preponed", of_LOAD_PREPONED, 1,{OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%load/preponed/av", of_LOAD_PREPONED_AV, 2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%load/preponed/obj", of_LOAD_PREPONED_OBJ, 1,{OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%load/preponed/real", of_LOAD_PREPONED_REAL, 1,{OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%load/qo/obj", of_LOAD_QO_OBJ,   0, {OA_NONE,     OA_NONE, OA_NONE} },
      { "%load/qo/obj/peek", of_LOAD_QO_OBJ_PEEK, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%load/qo/r",   of_LOAD_QO_R,     0, {OA_NONE,     OA_NONE, OA_NONE} },
      { "%load/qo/str", of_LOAD_QO_STR,   0, {OA_NONE,     OA_NONE, OA_NONE} },
      { "%load/qo/v",   of_LOAD_QO_V,     1, {OA_BIT1,     OA_NONE, OA_NONE} },
      { "%load/real",  of_LOAD_REAL, 1,{OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%load/str",   of_LOAD_STR,  1,{OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%load/stra",  of_LOAD_STRA, 2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%load/vec4",  of_LOAD_VEC4, 1,{OA_FUNC_PTR,OA_NONE,  OA_NONE} },
      { "%load/vec4/part/s", of_LOAD_VEC4_PART_S, 2,{OA_FUNC_PTR,OA_BIT1, OA_NONE} },
      { "%load/vec4/part/u", of_LOAD_VEC4_PART_U, 2,{OA_FUNC_PTR,OA_BIT1, OA_NONE} },
      { "%load/vec4/parti",  of_LOAD_VEC4_PARTI,  3,{OA_FUNC_PTR,OA_BIT1, OA_BIT2} },
      { "%load/vec4a", of_LOAD_VEC4A,2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%max/wr", of_MAX_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      /* Mailbox opcodes (alphabetical within %mbx/) */
      { "%mbx/get",      of_MBX_GET,      0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/new",      of_MBX_NEW,      1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%mbx/new/vec4", of_MBX_NEW_VEC4, 0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/num",      of_MBX_NUM,      0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/peek",     of_MBX_PEEK,     0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/put",      of_MBX_PUT,      0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/try_get",  of_MBX_TRY_GET,  0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/try_peek", of_MBX_TRY_PEEK, 0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%mbx/try_put",  of_MBX_TRY_PUT,  0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%min/wr", of_MIN_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%mod",    of_MOD,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%mod/s",  of_MOD_S,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%mod/wr", of_MOD_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%mul",    of_MUL,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%mul/wr", of_MUL_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%muli",   of_MULI,   3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%nand",   of_NAND,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%nand/r", of_NANDR,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%new/cobj",  of_NEW_COBJ,  1, {OA_VPI_PTR, OA_NONE,     OA_NONE} },
      { "%new/cobj/embedded", of_NEW_COBJ_EMBEDDED, 2,
	{OA_VPI_PTR, OA_BIT2, OA_NONE} },
      { "%new/darray",of_NEW_DARRAY,2, {OA_BIT1,   OA_STRING,OA_NONE} },
      { "%new/queue", of_NEW_QUEUE, 1, {OA_STRING, OA_NONE,  OA_NONE} },
      { "%new/vif",   of_NEW_VIF,   2, {OA_VPI_PTR, OA_VPI_PTR2, OA_NONE} },
      { "%noop",   of_NOOP,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%nor",    of_NOR,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%nor/r",  of_NORR,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%null",   of_NULL,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%ocond/ambig", of_OCOND_AMBIG, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%or",     of_OR,     0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%or/r",   of_ORR,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%pad/s",  of_PAD_S,  1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%pad/u",  of_PAD_U,  1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%part/s", of_PART_S, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%part/u", of_PART_U, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%parti/s",of_PARTI_S,3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%parti/u",of_PARTI_U,3,  {OA_NUMBER,   OA_BIT1,     OA_BIT2} },
      { "%pop/obj", of_POP_OBJ, 2, {OA_BIT1,    OA_BIT2,     OA_NONE} },
      { "%pop/real",of_POP_REAL,1, {OA_NUMBER,  OA_NONE,     OA_NONE} },
      { "%pop/str", of_POP_STR, 1, {OA_NUMBER,  OA_NONE,     OA_NONE} },
      { "%pop/vec4",of_POP_VEC4,1, {OA_NUMBER,  OA_NONE,     OA_NONE} },
      { "%pow",     of_POW,     0,  {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%pow/s",   of_POW_S,   0,  {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%pow/s/u", of_POW_S_U, 0,  {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%pow/wr",  of_POW_WR,  0,  {OA_NONE,   OA_NONE,     OA_NONE} },
      { "%process/await",of_PROCESS_AWAIT,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/kill", of_PROCESS_KILL, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/resume",of_PROCESS_RESUME,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/self", of_PROCESS_SELF, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/status",of_PROCESS_STATUS,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/suspend",of_PROCESS_SUSPEND,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%process/suspend/2023",of_PROCESS_SUSPEND_2023,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%prop/arr/dar",of_PROP_ARR_DAR,1,{OA_NUMBER, OA_NONE, OA_NONE} },
      { "%prop/const/init",of_PROP_CONST_INIT,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%prop/index/check",of_PROP_INDEX_CHECK,1,{OA_STRING,OA_NONE,OA_NONE} },
      { "%prop/obj",of_PROP_OBJ,2,  {OA_NUMBER,   OA_BIT1,     OA_NONE} },
      { "%prop/obj/peek", of_PROP_OBJ_PEEK, 2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%prop/r",  of_PROP_R,  1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%prop/r/i",of_PROP_R_I,2,  {OA_NUMBER,   OA_BIT1,     OA_NONE} },
      { "%prop/str",of_PROP_STR,1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%prop/str/i",of_PROP_STR_I,2,{OA_NUMBER, OA_BIT1,     OA_NONE} },
      { "%prop/v",  of_PROP_V,  1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%prop/v/i",of_PROP_V_I,2,  {OA_NUMBER,   OA_BIT1,     OA_NONE} },
      { "%pushi/real",of_PUSHI_REAL,2,{OA_BIT1,   OA_BIT2,   OA_NONE} },
      { "%pushi/str", of_PUSHI_STR, 1,{OA_STRING, OA_NONE,   OA_NONE} },
      { "%pushi/vec4",of_PUSHI_VEC4,3,{OA_BIT1,   OA_BIT2,   OA_NUMBER} },
      { "%pushv/str", of_PUSHV_STR, 0,{OA_NONE,   OA_NONE,   OA_NONE} },
      { "%putc/prop/str/vec4",of_PUTC_PROP_STR_VEC4,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%putc/ret/vec4",of_PUTC_RET_VEC4,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%putc/str/vec4",of_PUTC_STR_VEC4,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%putc/stra/vec4",of_PUTC_STRA_VEC4,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%qcond/ambig", of_QCOND_AMBIG, 2,
	{OA_CONTAINER_DATA_STRING, OA_CONTAINER_DATA_NESTED, OA_NONE} },
      { "%qcond/ambig/proto", of_QCOND_AMBIG, 3,
	{OA_CONTAINER_DATA_STRING, OA_CONTAINER_DATA_NESTED,
	 OA_CONTAINER_DATA_PROTO} },
      { "%qdar/loadlv/o", of_QDAR_LOADLV_O, 1,{OA_STRING, OA_NONE, OA_NONE} },
      { "%qinsert/o/obj", of_QINSERT_O_OBJ, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qinsert/o/obj/max",of_QINSERT_O_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%qinsert/o/real",of_QINSERT_O_REAL,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qinsert/o/real/max",of_QINSERT_O_REAL,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%qinsert/o/str", of_QINSERT_O_STR, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qinsert/o/str/max",of_QINSERT_O_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%qinsert/o/v",   of_QINSERT_O_V,   1,{OA_BIT1, OA_NONE, OA_NONE} },
      { "%qinsert/o/v/max",of_QINSERT_O_V,  2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%qinsert/obj", of_QINSERT_OBJ, 2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qinsert/real",of_QINSERT_REAL,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qinsert/str", of_QINSERT_STR, 2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qinsert/v",   of_QINSERT_V,   3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%qpop/b/obj", of_QPOP_B_OBJ, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/b/real",of_QPOP_B_REAL,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/b/str", of_QPOP_B_STR, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/b/v",   of_QPOP_B_V,   2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qpop/f/obj", of_QPOP_F_OBJ, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/f/real",of_QPOP_F_REAL,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/f/str", of_QPOP_F_STR, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qpop/f/v",   of_QPOP_F_V,   2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qpop/o/b/obj", of_QPOP_O_B_OBJ, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/b/real",of_QPOP_O_B_REAL,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/b/str", of_QPOP_O_B_STR, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/b/v",   of_QPOP_O_B_V,   1,{OA_BIT1, OA_NONE, OA_NONE} },
      { "%qpop/o/f/obj", of_QPOP_O_F_OBJ, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/f/real",of_QPOP_O_F_REAL,0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/f/str", of_QPOP_O_F_STR, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%qpop/o/f/v",   of_QPOP_O_F_V,   1,{OA_BIT1, OA_NONE, OA_NONE} },
      { "%qrange/o",   of_QRANGE_O, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%qreverse",   of_QREVERSE, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
	{ "%qreverse/o", of_QREVERSE_O,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qrsort/keys",of_QRSORT_KEYS,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
	{ "%qrsort/keys/o",of_QRSORT_KEYS_O,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qrsort/keys/s",of_QRSORT_KEYS_S,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%qshuffle",   of_QSHUFFLE, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
	{ "%qshuffle/o", of_QSHUFFLE_O,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qsize",      of_QSIZE,   1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%qsize/o",    of_QSIZE_O, 0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qsize/stack",of_QSIZE_STACK,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%qslice",       of_QSLICE,       0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qslice/f",     of_QSLICE_F,     2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%qslice/idx/q/down",of_QSLICE_IDX_Q_DOWN,3,{OA_STRING,OA_BIT1,OA_BIT2} },
      { "%qslice/idx/q/up",of_QSLICE_IDX_Q_UP,3,{OA_STRING,OA_BIT1,OA_BIT2} },
      { "%qslice/last",  of_QSLICE_LAST,  0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qslice/last/f",of_QSLICE_LAST_F,1,{OA_BIT1,OA_NONE,OA_NONE} },
	{ "%qslice/left",  of_QSLICE_LEFT,  0,{OA_NONE,OA_NONE,OA_NONE} },
	{ "%qslice/left/f",of_QSLICE_LEFT_F,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%qslice/off",   of_QSLICE_OFF,   0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%qslice/off/f", of_QSLICE_OFF_F, 2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%qsort",      of_QSORT,   2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qsort/keys", of_QSORT_KEYS,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
	{ "%qsort/keys/o",of_QSORT_KEYS_O,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qsort/keys/s", of_QSORT_KEYS_S,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
	{ "%qsort/o",    of_QSORT_O, 1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%qsort/r",    of_QSORT_R, 2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
	{ "%qsort/r/o",  of_QSORT_R_O,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%queue/to/darray", of_QUEUE_TO_DARRAY, 1,
	                                      {OA_CONTAINER_STRING,OA_NONE,OA_NONE} },
      { "%queue/trim/o", of_QUEUE_TRIM_O, 1,
	                                      {OA_NUMBER,OA_NONE,OA_NONE} },
      { "%qunique",    of_QUNIQUE, 2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qunique/keys",of_QUNIQUE_KEYS,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
	{ "%qunique/keys/o",of_QUNIQUE_KEYS_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
	{ "%qunique/o",  of_QUNIQUE_O,1,{OA_BIT1,OA_NONE,OA_NONE} },
      { "%qunique_copy",of_QUNIQUE_COPY,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%qunique_idx",of_QUNIQUE_IDX, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%rand/active",    of_RAND_ACTIVE,     1,{OA_STRING, OA_NONE,OA_NONE} },
      { "%rand_mode",      of_RAND_MODE,       0,{OA_NONE,   OA_NONE,OA_NONE} },
      { "%rand_mode/get",  of_RAND_MODE_GET,   1,{OA_NUMBER, OA_NONE,OA_NONE} },
      { "%rand_mode/get/a/obj",of_RAND_MODE_GET_A_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/get/a/str",of_RAND_MODE_GET_A_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/get/a/v",of_RAND_MODE_GET_A_V,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/get/i",of_RAND_MODE_GET_I, 3,{OA_NUMBER, OA_BIT1,OA_BIT2} },
      { "%rand_mode/get/last",of_RAND_MODE_GET_LAST,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/get/q",of_RAND_MODE_GET_Q, 3,{OA_NUMBER, OA_BIT1,OA_BIT2} },
      { "%rand_mode/p",    of_RAND_MODE_P,     1,{OA_NUMBER, OA_NONE,OA_NONE} },
      { "%rand_mode/p/a/obj",of_RAND_MODE_P_A_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/p/a/str",of_RAND_MODE_P_A_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/p/a/v",of_RAND_MODE_P_A_V,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/p/i",  of_RAND_MODE_P_I,   3,{OA_NUMBER, OA_BIT1,OA_BIT2} },
      { "%rand_mode/p/last",of_RAND_MODE_P_LAST,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%rand_mode/p/q",  of_RAND_MODE_P_Q,   3,{OA_NUMBER, OA_BIT1,OA_BIT2} },
      { "%randomize",      of_RANDOMIZE,      0,{OA_NONE,   OA_NONE,OA_NONE} },
      { "%randomize/hook", of_RANDOMIZE_HOOK,  1,{OA_BIT1,   OA_NONE,OA_NONE} },
      { "%randomize/pre", of_RANDOMIZE_PRE, 1,{OA_STRING, OA_NONE,OA_NONE} },
      { "%randomize/with", of_RANDOMIZE_WITH,  2,{OA_STRING, OA_BIT1,OA_NONE} },
      { "%randomize/with/objects", of_RANDOMIZE_WITH_OBJECTS, 3,{OA_STRING, OA_BIT1,OA_BIT2} },
      { "%reactive/process",of_REACTIVE_PROCESS,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%ref/bind",  of_REF_BIND,    2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/aa/obj",of_REF_BIND_AA_OBJ,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/aa/obj/o",of_REF_BIND_AA_OBJ_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%ref/bind/aa/str",of_REF_BIND_AA_STR,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/aa/str/o",of_REF_BIND_AA_STR_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%ref/bind/aa/v",of_REF_BIND_AA_V,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/aa/v/o",of_REF_BIND_AA_V_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%ref/bind/el",of_REF_BIND_EL,2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/el/el/o",of_REF_BIND_EL_EL_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%ref/bind/el/o",of_REF_BIND_EL_O,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%ref/bind/f",of_REF_BIND_F,  2,{OA_FUNC_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%ref/bind/pr",of_REF_BIND_PR,2,{OA_FUNC_PTR,OA_BIT1,     OA_NONE} },
      { "%ref/bind/pr/w",of_REF_BIND_PR_W,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%ref/bind/w",of_REF_BIND_W,  2,{OA_ARR_PTR, OA_FUNC_PTR2,OA_NONE} },
      { "%ref/capture",of_REF_CAPTURE,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/capture/aa/o/obj",of_REF_CAPTURE_AA_O_OBJ,2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%ref/capture/aa/o/str",of_REF_CAPTURE_AA_O_STR,2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%ref/capture/aa/o/v",of_REF_CAPTURE_AA_O_V,2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%ref/capture/aa/obj",of_REF_CAPTURE_AA_OBJ,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/capture/aa/str",of_REF_CAPTURE_AA_STR,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/capture/aa/v",of_REF_CAPTURE_AA_V,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/capture/el",of_REF_CAPTURE_EL,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/capture/el/o",of_REF_CAPTURE_EL_O,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%ref/capture/pr",of_REF_CAPTURE_PR,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%ref/capture/pr/i",of_REF_CAPTURE_PR_I,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%ref/capture/w",of_REF_CAPTURE_W,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%ref/part",of_REF_PART,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%ref/store/mbx",of_REF_STORE_MBX,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%ref/store/mbx/chk",of_REF_STORE_MBX_CHK,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%release/net",of_RELEASE_NET,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%release/net/off",of_RELEASE_NET_OFF,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%release/obj",of_RELEASE_OBJ,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%release/prop",of_RELEASE_PROP,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%release/prop/i",of_RELEASE_PROP_I,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%release/reg",of_RELEASE_REG,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%release/reg/a",of_RELEASE_REG_A,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%release/reg/off",of_RELEASE_REG_OFF,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%release/wr", of_RELEASE_WR, 2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%rep/str",   of_REP_STR,     1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%rep/str/s", of_REP_STR_S,   1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%rep/str/u", of_REP_STR_U,   1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%replicate", of_REPLICATE,   1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%ret/obj",   of_RET_OBJ,     1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%ret/real",  of_RET_REAL,    1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%ret/str",   of_RET_STR,     1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%ret/vec4",  of_RET_VEC4,    3,{OA_NUMBER,  OA_BIT1,OA_BIT2} },
      { "%ret/vec4/v",of_RET_VEC4_VALUE,2,{OA_NUMBER, OA_BIT1} },
      { "%retload/obj",of_RETLOAD_OBJ,1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%retload/real",of_RETLOAD_REAL,1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%retload/str", of_RETLOAD_STR, 1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%retload/vec4",of_RETLOAD_VEC4,1,{OA_NUMBER,  OA_NONE,OA_NONE} },
      { "%scopy",  of_SCOPY,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      /* Semaphore opcodes (alphabetical within %sem/) */
      { "%sem/get",      of_SEM_GET,      0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%sem/new",      of_SEM_NEW,      1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%sem/new/vec4", of_SEM_NEW_VEC4, 0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%sem/put",      of_SEM_PUT,      0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%sem/try_get",  of_SEM_TRY_GET,  0, {OA_NONE,   OA_NONE, OA_NONE} },
      { "%set/dar/obj/obj", of_SET_DAR_OBJ_OBJ, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%set/dar/obj/real",of_SET_DAR_OBJ_REAL,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%set/dar/obj/str", of_SET_DAR_OBJ_STR, 1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%set/dar/obj/vec4",of_SET_DAR_OBJ_VEC4,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%set/dar/obj/vec4/off",of_SET_DAR_OBJ_VEC4_OFF,3,{OA_BIT1,OA_BIT2,OA_NUMBER} },
      { "%set_randstate", of_SET_RANDSTATE, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%setbits/vec4",  of_SETBITS_VEC4,  2, {OA_BIT1, OA_BIT2, OA_NONE} },
      { "%setbits/vec4/x",of_SETBITS_VEC4_X,2, {OA_BIT1, OA_BIT2, OA_NONE} },
      { "%shiftl",   of_SHIFTL,   1, {OA_NUMBER, OA_NONE,   OA_NONE} },
      { "%shiftr",   of_SHIFTR,   1, {OA_NUMBER, OA_NONE,   OA_NONE} },
      { "%shiftr/s", of_SHIFTR_S, 1, {OA_NUMBER, OA_NONE,   OA_NONE} },
      { "%slice/push",of_SLICE_PUSH,2,{OA_BIT1,OA_BIT2,OA_NONE} },
      { "%split/vec4",    of_SPLIT_VEC4,    1,{OA_NUMBER,   OA_NONE, OA_NONE} },
      { "%srandom",  of_SRANDOM,  0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%static/call/arg",  of_STATIC_CALL_ARG,  2,{OA_VPI_PTR,OA_BIT1,OA_NONE} },
      { "%static/call/enter",of_STATIC_CALL_ENTER,1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%static/call/exec", of_STATIC_CALL_EXEC, 1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%static/call/leave",of_STATIC_CALL_LEAVE,1,{OA_VPI_PTR,OA_NONE,OA_NONE} },
      { "%static/save/obj",  of_STATIC_SAVE_OBJ,  1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%static/save/real", of_STATIC_SAVE_REAL, 2,{OA_VPI_PTR,OA_FUNC_PTR2,OA_NONE} },
      { "%static/save/str",  of_STATIC_SAVE_STR,  1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%static/save/vec4", of_STATIC_SAVE_VEC4, 1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%std/randomize/load",of_STD_RANDOMIZE_LOAD,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%std/randomize/load/obj",of_STD_RANDOMIZE_LOAD_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%std/randomize/load/real",of_STD_RANDOMIZE_LOAD_REAL,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%std/randomize/queue/with",of_STD_RANDOMIZE_QUEUE_WITH,3,{OA_STRING,OA_BIT1,OA_BIT2} },
      { "%std/randomize/with",of_STD_RANDOMIZE_WITH,3,{OA_STRING,OA_BIT1,OA_BIT2} },
      { "%store/arr/dar", of_STORE_ARR_DAR, 2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%store/arr/dar/md",of_STORE_ARR_DAR_MD,2,{OA_ARR_PTR,OA_BIT1,OA_NONE} },
      { "%store/arr/dar/slice",of_STORE_ARR_DAR_SLICE,2,{OA_ARR_PTR,OA_BIT1,OA_NONE} },
      { "%store/dar/obj", of_STORE_DAR_OBJ, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%store/dar/r",   of_STORE_DAR_R,   1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%store/dar/str", of_STORE_DAR_STR, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%store/dar/vec4",of_STORE_DAR_VEC4,1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%store/dar/vec4/off",of_STORE_DAR_VEC4_OFF,3,{OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%store/dar/vec4/off/2",of_STORE_DAR_VEC4_OFF_2,3,{OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%store/obj",   of_STORE_OBJ,   1, {OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%store/obj/open",of_STORE_OBJ_OPEN,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%store/obja",  of_STORE_OBJA,  2, {OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%store/prop/arr/dar",of_STORE_PROP_ARR_DAR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/prop/obj",of_STORE_PROP_OBJ,2, {OA_NUMBER,  OA_BIT1, OA_NONE} },
      { "%store/prop/r",  of_STORE_PROP_R,  1, {OA_NUMBER,  OA_NONE, OA_NONE} },
      { "%store/prop/r/i",of_STORE_PROP_R_I,2, {OA_NUMBER,  OA_BIT1, OA_NONE} },
      /* OA_NUMBER aliases net; keep this opcode's property id in bit_idx. */
      { "%store/prop/ref",of_STORE_PROP_REF,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%store/prop/str",of_STORE_PROP_STR,1, {OA_NUMBER,  OA_NONE, OA_NONE} },
      { "%store/prop/str/i",of_STORE_PROP_STR_I,2,{OA_NUMBER,OA_BIT1, OA_NONE} },
      { "%store/prop/v",  of_STORE_PROP_V,  2, {OA_NUMBER,  OA_BIT1, OA_NONE} },
      { "%store/prop/v/bits",of_STORE_PROP_V_BITS,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%store/prop/v/bits/ux",of_STORE_PROP_V_BITSUX,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%store/prop/v/bits/x",of_STORE_PROP_V_BITSX,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%store/prop/v/i",of_STORE_PROP_V_I,3,{OA_NUMBER,  OA_BIT1, OA_BIT2} },
      { "%store/prop/v/i/bits/ux",of_STORE_PROP_V_I_BITSUX,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%store/prop/v/i/bits/x",of_STORE_PROP_V_I_BITSX,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%store/qb/obj", of_STORE_QB_OBJ,  2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qb/r",   of_STORE_QB_R,    2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qb/str", of_STORE_QB_STR,  2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qb/v",   of_STORE_QB_V,    3, {OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%store/qdar/obj",of_STORE_QDAR_OBJ,2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qdar/r",  of_STORE_QDAR_R,  2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qdar/str",of_STORE_QDAR_STR,2,{OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qdar/v",  of_STORE_QDAR_V,  3,{OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%store/qf/obj", of_STORE_QF_OBJ,  2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qf/r",   of_STORE_QF_R,    2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qf/str", of_STORE_QF_STR,  2, {OA_FUNC_PTR, OA_BIT1, OA_NONE} },
      { "%store/qf/v",   of_STORE_QF_V,    3, {OA_FUNC_PTR, OA_BIT1, OA_BIT2} },
      { "%store/qo/b/obj", of_STORE_QO_B_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/b/obj/max",of_STORE_QO_B_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/b/r",   of_STORE_QO_B_R,   0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/b/r/max",of_STORE_QO_B_R,  1, {OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/b/str", of_STORE_QO_B_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/b/str/max",of_STORE_QO_B_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/b/v",   of_STORE_QO_B_V,   1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%store/qo/b/v/max",of_STORE_QO_B_V,  2, {OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%store/qo/f/obj", of_STORE_QO_F_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/f/obj/max",of_STORE_QO_F_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/f/r",   of_STORE_QO_F_R,   0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/f/r/max",of_STORE_QO_F_R,  1, {OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/f/str", of_STORE_QO_F_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/f/str/max",of_STORE_QO_F_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/f/v",   of_STORE_QO_F_V,   1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%store/qo/f/v/max",of_STORE_QO_F_V,  2, {OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%store/qo/i/obj", of_STORE_QO_I_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/i/obj/max",of_STORE_QO_I_OBJ,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/i/r",   of_STORE_QO_I_R,   0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/i/r/max",of_STORE_QO_I_R,  1, {OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/i/str", of_STORE_QO_I_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%store/qo/i/str/max",of_STORE_QO_I_STR,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%store/qo/i/v",   of_STORE_QO_I_V,   1, {OA_BIT1, OA_NONE, OA_NONE} },
      { "%store/qo/i/v/max",of_STORE_QO_I_V,  2, {OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%store/qobj/obj",of_STORE_QOBJ_OBJ,2,{OA_FUNC_PTR,OA_BIT1, OA_NONE} },
      { "%store/qobj/r",  of_STORE_QOBJ_R,  2, {OA_FUNC_PTR,OA_BIT1, OA_NONE} },
      { "%store/qobj/str",of_STORE_QOBJ_STR,2, {OA_FUNC_PTR,OA_BIT1, OA_NONE} },
      { "%store/qobj/v",  of_STORE_QOBJ_V,  3, {OA_FUNC_PTR,OA_BIT1, OA_BIT2} },
      { "%store/qslice/obj",of_STORE_QSLICE_OBJ,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%store/qslice/r",of_STORE_QSLICE_R,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%store/qslice/str",of_STORE_QSLICE_STR,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%store/qslice/v",of_STORE_QSLICE_V,3,{OA_FUNC_PTR,OA_BIT1,OA_BIT2} },
      { "%store/real",    of_STORE_REAL,    1, {OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%store/reala",   of_STORE_REALA,   2, {OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%store/str",     of_STORE_STR,     1, {OA_FUNC_PTR,OA_NONE, OA_NONE} },
      { "%store/stra",    of_STORE_STRA,    2, {OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%store/vec4",    of_STORE_VEC4,    3, {OA_FUNC_PTR,OA_BIT1, OA_BIT2} },
      { "%store/vec4/v",  of_STORE_VEC4_VALUE,2,{OA_FUNC_PTR,OA_BIT1,OA_NONE} },
      { "%store/vec4a",   of_STORE_VEC4A,   3, {OA_ARR_PTR, OA_BIT1, OA_BIT2} },
      { "%stream/cast/size", of_STREAM_CAST_SIZE, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/class/capture", of_STREAM_CLASS_CAPTURE, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%stream/class/capture/in", of_STREAM_CLASS_CAPTURE_IN, 1, {OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%stream/class/capture/prop", of_STREAM_CLASS_CAPTURE_PROP, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/class/next", of_STREAM_CLASS_NEXT, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/class/prepare", of_STREAM_CLASS_PREPARE, 1, {OA_STRING, OA_NONE, OA_NONE} },
      { "%stream/end/l",  of_STREAM_END_L,  2, {OA_BIT1,   OA_BIT2,  OA_NONE} },
      { "%stream/end/r",  of_STREAM_END_R,  2, {OA_BIT1,   OA_BIT2,  OA_NONE} },
      { "%stream/flatten/assoc", of_STREAM_FLATTEN_ASSOC, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/flatten/obj", of_STREAM_FLATTEN_OBJ, 0, {OA_NONE, OA_NONE, OA_NONE} },
	  { "%stream/flatten/obj/cast", of_STREAM_FLATTEN_CAST_OBJ, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/flatten/obj/with", of_STREAM_FLATTEN_OBJ_WITH, 3, {OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/flatten/str", of_STREAM_FLATTEN_STR, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%stream/flatten/vec/with", of_STREAM_FLATTEN_VEC_WITH, 3, {OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/pad/min",  of_STREAM_PAD_MIN,  1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/range/add", of_STREAM_RANGE_ADD, 3, {OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/range/mark",of_STREAM_RANGE_MARK,2,{OA_BIT1, OA_BIT2, OA_NONE} },
      { "%stream/split/rem",of_STREAM_SPLIT_REM,1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/store/fixed/down",of_STREAM_STORE_FIXED_DOWN,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%stream/store/fixed/index",of_STREAM_STORE_FIXED_INDEX,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%stream/store/fixed/range",of_STREAM_STORE_FIXED_RANGE,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%stream/store/fixed/up",of_STREAM_STORE_FIXED_UP,3,{OA_ARR_PTR,OA_BIT1,OA_BIT2} },
      { "%stream/store/prop/fixed/down",of_STREAM_STORE_PROP_FIXED_DOWN,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%stream/store/prop/fixed/index",of_STREAM_STORE_PROP_FIXED_INDEX,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%stream/store/prop/fixed/range",of_STREAM_STORE_PROP_FIXED_RANGE,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%stream/store/prop/fixed/up",of_STREAM_STORE_PROP_FIXED_UP,3,{OA_NUMBER,OA_BIT1,OA_BIT2} },
      { "%stream/take/left",of_STREAM_TAKE_LEFT,1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/take/left/rem",of_STREAM_TAKE_LEFT_REM,1,{OA_NUMBER, OA_NONE, OA_NONE} },
      { "%stream/take/left/with",of_STREAM_TAKE_LEFT_WITH,3, {OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/to/dar",   of_STREAM_TO_DAR,   1, {OA_STREAM_DAR_STRING, OA_NONE, OA_NONE} },
      { "%stream/to/dar/with",of_STREAM_TO_DAR_WITH,3,{OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/to/queue", of_STREAM_TO_QUEUE, 1, {OA_STREAM_QUEUE_STRING, OA_NONE, OA_NONE} },
      { "%stream/to/queue/with",of_STREAM_TO_QUEUE_WITH,3,{OA_STRING, OA_BIT1, OA_BIT2} },
      { "%stream/to/struct", of_STREAM_TO_STRUCT, 2, {OA_STREAM_STRUCT_STRING, OA_VPI_PTR2, OA_NONE} },
      { "%stream/unpack/l", of_STREAM_UNPACK_L, 2, {OA_BIT1,   OA_BIT2,  OA_NONE} },
      { "%stream/unpack/l/reg", of_STREAM_UNPACK_L_REG, 2, {OA_BIT1, OA_BIT2, OA_NONE} },
      { "%stream/unpack/r", of_STREAM_UNPACK_R, 2, {OA_BIT1,   OA_BIT2,  OA_NONE} },
      { "%sub",    of_SUB,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%sub/wr", of_SUB_WR, 0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%subi",   of_SUBI,   3,  {OA_BIT1,     OA_BIT2,     OA_NUMBER} },
      { "%substr",     of_SUBSTR,     2,{OA_BIT1,    OA_BIT2, OA_NONE} },
      { "%substr/vec4",of_SUBSTR_VEC4,2,{OA_BIT1,    OA_BIT2, OA_NONE} },
      { "%sva/future/postponed/defer", of_SVA_FUTURE_POSTPONED_DEFER, 1,{OA_CODE_PTR, OA_NONE, OA_NONE} },
      { "%sva/future/postponed/store/vec4", of_SVA_FUTURE_POSTPONED_STORE_VEC4, 1,{OA_FUNC_PTR, OA_NONE, OA_NONE} },
      { "%swap/obj",of_SWAP_OBJ,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%sxz/check", of_SXZ_CHECK, 2, {OA_BIT1, OA_NUMBER, OA_NONE} },
      { "%sxz/result", of_SXZ_RESULT, 2, {OA_NUMBER, OA_BIT1, OA_NONE} },
      { "%tchk/violation", of_TCHK_VIOLATION, 1,{OA_VPI_PTR, OA_NONE, OA_NONE} },
      { "%test/class",   of_TEST_CLASS,   2,{OA_VPI_PTR, OA_VPI_PTR2, OA_NONE} },
      { "%test_nul",     of_TEST_NUL,     1,{OA_FUNC_PTR,OA_NONE,    OA_NONE} },
      { "%test_nul/a",   of_TEST_NUL_A,   2,{OA_ARR_PTR, OA_BIT1,    OA_NONE} },
      { "%test_nul/obj", of_TEST_NUL_OBJ, 0,{OA_NONE,    OA_NONE,    OA_NONE} },
      { "%test_nul/obj/prop", of_TEST_NUL_OBJ_PROP, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%test_nul/prop",of_TEST_NUL_PROP,2,{OA_NUMBER,  OA_BIT1,    OA_NONE} },
      { "%uarr/order", of_UARR_ORDER,2,{OA_ARR_PTR, OA_BIT1,    OA_NONE} },
      { "%uarr/order/keys", of_UARR_ORDER_KEYS,2,{OA_ARR_PTR, OA_BIT1, OA_NONE} },
      { "%uarr/order/slice", of_UARR_ORDER_SLICE,3,{OA_ARR_PTR, OA_BIT1, OA_BIT2} },
      { "%uarr/order/slice/dyn", of_UARR_ORDER_SLICE_DYN,3,{OA_ARR_PTR, OA_BIT1, OA_BIT2} },
      { "%uarr/unique",of_UARR_UNIQUE,2,{OA_ARR_PTR,OA_BIT1,    OA_NONE} },
      { "%unbox/real", of_UNBOX_REAL,0,{OA_NONE,    OA_NONE,    OA_NONE} },
      { "%unbox/str",  of_UNBOX_STR, 0,{OA_NONE,    OA_NONE,    OA_NONE} },
      { "%unbox/vec4", of_UNBOX_VEC4,1,{OA_NUMBER,  OA_NONE,    OA_NONE} },
      { "%union/gettag", of_UNION_GETTAG, 0, {OA_NONE, OA_NONE, OA_NONE} },
      { "%union/tag", of_UNION_TAG, 1, {OA_NUMBER, OA_NONE, OA_NONE} },
      { "%vif/bind", of_VIF_BIND, 2,{OA_BIT1,     OA_VPI_PTR, OA_NONE} },
      { "%vif/fatal", of_VIF_FATAL, 0,{OA_NONE,     OA_NONE,    OA_NONE} },
      { "%vif/nullcheck", of_VIF_NULLCHECK, 0,{OA_NONE, OA_NONE, OA_NONE} },
      { "%vif/tickchg",of_VIF_TICKCHG,1,{OA_NUMBER, OA_NONE,    OA_NONE} },
      { "%wait",   of_WAIT,   1,  {OA_FUNC_PTR, OA_NONE,     OA_NONE} },
      { "%wait/arr",of_WAIT_ARR,2,{OA_NUMBER,  OA_BIT1,     OA_NONE} },
      { "%wait/fork",of_WAIT_FORK,0,{OA_NONE,   OA_NONE,     OA_NONE} },
      { "%wait/handle",of_WAIT_HANDLE,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%wait/obj",of_WAIT_OBJ,1,{OA_NUMBER,  OA_NONE,     OA_NONE} },
      { "%wait/obj/expr",of_WAIT_OBJ_EXPR,2,{OA_FUNC_PTR,OA_CODE_PTR2,OA_NONE} },
      { "%wait/obj/expr/edge",of_WAIT_OBJ_EXPR_EDGE,2,{OA_FUNC_PTR,OA_CODE_PTR2,OA_NONE} },
      { "%wait/obj/expr/negedge",of_WAIT_OBJ_EXPR_NEGEDGE,2,{OA_FUNC_PTR,OA_CODE_PTR2,OA_NONE} },
      { "%wait/obj/expr/posedge",of_WAIT_OBJ_EXPR_POSEDGE,2,{OA_FUNC_PTR,OA_CODE_PTR2,OA_NONE} },
      { "%wait/obj/mutation",of_WAIT_OBJ_MUTATION,0,{OA_NONE,OA_NONE, OA_NONE} },
      { "%wait/obj/mutation/filtered",of_WAIT_OBJ_MUTATION_FILTERED,0,{OA_NONE,OA_NONE,OA_NONE} },
      { "%wait/obj/mutation/filtered/multi",of_WAIT_OBJ_MUTATION_FILTERED_MULTI,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%wait/obj/mutation/multi",of_WAIT_OBJ_MUTATION_MULTI,1,{OA_NUMBER,OA_NONE,OA_NONE} },
      { "%wait/observed",of_WAIT_OBSERVED,0,{OA_NONE,OA_NONE, OA_NONE} },
      { "%wait/observed/disable",of_WAIT_OBSERVED_DISABLE,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/observed/endpoint",of_WAIT_OBSERVED_ENDPOINT,0,{OA_NONE,OA_NONE, OA_NONE} },
      { "%wait/order",of_WAIT_ORDER,3,{OA_WAIT_ORDER_NET,OA_WAIT_ORDER_CODE,OA_WAIT_ORDER_CODE2} },
      { "%wait/order/handle",of_WAIT_ORDER_HANDLE,3,{OA_WAIT_ORDER_NET,OA_WAIT_ORDER_CODE,OA_WAIT_ORDER_CODE2} },
      { "%wait/reactive",of_WAIT_REACTIVE,0,{OA_NONE,OA_NONE, OA_NONE} },
      { "%wait/triggered",of_WAIT_TRIGGERED,1,{OA_FUNC_PTR,OA_NONE,OA_NONE} },
      { "%wait/vif/anyedge",of_WAIT_VIF_ANYEDGE,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/anyedge/i",of_WAIT_VIF_ANYEDGE_I,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%wait/vif/anyedge/multi",of_WAIT_VIF_ANYEDGE_MULTI,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/multi",of_WAIT_VIF_MULTI,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/negedge",of_WAIT_VIF_NEGEDGE,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/negedge/i",of_WAIT_VIF_NEGEDGE_I,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%wait/vif/path/clear",of_WAIT_VIF_PATH_CLEAR,0,{OA_NONE,OA_NONE, OA_NONE} },
      { "%wait/vif/path/prop",of_WAIT_VIF_PATH_PROP,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/posedge",of_WAIT_VIF_POSEDGE,1,{OA_NUMBER,OA_NONE, OA_NONE} },
      { "%wait/vif/posedge/i",of_WAIT_VIF_POSEDGE_I,2,{OA_NUMBER,OA_BIT1,OA_NONE} },
      { "%weak/deref",of_WEAK_DEREF,0,{OA_NONE,  OA_NONE,     OA_NONE} },
      { "%weak/id", of_WEAK_ID, 1,  {OA_NUMBER,   OA_NONE,     OA_NONE} },
      { "%xnor",   of_XNOR,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%xnor/r", of_XNORR,  0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%xor",    of_XOR,    0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { "%xor/r",  of_XORR,   0,  {OA_NONE,     OA_NONE,     OA_NONE} },
      { 0, of_NOOP, 0, {OA_NONE, OA_NONE, OA_NONE} }
};

static const unsigned opcode_count =
                    sizeof(opcode_table)/sizeof(*opcode_table) - 1;

const char* vvp_opcode_mnemonic(vvp_code_fun opcode)
{
      if (!opcode)
            return "<null>";
      for (unsigned idx = 0 ; idx < opcode_count ; idx += 1) {
            if (opcode_table[idx].opcode == opcode)
                  return opcode_table[idx].mnemonic;
      }
      return "<unknown>";
}

static int opcode_compare(const void*k, const void*r)
{
      const char*kp = static_cast<const char*>(k);
      const struct opcode_table_s*rp = static_cast<const struct opcode_table_s*>(r);
      return strcmp(kp, rp->mnemonic);
}

/*
 * Keep a symbol table of addresses within code space. Labels on
 * executable opcodes are mapped to their address here.
 */
static symbol_table_t sym_codespace = 0;
static symbol_table_t sym_code_scope = 0;
struct runtime_code_scope_entry_s {
      vvp_code_t code;
      __vpiScope* scope;
};
static std::map<std::string, runtime_code_scope_entry_s> runtime_code_scope_map;

/* Phase 61c: O(1) suffix lookup index for runtime virtual-dispatch.
   Built lazily on first miss; rebuilt automatically when stale (epoch bump
   on map insert).  Maps ".<class>.<method>" suffix to a list of full keys
   sharing that suffix.  If a suffix has exactly one entry, dispatch wins
   in O(log N).  Tracks an "ambiguous" marker for suffixes with >1 entry,
   which the original linear scan returned as "no match" anyway. */
static std::map<std::string, std::vector<std::string> > runtime_code_scope_suffix_index_;
static size_t runtime_code_scope_suffix_index_size_ = (size_t)-1;

static void runtime_code_scope_suffix_index_rebuild_()
{
      runtime_code_scope_suffix_index_.clear();
      for (std::map<std::string, runtime_code_scope_entry_s>::const_iterator
                 cur = runtime_code_scope_map.begin()
                 ; cur != runtime_code_scope_map.end() ; ++cur) {
            const std::string&key = cur->first;
            // suffix = ".<class>.<method>" — find second-to-last '.'
            size_t tail = key.rfind('.');
            if (tail == std::string::npos || tail == 0)
                  continue;
            size_t head = key.rfind('.', tail - 1);
            if (head == std::string::npos)
                  continue;
            std::string suffix = key.substr(head);
            runtime_code_scope_suffix_index_[suffix].push_back(key);
      }
      runtime_code_scope_suffix_index_size_ = runtime_code_scope_map.size();
}

static bool runtime_lookup_code_scope_by_suffix_(const char*label,
                                                 vvp_code_t*code,
                                                 __vpiScope**scope)
{
      if (!label)
            return false;

      const char*tail = strrchr(label, '.');
      if (!tail)
            return false;

      const char*head = tail;
      while (head > label) {
            --head;
            if (*head == '.')
                  break;
      }
      if (*head != '.')
            return false;

      /* _ivl_N names are package-local auto-counters; the same N appears
         independently in different packages and cannot be used as a
         globally-unique suffix for dispatch matching. */
      std::string class_component(head+1, tail);
      if (class_component.size() >= 4 && class_component.substr(0,4) == "_ivl")
            return false;

      std::string suffix(head);

      // Phase 61c: rebuild the suffix index if the source map grew.  Common
      // case after compile: map is stable, this check is one comparison.
      if (runtime_code_scope_suffix_index_size_ != runtime_code_scope_map.size())
            runtime_code_scope_suffix_index_rebuild_();

      std::map<std::string, std::vector<std::string> >::const_iterator
            entries = runtime_code_scope_suffix_index_.find(suffix);
      if (entries == runtime_code_scope_suffix_index_.end())
            return false;
      // Original linear scan returned "no match" if more than one suffix
      // hit was found (ambiguous).  Mirror that here.
      if (entries->second.size() != 1)
            return false;

      std::map<std::string, runtime_code_scope_entry_s>::const_iterator match
            = runtime_code_scope_map.find(entries->second[0]);
      if (match == runtime_code_scope_map.end())
            return false;

      if (code)
            *code = match->second.code;
      if (scope)
            *scope = match->second.scope;
      return true;
}

/*
 * Keep a symbol table of functors mentioned in the source. This table
 * is used to resolve references as they come.
 */
static symbol_table_t sym_functors = 0;

/*
 * VPI objects are indexed during compile time so that they can be
 * linked together as they are created. This symbol table matches
 * labels to vpiHandles.
 */
static symbol_table_t sym_vpi = 0;


/*
 * If a functor parameter makes a forward reference to a functor, then
 * I need to save that reference and resolve it after the functors are
 * created. Use this structure to keep the unresolved references in an
 * unsorted singly linked list.
 *
 * The postpone_functor_input arranges for a functor input to be
 * resolved and connected at cleanup. This is used if the symbol is
 * defined after its use in a functor. The ptr parameter is the
 * complete vvp_input_t for the input port.
 */


/*
 *  Add a functor to the symbol table
 */

void define_functor_symbol(const char*label, vvp_net_t*net)
{
      symbol_value_t val;
      val.net = net;
      sym_set_value(sym_functors, label, val);
}

static vvp_net_t*lookup_functor_symbol(const char*label)
{
      assert(sym_functors);
      symbol_value_t val = sym_get_value(sym_functors, label);
      return val.net;
}

vvp_net_t* lookup_evcd_net(const char*label)
{
      if (vpiHandle handle = vvp_lookup_handle(label)) {
	    auto*signal = dynamic_cast<__vpiSignal*>(handle);
	    return signal ? signal->node : nullptr;
      }
      return lookup_functor_symbol(label);
}

vpiHandle vvp_lookup_handle(const char*label)
{
      symbol_value_t val = sym_get_value(sym_vpi, label);
      if (val.ptr) return (vpiHandle) val.ptr;
      return 0;
}

vvp_net_t* vvp_net_lookup(const char*label)
{
        /* First, look to see if the symbol is a vpi object of some
	   sort. If it is, then get the vvp_ipoint_t pointer out of
	   the vpiHandle. */
      symbol_value_t val = sym_get_value(sym_vpi, label);
      if (val.ptr) {
	    vpiHandle vpi = static_cast<vpiHandle>(val.ptr);
	    switch (vpi->get_type_code()) {
		case vpiNet:
		case vpiReg:
		case vpiTimeVar:
		case vpiBitVar:
		case vpiByteVar:
		case vpiShortIntVar:
		case vpiIntVar:
		case vpiLongIntVar:
		case vpiIntegerVar: {
		      const __vpiSignal*sig = dynamic_cast<__vpiSignal*>(vpi);
		      return sig->node;
		}

		case vpiRealVar: {
		      const __vpiRealVar*sig = dynamic_cast<__vpiRealVar*>(vpi);
		      return sig->net;
		}

		case vpiStringVar:
		case vpiArrayVar:
		case vpiClassVar:
		case vpiVirtualInterfaceVar: {
		      const __vpiBaseVar*sig = dynamic_cast<__vpiBaseVar*>(vpi);
		      return sig->get_net();
		}
		case vpiStructVar:
		case vpiUnionVar:
		case vpiStructNet:
		case vpiUnionNet:
		      if (const __vpiBaseVar*var = dynamic_cast<__vpiBaseVar*>(vpi))
		            return var->get_net();
		      return dynamic_cast<__vpiSignal*>(vpi)->node;

		case vpiNamedEvent: {
		      const __vpiNamedEvent*tmp = dynamic_cast<__vpiNamedEvent*>(vpi);
		      return tmp->funct;
		}

		default:
		  fprintf(stderr, "Unsupported type %d.\n",
		          vpi->get_type_code());
		  assert(0);
	    }
      }


	/* Failing that, look for a general functor. */
      vvp_net_t*tmp = lookup_functor_symbol(label);

      if (!tmp) {
	    bool contassign = strcmp(label, "E_0x0_ca") == 0;
	    if (contassign || strcmp(label, "E_0x0") == 0) {
		  assert(!vpip_peek_current_scope()->is_automatic());
		  compile_named_event(strdup(label), new char[1]{0}, 0, true);
		  tmp = vvp_net_lookup(label);
		  assert(tmp);
		  vvp_net_ptr_t ptr(tmp, 0);
		  // Continuous assignments must settle in Active before #0
		  // continuations. always_comb/latch use their Inactive trigger.
		  if (contassign)
			schedule_set_vector(ptr, vvp_vector4_t(1, BIT4_X));
		  else
			schedule_t0_trigger(ptr);
	    }
      }

      return tmp;
}

/*
 * The resolv_list_s is the base class for a symbol resolve action, and
 * the resolv_list is an unordered list of these resolve actions. Some
 * function creates an instance of a resolv_list_s object that
 * contains the data pertinent to that resolution request, and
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
static resolv_list_s*resolv_list = 0;

resolv_list_s::~resolv_list_s()
{
      free(label_);
}

void resolv_submit(resolv_list_s*cur)
{
      if (cur->resolve()) {
	    delete cur;
	    return;
      }

      cur->next = resolv_list;
      resolv_list = cur;
}


/*
 * The driver of a continuous assignment object is a convenience for its
 * value-change callbacks, never a connection: a label that names no
 * functor or signal leaves the object without one instead of failing the
 * load.
 */
struct contassign_driver_resolv_s : public resolv_list_s {
      contassign_driver_resolv_s(char*l, vpiHandle obj)
      : resolv_list_s(l), obj_(obj) { }
      bool resolve(bool mes) override
      {
	    vvp_net_t*net = 0;
	    symbol_value_t val = sym_get_value(sym_vpi, label());
	    if (val.ptr) {
		  if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(
			    static_cast<vpiHandle>(val.ptr)))
			net = sig->node;
	    } else {
		  net = lookup_functor_symbol(label());
	    }
	    if (net)
		  vpip_contassign_set_driver(obj_, net);
	    return net != 0 || mes;
      }
    private:
      vpiHandle obj_;
};

void compile_vpi_contassign(char*label, long flags, long str0, long str1,
			    long file_idx, long lineno, char*driver,
			    unsigned argc, vpiHandle*argv)
{
      vpiHandle obj = vpip_make_contassign((int)flags, (int)str0, (int)str1,
					   (unsigned)file_idx, (unsigned)lineno,
					   argc, argv);
      if (obj) compile_vpi_symbol(label, obj);
      if (obj && driver[0])
	    resolv_submit(new contassign_driver_resolv_s(driver, obj));
      else
	    free(driver);
      free(label);
}

class fsm_state_resolv : public resolv_list_s {
    public:
      fsm_state_resolv(char*signal, __vpiScope*scope, bool has_initializer,
                       std::map<std::string, bool> states)
      : resolv_list_s(signal), scope_(scope), has_initializer_(has_initializer),
        states_(std::move(states)) { }

      bool resolve(bool mes) override
      {
	    vpiHandle obj = vvp_lookup_handle(label());
	    if (!obj && !mes)
		  return false;
	    auto*sig = dynamic_cast<__vpiSignal*>(obj);
	    if (!sig || sig->is_netarray || sig->packed_parent
		|| sig->automatic_storage || vpip_scope(sig) != scope_ || !sig->node
		|| (has_initializer_ && sig->get_type_code() == vpiNet)) {
		  fprintf(stderr, "vvp: .fsm/state '%s' is not a packed integral "
			  "signal in the current module.\n", label());
		  ++compile_errors;
		  return true;
	    }
	    auto*filter = sig->node->fil;
	    if ((!dynamic_cast<vvp_wire_vec4*>(filter)
		 && !dynamic_cast<vvp_wire_vec8*>(filter))
		|| filter->filter_size() != sig->width()
		|| states_.begin()->first.size() != sig->width()) {
		  fprintf(stderr, "vvp: .fsm/state '%s' has incompatible state "
			  "encodings or signal width.\n", label());
		  ++compile_errors;
		  return true;
	    }
	    vpip_add_fsm_state_coverage(scope_, filter, has_initializer_,
	                                std::move(states_));
	    return true;
      }

    private:
      __vpiScope*scope_;
      bool has_initializer_;
      std::map<std::string, bool> states_;
};

void compile_fsm_state(char*signal, uint64_t has_initializer, char*encodings)
{
      auto*scope = vpip_peek_current_scope();
      std::istringstream input(encodings);
      delete[] encodings;
      std::map<std::string, bool> states;
      std::string state;
      bool valid = scope && scope->get_type_code() == vpiModule && has_initializer <= 1;
      while (valid && (input >> state)) {
	    valid = state.find_first_not_of("01xz") == std::string::npos
		 && (states.empty() || states.begin()->first.size() == state.size());
	    states.emplace(state, false);
      }
      if (valid && !states.empty()) {
	    resolv_submit(new fsm_state_resolv(signal, scope, has_initializer != 0,
	                                      std::move(states)));
	    return;
      }
      yyerror("invalid .fsm/state scope or state encodings");
      ++compile_errors;
      free(signal);
}

/*
 * Look up vvp_nets in the symbol table. The "source" is the label for
 * the net that I want to feed, and net->port[port] is the vvp_net
 * input that I want that node to feed into. When the name is found,
 * put net->port[port] into the fan-out list for that node.
 */
struct vvp_net_resolv_list_s: public resolv_list_s {

      explicit vvp_net_resolv_list_s(char*l) : resolv_list_s(l) { }
	// port to be driven by the located node.
      vvp_net_ptr_t port;
      bool checked_evcd = false;
      virtual bool resolve(bool mes) override;
};

bool vvp_net_resolv_list_s::resolve(bool mes)
{
      vvp_net_t*tmp = checked_evcd ? lookup_evcd_net(label()) : vvp_net_lookup(label());

      if (tmp) {
	      // Link the input port to the located output.
	    if (auto*core = dynamic_cast<resolv_core*>(port.ptr()->fun))
		  core->set_input_source(port.port(), tmp);
	    else if (auto*ext = dynamic_cast<resolv_extend*>(port.ptr()->fun))
		  ext->set_input_source(port.port(), tmp);
	    tmp->link(port);
	    return true;
      }

      if (mes) {
	    if (checked_evcd) {
		  fprintf(stderr, "vvp: invalid .port/evcd input: %s\n", label());
		  compile_errors += 1;
		  return true;
	    }
	    fprintf(stderr, "unresolved vvp_net reference: %s\n", label());
	    return true;
      }

      return false;
}

inline static
void postpone_functor_input(vvp_net_ptr_t port, char*lab)
{
      struct vvp_net_resolv_list_s*res = new struct vvp_net_resolv_list_s(lab);
      res->port   = port;

      resolv_submit(res);
}


/*
 *  Generic functor reference lookup.
 */

struct functor_gen_resolv_list_s: public resolv_list_s {
      explicit functor_gen_resolv_list_s(char*txt) : resolv_list_s(txt) {
	    ref = 0;
      }
      vvp_net_t**ref;
      bool track_input;
      virtual bool resolve(bool mes) override;
};

bool functor_gen_resolv_list_s::resolve(bool mes)
{
      vvp_net_t*tmp = vvp_net_lookup(label());

      if (tmp) {
	    *ref = tmp;
	    if (track_input)
		  if (auto*buf = dynamic_cast<vvp_fun_bufz*>(tmp->fun))
			buf->track_input();
	    return true;
      }

	/* Symbol not found yet. If this is the final pass, create a
	 * placeholder symbol so opcodes that expect a functor pointer
	 * do not receive a null reference. */
      if (mes) {
	    tmp = new vvp_net_t;
	    define_functor_symbol(label(), tmp);
	    *ref = tmp;
	    unresolved_warn_once("functor stub", label(), "created placeholder net");
      }

      return mes;
}

void functor_ref_lookup(vvp_net_t**ref, char*lab, bool track_input)
{
      struct functor_gen_resolv_list_s*res =
	    new struct functor_gen_resolv_list_s(lab);

      res->ref    = ref;
      res->track_input = track_input;

      resolv_submit(res);
}

/*
 *  vpiHandle lookup
 */

struct vpi_handle_resolv_list_s: public resolv_list_s {
      explicit vpi_handle_resolv_list_s(char*lab) : resolv_list_s(lab) {
	    handle = NULL;
      }
      virtual bool resolve(bool mes) override;
      vpiHandle *handle;
};

double crstring_to_double(const char*label);

static bool resolve_packed_typespec_(const char*label, unsigned width,
                                    bool message_flag, vpiHandle&spec)
{
      vpiHandle type = vvp_lookup_handle(label);
      if (!type && !message_flag) return false;
      if (type && type->get_type_code() == vpiStructTypespec
          && type->vpi_get(vpiPacked) == 1
          && (!width || (width <= INT_MAX
                         && type->vpi_get(vpiSize) == static_cast<int>(width)))) {
	    spec = type;
      } else {
	    fprintf(stderr, "vvp: invalid packed typespec reference %s for width %u\n",
	            label, width);
	    compile_errors += 1;
      }
      return true;
}

class packed_typespec_ref_t : public resolv_list_s {
    public:
      packed_typespec_ref_t(vpiHandle*slot, char*label, unsigned width)
      : resolv_list_s(label), slot_(slot), width_(width) { }

      bool resolve(bool message_flag) override
      {
	    return resolve_packed_typespec_(label(), width_, message_flag, *slot_);
      }

    private:
      vpiHandle*slot_;
      unsigned width_;
};

void compile_packed_typespec_ref(vpiHandle*slot, char*label, unsigned width)
{
      resolv_submit(new packed_typespec_ref_t(slot, label, width));
}

bool vpi_handle_resolv_list_s::resolve(bool mes)
{
      symbol_value_t val = sym_get_value(sym_vpi, label());
      if (!val.ptr && strcmp(label(), "__ivl_vpi_null_op__") == 0) {
	    /* Each omitted argument gets its own expression handle. */
	    *handle = vpip_make_null_op();
	    return true;
      }
      if (!val.ptr && strncmp(label(), "Cr<m", 4) == 0) {
	    *handle = vpip_make_real_const(crstring_to_double(label()));
	    return true;
      }
      if (!val.ptr && c4string_test(label())) {
	    val.ptr = vpip_make_binary_const(c4string_to_vector4(label()), false);
	    sym_set_value(sym_vpi, label(), val);
      }
      if (!val.ptr) {
	    // check for thread access symbols
	    unsigned base;
	    size_t n = 0;
	    char ss[32];
	    const char*vec4 = nullptr;
	    if (strncmp(label(), "S<", 2) == 0
		&& (vec4 = strchr(label() + 2, ','))
		&& strncmp(vec4, ",vec4,", 6) == 0) {
		  // S<depth,vec4,signwidth> can also carry a trailing typespec label.
		  char*end;
		  unsigned long long depth = strtoull(label() + 2, &end, 10);
		  bool valid_depth = end == vec4 && end != label() + 2 && depth <= UINT_MAX;
		  char sign = vec4[6];
		  const char*width_start = sign ? vec4 + 7 : vec4 + 6;
		  unsigned long long width = strtoull(width_start, &end, 10);
		  bool typed = *end == ',';
		  size_t suffix_len = strlen(end);
		  bool valid_suffix = typed
			? suffix_len >= 3 && end[suffix_len - 1] == '>' &&
			  width && width <= INT_MAX
			: strcmp(end, ">") == 0 && width <= UINT_MAX;
		  vpiHandle spec = nullptr;
		  if (!valid_depth || (sign != 's' && sign != 'u') ||
		      end == width_start || !valid_suffix) {
			fprintf(stderr, "vvp: invalid vector stack argument %s\n", label());
			compile_errors += 1;
			val.ptr = vpip_make_null_const();
		  } else {
			if (typed) {
			      std::string type_label(end + 1, suffix_len - 2);
			      if (!resolve_packed_typespec_(type_label.c_str(), width, mes, spec))
				    return false;
			}
			val.ptr = vpip_make_vthr_vec4_stack(depth, sign == 's', width, spec);
		  }
		  sym_set_value(sym_vpi, label(), val);

	    } else if (2 == sscanf(label(), "W<%u,%[r]>%zn", &base, ss, &n)
		       && n == strlen(label())) {

		  val.ptr = vpip_make_vthr_word(base, ss);
		  sym_set_value(sym_vpi, label(), val);

	    } else if (1 == sscanf(label(), "S<%u,str>%zn", &base, &n)
		       && n == strlen(label())) {

		  val.ptr = vpip_make_vthr_str_stack(base);
		  sym_set_value(sym_vpi, label(), val);

	    } else if (1 == sscanf(label(), "S<%u,obj>%zn", &base, &n)
		       && n == strlen(label())) {

		  val.ptr = vpip_make_vthr_obj_stack(base);
		  sym_set_value(sym_vpi, label(), val);

	    } else if (2 == sscanf(label(), "S<%u,obj,%31[^>]>%zn",
		                   &base, ss, &n)
		       && n == strlen(label())) {

		  val.ptr = vpip_make_vthr_obj_stack(base, strdup(ss));
		  sym_set_value(sym_vpi, label(), val);

	    } else if (strncmp(label(), "CM<", 3) == 0) {
		  /* CM<signal_label,member_name>: the named declared member
		     of an object variable (IEEE 1800-2023 37.79), resolved
		     through the declared property identity so the member
		     keeps its own type and value. */
		  const char*comma = strchr(label() + 3, ',');
		  const char*close = strrchr(label(), '>');
		  if (comma && close > comma) {
			std::string base_label(label() + 3, comma);
			symbol_value_t base_val
			      = sym_get_value(sym_vpi, base_label.c_str());
			if (base_val.ptr) {
			      std::string member_name(comma + 1, close);
			      val.ptr = vpip_class_member_by_name(
				    static_cast<vpiHandle>(base_val.ptr),
				    member_name.c_str());
			}
		  }
	    }

      }

      if (!val.ptr) {
	    // check for memory word  M<mem,base,wid>
      }

      if (strcmp(label(), "null") == 0) {
	    val.ptr = vpip_make_null_const();
	    sym_set_value(sym_vpi, label(), val);
      }

      if (val.ptr) {
	    *handle = static_cast<vpiHandle>(val.ptr);
	    return true;
      }

      if (mes) {
	    /* G47: v<hex>_<N> labels are class-property signal references.
	       Class properties are not addressable via VPI, so a null
	       handle is the correct silent fallback — no warning needed. */
	    const char*lp = label();
	    bool is_class_prop = (lp[0] == 'v' && lp[1] != '<'
				  && strchr(lp, '_') != nullptr);
	    if (!is_class_prop)
		  unresolved_warn_once("vpi name lookup", lp, "using null handle");
	    val.ptr = vpip_make_null_const();
	    sym_set_value(sym_vpi, label(), val);
	    *handle = static_cast<vpiHandle>(val.ptr);
	    return true;
      }

      return false;
}

void compile_vpi_lookup(vpiHandle *handle, char*label)
{
      if (strcmp(label, "$time") == 0) {
	    *handle = vpip_sim_time(vpip_peek_current_scope(), false);
	    free(label);
	    return;
      }

      if (strcmp(label, "$stime") == 0) {
	    *handle = vpip_sim_time(vpip_peek_current_scope(), true);
	    free(label);
	    return;
      }

      if (strcmp(label, "$realtime") == 0) {
	    *handle = vpip_sim_realtime(vpip_peek_current_scope());
	    free(label);
	    return;
      }

      if (strcmp(label, "$simtime") == 0) {
	    *handle = vpip_sim_time(0, false);
	    free(label);
	    return;
      }

      struct vpi_handle_resolv_list_s*res
	    = new struct vpi_handle_resolv_list_s(label);

      res->handle = handle;
      resolv_submit(res);
}

/* A .vpi_3042_operand relation must resolve to the real object the
   assignment drives or reads. An unresolved label is a compile error,
   not a silent null fallback. */
struct vpi_operand_resolv_list_s: public vpi_handle_resolv_list_s {
      explicit vpi_operand_resolv_list_s(char*lab)
	    : vpi_handle_resolv_list_s(lab) { }
      bool resolve(bool mes) override
      {
	    /* The generic resolution accepts registered labels and the
	       synthesized forms. Retry until the last pass: an alias net is
	       registered only after the net it aliases is known. */
	    if (vpi_handle_resolv_list_s::resolve(false)) {
		  if (*handle) *handle = vpip_wrap_refobj(*handle);
		  return true;
	    }
	    if (!mes) return false;
	    fprintf(stderr, "vvp: unresolved .vpi_3042_operand label %s\n",
		    label());
	    compile_errors += 1;
	    *handle = vpip_make_null_const();
	    return true;
      }
};

void compile_vpi_operand_lookup(vpiHandle *handle, char*label)
{
      struct vpi_operand_resolv_list_s*res = new vpi_operand_resolv_list_s(label);

      res->handle = handle;
      resolv_submit(res);
}

/* A /proto operand is narrower than a generic VPI reference: it must resolve
 * to the class_type record that describes the value element. Validate it in
 * the deferred resolver so forward labels are accepted, while wrong-kind and
 * unresolved handles make the VVP image non-runnable instead of surviving to
 * a runtime dynamic_cast/assert. */
struct container_prototype_resolv_list_s: public resolv_list_s {
      container_prototype_resolv_list_s(char*lab,
	    struct vvp_container_opcode_data_s*data_arg,
	    const char*opcode_arg, const char*path_arg, unsigned line_arg)
	: resolv_list_s(lab), data(data_arg), opcode(strdup(opcode_arg)),
	  path(strdup(path_arg ? path_arg : "<unknown>")), line(line_arg)
      { }

      ~container_prototype_resolv_list_s() override
      { free(opcode); free(path); }

      bool resolve(bool mes) override;

      struct vvp_container_opcode_data_s*data;
      char*opcode;
      char*path;
      unsigned line;
};

bool container_prototype_resolv_list_s::resolve(bool mes)
{
      symbol_value_t val = sym_get_value(sym_vpi, label());
      if (val.ptr) {
	    __vpiHandle*handle = static_cast<__vpiHandle*>(val.ptr);
	    const class_type*prototype =
		  dynamic_cast<const class_type*>(handle);
	    if (prototype && prototype->is_struct_type()) {
		  data->prototype = handle;
		  return true;
	    }

	    if (prototype)
		  fprintf(stderr,
			  "%s:%u: %s prototype '%s' is not an unpacked-struct/union definition\n",
			  path, line, opcode, label());
	    else
		  fprintf(stderr,
			  "%s:%u: %s prototype '%s' is not a class definition\n",
			  path, line, opcode, label());
	    compile_errors += 1;
	    return true;
      }

      if (!mes)
	    return false;

      fprintf(stderr, "%s:%u: %s prototype '%s' is unresolved\n",
	      path, line, opcode, label());
      compile_errors += 1;
      return true;
}

static void compile_container_prototype_lookup(
      struct vvp_container_opcode_data_s*data, char*label,
      const char*opcode)
{
      struct container_prototype_resolv_list_s*res =
	    new struct container_prototype_resolv_list_s(
		  label, data, opcode, yypath, yyline);
      resolv_submit(res);
}

/*
 * Code Label lookup
 */

struct code_label_resolv_list_s: public resolv_list_s {
      code_label_resolv_list_s(char*lab, bool cptr2, bool required)
      : resolv_list_s(lab), required_(required) {
	    code = NULL;
	    cptr2_flag = cptr2;
      }
      struct vvp_code_s *code;
      bool cptr2_flag;
      bool required_;
      virtual bool resolve(bool mes) override;
};

bool code_label_resolv_list_s::resolve(bool mes)
{
      static int dispatch_warn_enabled = -1;
      if (dispatch_warn_enabled < 0) {
            const char*env = getenv("IVL_UNRESOLVED_DISPATCH_WARN");
            dispatch_warn_enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      symbol_value_t val = sym_get_value(sym_codespace, label());
      symbol_value_t scope_val = sym_get_value(sym_code_scope, label());
      std::string alias_used;
      std::string dispatch_used;
      symbol_value_t dispatch_scope_val;
      dispatch_scope_val.ptr = 0;
      if (!val.ptr && mes && strncmp(label(), "TD_", 3) == 0) {
	    std::string alias = label();
	    size_t pkg_dot = alias.find('.');
	    while (!val.ptr && pkg_dot != std::string::npos) {
		  size_t drop_dot = alias.find('.', pkg_dot + 1);
		  if (drop_dot == std::string::npos)
			break;
		  alias = alias.substr(0, pkg_dot + 1) + alias.substr(drop_dot + 1);
		  val = sym_get_value(sym_codespace, alias.c_str());
		  if (val.ptr) {
			alias_used = alias;
			scope_val = sym_get_value(sym_code_scope, alias.c_str());
		  }
	    }
      }
      if (val.ptr && strncmp(label(), "TD_uvm_pkg.uvm_coreservice_t.", 29) == 0) {
	    vvp_code_t base_code = reinterpret_cast<vvp_code_t>(val.ptr);
	    if (base_code && base_code->opcode == of_END) {
		  const char*method = label() + 29;
		  std::string override_label = "TD_uvm_pkg.uvm_default_coreservice_t.";
		  override_label += method;
		  symbol_value_t override_val = sym_get_value(sym_codespace, override_label.c_str());
		  if (override_val.ptr) {
			val = override_val;
			dispatch_used = override_label;
			dispatch_scope_val = sym_get_value(sym_code_scope, override_label.c_str());
			if (dispatch_warn_enabled)
			      unresolved_warn_once("code label dispatch", label(), dispatch_used.c_str());
			if (dispatch_scope_val.ptr == 0 && dispatch_warn_enabled)
			      unresolved_warn_once("code scope dispatch-miss", label(), dispatch_used.c_str());
		  }
	    }
      }
      if (val.ptr) {
	    (void)alias_used;
	    (void)dispatch_used;
	    if (cptr2_flag)
		  code->cptr2 = reinterpret_cast<vvp_code_t>(val.ptr);
	    else
		  code->cptr = reinterpret_cast<vvp_code_t>(val.ptr);

	    if (cptr2_flag && !dispatch_used.empty()
		&& (code->opcode == of_CALLF_OBJ
		    || code->opcode == of_CALLF_OBJ_V
		    || code->opcode == of_CALLF_REAL
		    || code->opcode == of_CALLF_REAL_V
		    || code->opcode == of_CALLF_STR
		    || code->opcode == of_CALLF_STR_V
		    || code->opcode == of_CALLF_VEC4
		    || code->opcode == of_CALLF_VEC4_V
		    || code->opcode == of_CALLF_VOID
		    || code->opcode == of_CALLF_VOID_V)) {
		  if (dispatch_scope_val.ptr != 0) {
			code->scope = reinterpret_cast<__vpiScope*>(dispatch_scope_val.ptr);
			if (dispatch_warn_enabled)
			      unresolved_warn_once("code scope dispatch", label(), dispatch_used.c_str());
		  } else if (scope_val.ptr != 0) {
			code->scope = reinterpret_cast<__vpiScope*>(scope_val.ptr);
		  }
	    }
	    return true;
      }

      if (mes) {
            if (required_) {
                  fprintf(stderr, "vvp: unresolved alias expression code label %s\n",
                          label());
                  compile_errors += 1;
                  return true;
            }
	    unresolved_warn_once("code label", label(), "using null code target");
	    if (cptr2_flag)
		  code->cptr2 = codespace_null();
	    else
		  code->cptr = codespace_null();
	    return true;
      }

      return false;
}

void code_label_lookup(struct vvp_code_s *code, char *label, bool cptr2,
                       bool required)
{
      struct code_label_resolv_list_s *res
	    = new struct code_label_resolv_list_s(label, cptr2, required);

      res->code  = code;

      resolv_submit(res);
}

bool compile_lookup_code_scope(const char*label, vvp_code_t*code,
                               __vpiScope**scope, bool exact)
{
      if (!label)
            return false;

      std::map<std::string, runtime_code_scope_entry_s>::const_iterator cur
            = runtime_code_scope_map.find(label);
      if (cur != runtime_code_scope_map.end()) {
            if (code)
                  *code = cur->second.code;
            if (scope)
                  *scope = cur->second.scope;
            return true;
      }

      if (!exact && runtime_lookup_code_scope_by_suffix_(label, code, scope))
            return true;

      if (!sym_codespace)
            return false;

      symbol_value_t val = sym_get_value(sym_codespace, label);
      if (!val.ptr)
            return false;

      if (code)
            *code = reinterpret_cast<vvp_code_t>(val.ptr);
      if (scope) {
            symbol_value_t scope_val = sym_get_value(sym_code_scope, label);
            *scope = reinterpret_cast<__vpiScope*>(scope_val.ptr);
      }

      return true;
}

/*
 * DPI export registry (IEEE 1800-2017 35.5). Keyed by exported C name.
 * Populated from :export_dpi directives during link; the map persists past
 * compile_cleanup (like runtime_code_scope_map) so the runtime dispatcher
 * can find its entries.
 */
struct dpi_export_rec_s {
      std::string td_label;
      char ret_sig;
      std::string arg_sig;
      vvp_net_t*ret_net;
      std::vector<vvp_net_t*> arg_nets;
      std::vector<vvp_array_t> arg_arrays;
};
// A C name maps to one record per exported instance (a module exporting a
// subroutine and instantiated N times registers N records).
static std::map<std::string, std::vector<dpi_export_rec_s> > dpi_export_map;

static bool dpi_export_array_letter_(char letter)
{
      return letter == 'O' || letter == 'Q' || letter == 'R'
	  || letter == 'B' || letter == 'G'
	  || letter == 'X' || letter == 'Y';
}

void compile_export_dpi(char*c_name, char*td_label, char*ret_sig,
			char*arg_sig, char*ret_net, char*arg_nets)
{
      dpi_export_rec_s rec;
      rec.td_label = td_label;
      rec.ret_sig = ret_sig[0] ? ret_sig[0] : 'v';
      rec.arg_sig = arg_sig;

	/* Resolve the return net now (the VPI symbol table is freed after
	   link). Empty label means a void function or a task. */
      rec.ret_net = (ret_net && ret_net[0]) ? vvp_net_lookup(ret_net) : 0;
      if (ret_net && ret_net[0] && rec.ret_net == 0) {
	    fprintf(stderr, "error: DPI export '%s' return net '%s' "
		    "not found.\n", c_name, ret_net);
	    compile_errors += 1;
      }

	/* Split the argument labels, resolving array storage separately from nets. */
      unsigned arg_index = 0;
      for (char*cur = arg_nets ; cur && *cur ; ) {
	    while (*cur == ' ') cur += 1;
	    if (*cur == 0) break;
	    char*end = cur;
	    while (*end && *end != ' ') end += 1;
	    char save = *end;
	    *end = 0;
	    char letter = arg_index * 2 < rec.arg_sig.size()
		  ? rec.arg_sig[arg_index * 2] : 0;
	    if (dpi_export_array_letter_(letter)) {
		  vvp_array_t array = array_find(cur);
		  if (array == 0) {
			fprintf(stderr, "error: DPI export '%s' argument array '%s' "
				"not found.\n", c_name, cur);
			compile_errors += 1;
		  }
		  rec.arg_arrays.push_back(array);
		  rec.arg_nets.push_back(0);
	    } else {
		  vvp_net_t*net = vvp_net_lookup(cur);
		  if (net == 0) {
			fprintf(stderr, "error: DPI export '%s' argument net '%s' "
				"not found.\n", c_name, cur);
			compile_errors += 1;
		  }
		  rec.arg_nets.push_back(net);
		  rec.arg_arrays.push_back(0);
	    }
	    arg_index += 1;
	    *end = save;
	    cur = end;
      }

      dpi_export_map[c_name].push_back(rec);

      free(c_name);
      free(td_label);
      free(ret_sig);
      free(arg_sig);
      free(ret_net);
      free(arg_nets);
}

unsigned dpi_export_count(const char*c_name)
{
      std::map<std::string, std::vector<dpi_export_rec_s> >::const_iterator cur
	    = dpi_export_map.find(c_name);
      if (cur == dpi_export_map.end())
	    return 0;
      return (unsigned) cur->second.size();
}

bool dpi_export_lookup(const char*c_name, unsigned index,
		       struct dpi_export_info_s*out)
{
      std::map<std::string, std::vector<dpi_export_rec_s> >::const_iterator cur
	    = dpi_export_map.find(c_name);
      if (cur == dpi_export_map.end())
	    return false;
      if (index >= cur->second.size())
	    return false;

      const dpi_export_rec_s&rec = cur->second[index];
      out->td_label = rec.td_label.c_str();
      out->ret_sig  = rec.ret_sig;
      out->arg_sig  = rec.arg_sig.c_str();
      out->ret_net  = rec.ret_net;
      out->arg_nets = rec.arg_nets.empty() ? 0 : &rec.arg_nets[0];
      out->arg_arrays = rec.arg_arrays.empty() ? 0 : &rec.arg_arrays[0];
      out->nargs    = rec.arg_nets.size();
      return true;
}

struct code_array_resolv_list_s: public resolv_list_s {
      explicit code_array_resolv_list_s(char*lab) : resolv_list_s(lab) {
	    code = NULL;
      }
      struct vvp_code_s *code;
      virtual bool resolve(bool mes) override;
};

static std::map<vvp_code_t, std::string> deferred_array_labels;

bool code_array_resolv_list_s::resolve(bool mes)
{
      (void)mes;
      code->array = array_find(label());
      if (code->array != 0) {
	    deferred_array_labels.erase(code);
	    return true;
      }

	/* Leave code->array as null; opcodes using it must guard against null
	   and re-resolve at runtime if the array definition arrives later. */
      return true;
}

static void compile_array_lookup(struct vvp_code_s*code, char*label)
{
      code->array = array_find(label);
      if (code->array != 0) {
	    free(label);
	    return;
      }

      deferred_array_labels[code] = label;
      struct code_array_resolv_list_s *res
	    = new struct code_array_resolv_list_s(label);

      res->code  = code;

      resolv_submit(res);
}

void compile_resolve_pending_label(const char*label)
{
      if (!(label && *label))
            return;

      resolv_list_s**curp = &resolv_list;
      while (*curp) {
            resolv_list_s*cur = *curp;
            if (strcmp(cur->label(), label) != 0) {
                  curp = &cur->next;
                  continue;
            }

            if (cur->resolve(false)) {
                  *curp = cur->next;
                  delete cur;
            } else {
                  curp = &cur->next;
            }
      }
}

static std::list<struct __vpiSysTaskCall*> scheduled_compiletf;
static std::map<std::string, unsigned> unresolved_warn_emitted_by_kind;
static std::map<std::string, unsigned> unresolved_warn_suppressed_by_kind;
static const unsigned unresolved_warn_limit_per_kind = 8;

static void unresolved_warn_once(const char*kind, const char*label, const char*detail)
{
      static std::set<std::string> warned;
      std::string key(kind);
      key += ":";
      key += label;

      if (!warned.insert(key).second)
	    return;

      std::string kind_key(kind);
      unsigned& emitted = unresolved_warn_emitted_by_kind[kind_key];
      if (emitted >= unresolved_warn_limit_per_kind) {
            unresolved_warn_suppressed_by_kind[kind_key] += 1;
            return;
      }
      emitted += 1;
      fprintf(stderr, "unresolved %s: %s; %s\n", kind, label, detail);
}

bool compile_runtime_resolve_array(vvp_code_t code, const char*op)
{
      if (!code)
            return false;

      if (code->array != 0)
            return true;

      std::map<vvp_code_t, std::string>::iterator cur = deferred_array_labels.find(code);
      if (cur == deferred_array_labels.end())
            return false;

      code->array = array_find(cur->second.c_str());
      if (code->array != 0) {
            deferred_array_labels.erase(cur);
            return true;
      }

      unresolved_warn_once(op ? op : "array",
                           cur->second.c_str(),
                           "runtime array lookup failed");
      return false;
}

void compile_runtime_cleanup(void)
{
      deferred_array_labels.clear();
}

void compile_compiletf(struct __vpiSysTaskCall*obj)
{
      if (obj->defn->info.compiletf == 0)
	    return;

      scheduled_compiletf.push_back(obj);
}

/*
 * When parsing is otherwise complete, this function is called to do
 * the final stuff. Clean up deferred linking here.
 */

void compile_cleanup(void)
{
      int lnerrs = -1;
      int nerrs = 0;
      int last;

      if (verbose_flag) {
	    fprintf(stderr, " ... Linking\n");
	    fflush(stderr);
      }

      do {
	    resolv_list_s *res = resolv_list;
	    resolv_list = 0x0;
	    last = nerrs == lnerrs;
	    lnerrs = nerrs;
	    nerrs = 0;
	    while (res) {
		  resolv_list_s *cur = res;
		  res = res->next;
		  if (cur->resolve(last))
			delete cur;
		  else {
			nerrs++;
			cur->next = resolv_list;
			resolv_list = cur;
		  }
	    }
	      if (nerrs && last)
		  fprintf(stderr,
			  "compile_cleanup: %d unresolved items\n",
			  nerrs);
      } while (nerrs && !last);

      for (std::map<std::string, unsigned>::const_iterator it = unresolved_warn_suppressed_by_kind.begin()
             ; it != unresolved_warn_suppressed_by_kind.end() ; ++it) {
            if (it->second == 0)
                  continue;
            fprintf(stderr,
                    "unresolved %s: %u additional diagnostics suppressed (limit %u)\n",
                    it->first.c_str(), it->second, unresolved_warn_limit_per_kind);
      }

      compile_errors += nerrs;

      compile_vpi_inst_array_finish();

      link_evcd_endpoints();
      link_evcd_components();
      compile_link_vpi_aliases();

      if (!nerrs) {
            for (size_t idx = 0; idx < deferred_assertion_registrations.size();
                 idx += 1) {
                  vvp_code_t code = deferred_assertion_registrations[idx];
                  __vpiScope*scope = dynamic_cast<__vpiScope*>(
                        reinterpret_cast<vpiHandle>(code->cptr2));
                  unsigned source_id = 0;
                  unsigned assertion_kind = 0;
                  unsigned file_idx = 0;
                  unsigned line = 0;
                  unsigned is_final = 0;
                  unsigned start_line = 0, start_col = 0;
                  unsigned end_line = 0, end_col = 0;
                  int consumed = 0;
                  int fields = 0;
                  /* The optional fifth field (0 = observed, 1 = final)
                     selects the 20.11 assertion_type bit. The complete new
                     form appends start_line,start_col,end_line,end_col. */
                  if (code->text)
                        fields = sscanf(
                              code->text,
                              "%u,%u,%u,%u,%u,%u,%u,%u,%u%n",
                              &source_id, &assertion_kind, &file_idx, &line,
                              &is_final, &start_line, &start_col, &end_line,
                              &end_col, &consumed);
                  if (fields != 9) {
                        start_line = 0;
                        start_col = 0;
                        end_line = 0;
                        end_col = 0;
                        consumed = 0;
                        fields = 0;
                        if (code->text)
                              fields = sscanf(
                                    code->text, "%u,%u,%u,%u,%u%n",
                                    &source_id, &assertion_kind, &file_idx,
                                    &line, &is_final, &consumed);
                  }
                  if (fields != 9 && fields != 5) {
                        is_final = 0;
                        consumed = 0;
                        fields = 0;
                        if (code->text)
                              fields = sscanf(
                                    code->text, "%u,%u,%u,%u%n",
                                    &source_id, &assertion_kind, &file_idx,
                                    &line, &consumed);
                  }
                  bool range_defined = start_line || start_col
                        || end_line || end_col;
                  bool range_ok = !range_defined
                        || (start_line && start_col && end_line && end_col
                            && start_line <= end_line
                            && (start_line < end_line
                                || start_col <= end_col)
                            && start_line <= 0x7fffffffU
                            && start_col <= 0x7fffffffU
                            && end_line <= 0x7fffffffU
                            && end_col <= 0x7fffffffU);
                  if (!code->text || (fields != 9 && fields != 5
			      && fields != 4)
		      || !consumed || code->text[consumed] != 0
                      || is_final > 1 || !range_ok
		      || !source_id || !line || file_idx >= file_names.size()
		      || (assertion_kind != 1 && assertion_kind != 2
			  && assertion_kind != 4)
		      || !scope) {
                        fprintf(stderr,
                                "vvp: invalid deferred assertion registration.\n");
                        compile_errors += 1;
                        continue;
                  }
                  vpip_register_deferred_assertion(
                        static_cast<unsigned long>(source_id),
			assertion_kind, file_idx, line, scope, is_final != 0,
			(PLI_INT32)start_line, (PLI_INT32)start_col,
			(PLI_INT32)end_line, (PLI_INT32)end_col);
            }
      }
      deferred_assertion_registrations.clear();

      if (!nerrs) {
	    for (size_t idx = 0; idx < immediate_assertion_registrations.size();
		 idx += 1) {
		  vvp_code_t code = immediate_assertion_registrations[idx];
		  __vpiScope*scope = dynamic_cast<__vpiScope*>(
			reinterpret_cast<vpiHandle>(code->cptr2));
		  unsigned source_id = 0;
		  unsigned assertion_kind = 0;
		  unsigned file_idx = 0;
		  unsigned line = 0;
		  unsigned start_line = 0, start_col = 0;
		  unsigned end_line = 0, end_col = 0;
		  int consumed = 0;
		  bool marked = code->text && code->text[0] == '@';
		  int fields = 0;
		  if (marked)
			fields = sscanf(code->text,
				"@%u,%u,%u,%u,%u,%u,%u,%u,%n",
				&source_id, &assertion_kind, &file_idx, &line,
				&start_line, &start_col, &end_line, &end_col,
				&consumed);
		  else if (code->text)
			fields = sscanf(code->text, "%u,%u,%u,%u,%n", &source_id,
				&assertion_kind, &file_idx, &line, &consumed);
		  bool range_present = start_line || start_col || end_line || end_col;
		  bool range_ok = !range_present
			|| (start_line && start_col && end_line && end_col
			    && start_line <= end_line
			    && (start_line < end_line || start_col <= end_col));
		  if (!code->text || fields != (marked ? 8 : 4)
		      || !source_id || !line || file_idx >= file_names.size()
		      || (assertion_kind != 1 && assertion_kind != 2
			  && assertion_kind != 4)
		      || !range_ok
		      || source_id > INT32_MAX || line > INT32_MAX
		      || start_line > INT32_MAX || start_col > INT32_MAX
		      || end_line > INT32_MAX || end_col > INT32_MAX
		      || !code->text[consumed] || !scope) {
			fprintf(stderr,
				"vvp: invalid immediate assertion registration.\n");
			compile_errors += 1;
			continue;
		  }
		  std::string assertion_name =
			decode_vvp_string_(code->text + consumed);
		  if (assertion_name.empty()) {
			fprintf(stderr,
				"vvp: immediate assertion registration has an empty name.\n");
			compile_errors += 1;
			continue;
		  }
		  vpip_register_immediate_assertion(
			static_cast<PLI_INT32>(source_id), assertion_name.c_str(),
			file_names[file_idx], static_cast<PLI_INT32>(line),
			static_cast<PLI_INT32>(assertion_kind),
			static_cast<PLI_INT32>(start_line),
			static_cast<PLI_INT32>(start_col),
			static_cast<PLI_INT32>(end_line),
			static_cast<PLI_INT32>(end_col), scope);
	    }
      }
      immediate_assertion_registrations.clear();

      if (decl_attribute_file_count > file_names.size()) {
	    fprintf(stderr, "vvp: invalid .attribute file index.\n");
	    compile_errors += 1;
      }

      if (verbose_flag) {
	    fprintf(stderr, " ... Removing symbol tables\n");
	    fflush(stderr);
      }

	/* After compile is complete, the vpi symbol table is no
	   longer needed. VPI objects are located by following
	   scopes. */
      delete_symbol_table(sym_vpi);
      sym_vpi = 0;

	/* Don't need the code labels. The instructions have numeric
	   pointers in them, the symbol table is no longer needed. */
      delete_symbol_table(sym_codespace);
      sym_codespace = 0;

      delete_symbol_table(sym_code_scope);
      sym_code_scope = 0;

      delete_symbol_table(sym_functors);
      sym_functors = 0;

      delete_udp_symbols();

      compile_island_cleanup();

      if (verbose_flag) {
	    fprintf(stderr, " ... Compiletf functions\n");
	    fflush(stderr);
      }

      assert(vpi_mode_flag == VPI_MODE_NONE);
      vpi_mode_flag = VPI_MODE_COMPILETF;

      while (! scheduled_compiletf.empty()) {
	    struct __vpiSysTaskCall*obj = scheduled_compiletf.front();
	    scheduled_compiletf.pop_front();
	    vpip_cur_task = obj;
	    obj->defn->info.compiletf (obj->defn->info.user_data);
	    vpip_cur_task = 0;
      }

      vpi_mode_flag = VPI_MODE_NONE;
}

void compile_vpi_symbol(const char*label, vpiHandle obj)
{
      symbol_value_t val;
      val.ptr = obj;
      sym_set_value(sym_vpi, label, val);
}

vpiHandle compile_vpi_symbol_lookup(const char*label)
{
      symbol_value_t val = sym_get_value(sym_vpi, label);
      return static_cast<vpiHandle>(val.ptr);
}

/*
 * Initialize the compiler by allocation empty symbol tables and
 * initializing the various address spaces.
 */
/*
 * opcode_table is searched with bsearch(), so it has to be sorted by
 * mnemonic. A single entry in the wrong place does not break only that
 * entry: bsearch then mis-navigates a whole RANGE, and unrelated
 * instructions that have worked for years start reporting "Invalid
 * opcode" at load time -- a legal design simply refuses to run, and the
 * message points at the innocent instruction rather than at the table.
 *
 * That is far too quiet a failure for an invariant a one-line edit can
 * violate, so check it once at startup and name the offending pair.
 */
static void check_opcode_table_order_(void)
{
      for (unsigned idx = 1 ; idx < opcode_count ; idx += 1) {
	    if (strcmp(opcode_table[idx-1].mnemonic,
		       opcode_table[idx].mnemonic) < 0)
		  continue;

	    fprintf(stderr, "COMPILER ERROR: the vvp opcode table is not "
		    "sorted: \"%s\" precedes \"%s\". The table is searched "
		    "with bsearch(), so this silently breaks lookups for a "
		    "range of unrelated instructions.\n",
		    opcode_table[idx-1].mnemonic, opcode_table[idx].mnemonic);
	    exit(1);
      }
}

void compile_init(void)
{
      check_opcode_table_order_();

      vpip_reset_port_info_evcd_budget();

      sym_vpi = new_symbol_table();

      sym_functors = new_symbol_table();

      sym_codespace = new_symbol_table();
      sym_code_scope = new_symbol_table();
      runtime_code_scope_map.clear();
      codespace_init();
}

void compile_load_vpi_module(char*name)
{
      vpip_load_module(name);
      delete[] name;
}

void compile_vpi_time_precision(long pre)
{
      vpip_set_time_precision(pre);
}

/*
 * Convert a Cr string value to double.
 *
 * The format is broken into mantissa and exponent.
 * The exponent in turn includes a sign bit.
 *
 * The mantissa is a 64bit integer value (encoded in hex).
 *
 * The exponent included the sign bit (0x4000) and the binary
 * exponent offset by 0x1000. The actual exponent is the
 * encoded exponent - 0x1000.
 *
 * The real value is sign * (mant ** exp).
 */
static bool crstring_header_test(const char*str)
{
      if ((str[0] != 'C') && (str[0] != 'c'))
	    return false;
      if ((str[1] != 'r') || (str[2] != '<'))
	    return false;

      return true;
}

bool crstring_test(const char*str)
{
      if (!crstring_header_test(str))
	    return false;
      const char*tp = strchr(str, '>');
      if (tp == 0) return false;
      if (tp[1] != 0) return false;

      if ((strspn(str+3, "0123456789abcdefmg")+3) != (size_t)(tp - str))
	  return false;

      return true;
}

double crstring_to_double(const char*label)
{
      assert(crstring_header_test(label));

      const char*cp = label+3;
      assert(*cp == 'm');
      cp += 1;
      char*ep;
      uint64_t mant = strtoull(cp, &ep, 16);
      cp = ep;
      assert(*cp == 'g');
      cp += 1;
      int exp = strtoul(cp, 0, 16);

      double tmp;
      if (mant == 0 && exp == 0x3fff) {
	    tmp = INFINITY;
      } else if (mant == 0 && exp == 0x7fff) {
	    tmp = -INFINITY;
      } else if (exp == 0x3fff) {
	    tmp = nan("");
      } else {
	    double sign = (exp & 0x4000)? -1.0 : 1.0;
	    exp &= 0x1fff;

	    tmp = sign * ldexp((double)mant, exp - 0x1000);
      }

      return tmp;
}

/*
 * Run through the arguments looking for the nodes that are
 * connected to my input ports. For each source functor that I
 * find, connect the output of that functor to the indexed
 * input by inserting myself (complete with the port number in
 * the vvp_ipoint_t) into the list that the source heads.
 *
 * If the source functor is not declared yet, then don't do
 * the link yet. Save the reference to be resolved later.
 *
 * If the source is a constant value, then set the ival of the functor
 * and skip the symbol lookup.
 */

void input_connect(vvp_net_t*fdx, unsigned port, char*label)
{
      vvp_net_ptr_t ifdx = vvp_net_ptr_t(fdx, port);

	/* Is this a vvp_vector4_t constant value? */
      if (c4string_test(label)) {

	    vvp_vector4_t tmp = c4string_to_vector4(label);

	      // Inputs that are constants are scheduled to execute as
	      // soon at the simulation starts. In Verilog, constants
	      // start propagating when the simulation starts, just
	      // like any other signal value. But letting the
	      // scheduler distribute the constant value has the
	      // additional advantage that the constant is not
	      // propagated until the network is fully linked.
	      // For constants that initialise an undriven net, we
	      // schedule execution before time 0, to make sure it
	      // occurs before any sensitive processes are started
	      // or VPI callbacks are executed.
	    if (label[0] == 'c')
		  schedule_init_vector(ifdx, tmp);
	    else
		  schedule_set_vector(ifdx, tmp);

	    free(label);
	    return;
      }

	/* Is this a vvp_vector8_t constant value? */
      if (c8string_test(label)) {

	    vvp_vector8_t tmp = c8string_to_vector8(label);
	    if (label[0] == 'c')
		  schedule_init_vector(ifdx, tmp);
	    else
		  schedule_set_vector(ifdx, tmp);

	    free(label);
	    return;
      }

	/* Handle the Cr<> constant driver, which is a real-value
	   driver. */
      if (crstring_test(label)) {

	    double tmp = crstring_to_double(label);

	    if (label[0] == 'c')
		  schedule_init_vector(ifdx, tmp);
	    else
		  schedule_set_vector(ifdx, tmp);
	    free(label);
	    return;
      }

	/* Handle the general case that this is a label for a node in
	   the vvp net. This arranges for the label to be preserved in
	   a linker list, and linked when the symbol table is
	   complete. */
      postpone_functor_input(ifdx, label);
}

void input_connect_evcd(vvp_net_t*dest, char*label)
{
      if (c4string_test(label) || c8string_test(label)) {
	    input_connect(dest, 0, label);
      } else {
	    auto*ref = new vvp_net_resolv_list_s(label);
	    ref->port = vvp_net_ptr_t(dest, 0);
	    ref->checked_evcd = true;
	    resolv_submit(ref);
      }
}

void inputs_connect(vvp_net_t*fdx, unsigned argc, struct symb_s*argv)
{
      if (argc > 4) {
	    std::cerr << "XXXX argv[0] = " << argv[0].text << std::endl;
      }
      assert(argc <= 4);

      for (unsigned idx = 0;  idx < argc;  idx += 1) {

	    input_connect(fdx, idx, argv[idx].text);
      }
}

void wide_inputs_connect(vvp_wide_fun_core*core,
			 unsigned argc, struct symb_s*argv)
{
	/* Create input functors to receive values from the
	   network. These functors pass the data to the core. */
      unsigned input_functors = (argc+3) / 4;
      for (unsigned idx = 0 ;  idx < input_functors ;  idx += 1) {
	    unsigned base = idx*4;
	    unsigned trans = 4;
	    if (base+trans > argc)
		  trans = argc - base;

	    vvp_wide_fun_t*cur = new vvp_wide_fun_t(core, base);
	    vvp_net_t*ptr = new vvp_net_t;
	    ptr->fun = cur;

	    inputs_connect(ptr, trans, argv+base);
      }
}

template <class T_> void make_arith(T_ *arith, char*label,
				    unsigned argc, struct symb_s*argv)
{
      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = arith;

      define_functor_symbol(label, ptr);
      free(label);

      assert(argc == 2);
      inputs_connect(ptr, argc, argv);

      free(argv);
}

void compile_arith_cast_int(char*label, long width,
                            unsigned argc, struct symb_s*argv)
{
      vvp_arith_cast_int*arith = new vvp_arith_cast_int((unsigned) width);

      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = arith;

      define_functor_symbol(label, ptr);
      free(label);

      assert(argc == 1);
      inputs_connect(ptr, argc, argv);
      free(argv);
}

void compile_arith_cast_vec2(char*label, long width,
			     unsigned argc, struct symb_s*argv)
{
      vvp_arith_cast_vec2*arith = new vvp_arith_cast_vec2((unsigned) width);

      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = arith;

      define_functor_symbol(label, ptr);
      free(label);

      assert(argc == 1);
      inputs_connect(ptr, argc, argv);
      free(argv);
}

void compile_arith_cast_real(char*label, bool signed_flag, bool binary32,
                             unsigned argc, struct symb_s*argv)
{
      vvp_arith_cast_real*arith = new vvp_arith_cast_real(signed_flag,
						  binary32);

      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = arith;

      define_functor_symbol(label, ptr);
      free(label);

      assert(argc == 1);
      inputs_connect(ptr, argc, argv);
      free(argv);
}

void compile_arith_abs(char*label, unsigned argc, struct symb_s*argv)
{
      vvp_arith_abs*arith = new vvp_arith_abs;

      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = arith;

      define_functor_symbol(label, ptr);
      free(label);

      assert(argc == 1);
      inputs_connect(ptr, argc, argv);
      free(argv);
}

void compile_arith_div(char*label, long wid, bool signed_flag,
		       unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    const char *suffix = "";
	    if (signed_flag) suffix = ".s";
	    fprintf(stderr, "%s; .arith/div%s has wrong number of "
	                    "symbols\n", label, suffix);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_arith_div(wid, signed_flag);
      make_arith(arith, label, argc, argv);
}

void compile_arith_div_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s; .arith/divr has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_div_real;
      make_arith(arith, label, argc, argv);
}

void compile_arith_mod(char*label, long wid, bool signed_flag,
		       unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .arith/mod has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_arith_mod(wid, signed_flag);

      make_arith(arith, label, argc, argv);
}

void compile_arith_mod_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .arith/mod.r has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_mod_real;
      make_arith(arith, label, argc, argv);
}

void compile_arith_mult(char*label, long wid,
			unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .arith/mult has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_arith_mult(wid);
      make_arith(arith, label, argc, argv);
}

void compile_arith_mult_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .arith/mult.r has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_mult_real;
      make_arith(arith, label, argc, argv);
}


void compile_arith_pow(char*label, long wid, bool signed_flag,
		       bool base_signed,
		       unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    const char *suffix = "";
	    if (signed_flag) suffix = ".s";
	    fprintf(stderr, "%s .arith/pow%s has wrong number of "
	                    "symbols\n", label, suffix);
	    compile_errors += 1;
	    return;
      }

	  vvp_arith_ *arith = new vvp_arith_pow(wid, signed_flag, base_signed);
      make_arith(arith, label, argc, argv);
}

void compile_arith_pow_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .arith/pow.r has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_pow_real;
      make_arith(arith, label, argc, argv);
}

void compile_arith_sub(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .arith/sub has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_arith_sub(wid);
      make_arith(arith, label, argc, argv);
}

void compile_arith_sub_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s; .arith/sub.r has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_sub_real;
      make_arith(arith, label, argc, argv);
}

void compile_arith_sum(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .arith/sum has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_arith_sum(wid);
      make_arith(arith, label, argc, argv);
}

void compile_arith_sum_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .arith/sum.r has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_arith_sum_real;
      make_arith(arith, label, argc, argv);
}

void compile_cmp_eeq(char*label, long wid,
		     unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eeq has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_eeq(wid);

      make_arith(arith, label, argc, argv);
}

void compile_cmp_nee(char*label, long wid,
		     unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eeq has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_nee(wid);

      make_arith(arith, label, argc, argv);
}

void compile_cmp_eq(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eq has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_eq(wid);
      make_arith(arith, label, argc, argv);
}

void compile_cmp_eqx(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eqx has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_eqx(wid);
      make_arith(arith, label, argc, argv);
}

void compile_cmp_eqz(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eqz has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_eqz(wid);
      make_arith(arith, label, argc, argv);
}

void compile_cmp_eq_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/eq.r has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_cmp_eq_real;
      make_arith(arith, label, argc, argv);
}

void compile_cmp_ne(char*label, long wid, unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/ne has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_ne(wid);
      make_arith(arith, label, argc, argv);
}

void compile_cmp_ne_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/ne.r has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_cmp_ne_real;
      make_arith(arith, label, argc, argv);
}

void compile_cmp_ge(char*label, long wid, bool signed_flag,
		    unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/ge has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_ge(wid, signed_flag);

      make_arith(arith, label, argc, argv);
}

void compile_cmp_ge_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/ge.r has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_cmp_ge_real;
      make_arith(arith, label, argc, argv);
}

void compile_cmp_gt(char*label, long wid, bool signed_flag,
		    unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/gt has wrong number of symbols\n", label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_gt(wid, signed_flag);

      make_arith(arith, label, argc, argv);
}

void compile_cmp_gt_r(char*label, unsigned argc, struct symb_s*argv)
{
      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/gt.r has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_real_ *arith = new vvp_cmp_gt_real;
      make_arith(arith, label, argc, argv);
}

void compile_cmp_weq(char*label, long wid,
		     unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/weq has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_weq(wid);

      make_arith(arith, label, argc, argv);
}

void compile_cmp_wne(char*label, long wid,
		     unsigned argc, struct symb_s*argv)
{
      assert( wid > 0 );

      if (argc != 2) {
	    fprintf(stderr, "%s .cmp/wne has wrong number of symbols\n",label);
	    compile_errors += 1;
	    return;
      }

      vvp_arith_ *arith = new vvp_cmp_wne(wid);

      make_arith(arith, label, argc, argv);
}


void compile_delay(char*label, unsigned width,
                   vvp_delay_t*delay, struct symb_s arg, bool per_bit,
		   bool whole_vector)
{
      vvp_net_t*net = new vvp_net_t;
            vvp_fun_delay*obj = new vvp_fun_delay(net, width, *delay, per_bit,
						   whole_vector);
      net->fun = obj;
      vpip_attach_contassign_delay(obj);

      delete delay;

      input_connect(net, 0, arg.text);

      define_functor_symbol(label, net);
      free(label);
}

void compile_delay(char*label, unsigned width,
                   unsigned argc, struct symb_s*argv, bool ignore_decay,
		   bool per_bit, bool whole_vector)
{
      vvp_delay_t stub (0, 0, 0);
      if (ignore_decay) stub.set_ignore_decay();
      vvp_net_t*net = new vvp_net_t;
            vvp_fun_delay*obj = new vvp_fun_delay(net, width, stub, per_bit,
						   whole_vector, true);
      net->fun = obj;
      vpip_attach_contassign_delay(obj);

      inputs_connect(net, argc, argv);
      free(argv);

      define_functor_symbol(label, net);
      free(label);
}

struct delay_member_resolv_s : public resolv_list_s {
      delay_member_resolv_s(char*label, vvp_fun_delay*target, unsigned slot,
			     std::vector<uint64_t>*path, uint64_t type)
      : resolv_list_s(label), target_(target), slot_(slot), path_(path),
	type_(type) { }

      bool resolve(bool last) override
      {
	    vvp_net_t*net = lookup_functor_symbol(label());
	    const auto*root = net
		  ? dynamic_cast<const vvp_fun_signal_object_sa*>(net->fun) : nullptr;
	    if (target_->bind_member_delay(slot_, root, *path_, type_))
		  return true;

	    // The object and nested struct types can be forward references.
	    if (!last)
		  return false;
	    fprintf(stderr, "vvp: invalid .delay/member property path: %s\n", label());
	    compile_errors += 1;
	    return true;
      }

    private:
      vvp_fun_delay*target_;
      unsigned slot_;
      std::unique_ptr<std::vector<uint64_t>> path_;
      uint64_t type_;
};

void compile_member_delay(char*label, uint64_t width, uint64_t whole,
			  char*input, struct delay_operand_s*operands)
{
      bool valid = width <= UINT_MAX && whole <= 1
	    && !operands[0].omitted && !operands[1].omitted
	    && (operands[0].path || operands[1].path || operands[2].path);
      for (unsigned idx = 0; idx < 3; idx += 1)
	    if (operands[idx].signal && !operands[idx].path
		&& operands[idx].number > 1)
		  valid = false;
      if (!valid) {
	    fprintf(stderr, "vvp: invalid .delay/member statement: %s\n", label);
	    compile_errors += 1;
	    // Preserve the output label while the linker finishes diagnosing
	    // errors. Simulation cannot run with this invalid statement.
	    vvp_net_t*net = new vvp_net_t;
	    net->fun = new vvp_fun_bufz;
	    define_functor_symbol(label, net);
	    for (unsigned idx = 0; idx < 3; idx += 1) {
		  free(operands[idx].signal);
		  delete operands[idx].path;
	    }
	    free(input);
	    free(label);
	    return;
      }

      vvp_time64_t ticks[3] = {0, 0, 0};
      for (unsigned idx = 0; idx < 3; idx += 1)
	    if (!operands[idx].signal)
		  ticks[idx] = operands[idx].number;
      vvp_delay_t delay(ticks[0], ticks[1], ticks[2]);
      if (operands[2].omitted)
	    delay.set_ignore_decay();

      vvp_net_t*net = new vvp_net_t;
      auto*fun = new vvp_fun_delay(net, width, delay, false, whole, true);
      net->fun = fun;
      vpip_attach_contassign_delay(fun);
      input_connect(net, 0, input);
      for (unsigned idx = 0; idx < 3; idx += 1) {
	    const auto&arg = operands[idx];
	    if (arg.path)
		  resolv_submit(new delay_member_resolv_s(
			arg.signal, fun, idx, arg.path, arg.number));
	    else if (arg.signal) {
		  fun->set_member_delay_signal_signed(idx, arg.number != 0);
		  input_connect(net, idx + 1, arg.signal);
	    }
      }
      define_functor_symbol(label, net);
      free(label);
}

void compile_delay_expr(char*label, uint64_t width, uint64_t whole_vector,
			struct symb_s input, struct delay_expr_operand_s*operands)
{
      const unsigned count = operands[2].kind ? 3 : 2;
      __vpiScope*scope = vpip_peek_current_scope();
      bool valid = scope && width <= UINT_MAX && whole_vector <= 1;
      bool dynamic = false;
      vvp_delay_expr_t exprs[3] = {};
      for (unsigned idx = 0; idx < count; idx += 1) {
	    const delay_expr_operand_s&op = operands[idx];
	    if (!op.label) {
		  exprs[idx].ticks = op.ticks;
		  continue;
	    }
	    __vpiScope*expr_scope = 0;
	    if ((op.kind != 'v' && op.kind != 'r')
		|| !compile_lookup_code_scope(op.label, &exprs[idx].code,
					      &expr_scope, true)
		|| expr_scope != scope) {
		  fprintf(stderr, "%s:%u: invalid .delay/e operand %s\n",
			  yypath, yyline, op.label);
		  valid = false;
	    }
	    exprs[idx].real = op.kind == 'r';
	    for (unsigned prev = 0; prev < idx; prev += 1)
		  if (exprs[prev].code == exprs[idx].code
		      && exprs[prev].real != exprs[idx].real)
			valid = false;
	    free(op.label);
	    dynamic = true;
      }

      if (valid && dynamic) {
	    vvp_net_t*net = new vvp_net_t;
	        vvp_fun_delay*fun = new vvp_fun_delay(net, width, vvp_delay_t(0, 0),
						 false, whole_vector);
    net->fun = fun;
    vpip_attach_contassign_delay(fun);
    fun->set_delay_exprs(scope, exprs, count);
	    input_connect(net, 0, input.text);
	    define_functor_symbol(label, net);
      } else {
	    fprintf(stderr, "%s:%u: invalid .delay/e record\n", yypath, yyline);
	    compile_errors += 1;
	    free(input.text);
      }
      free(label);
}

/*
 * Extend nodes.
 */
void compile_extend_signed(char*label, long wid, struct symb_s arg)
{
      assert(wid >= 0);

      vvp_fun_extend_signed*fun = new vvp_fun_extend_signed(wid);
      vvp_net_t*ptr = new vvp_net_t;
      ptr->fun = fun;

      define_functor_symbol(label, ptr);
      free(label);

      input_connect(ptr, 0, arg.text);
}

void compile_sample(char*label, struct symb_s arg)
{
      vvp_net_t*ptr = new vvp_net_t;
      ptr->fun = new vvp_fun_sample(ptr);

      define_functor_symbol(label, ptr);
      free(label);

      input_connect(ptr, 0, arg.text);
}

void compile_reactive(char*label, struct symb_s arg)
{
      vvp_net_t*ptr = new vvp_net_t;
      ptr->fun = new vvp_fun_sample(ptr, true);

      define_functor_symbol(label, ptr);
      free(label);

      input_connect(ptr, 0, arg.text);
}

static std::map<std::string, __vpiModPath*> modpaths_by_label;

__vpiModPath* compile_find_modpath(const char*label)
{
      auto cur = modpaths_by_label.find(label);
      return cur == modpaths_by_label.end() ? 0 : cur->second;
}

struct __vpiModPath* compile_modpath(char*label, unsigned width,
				     unsigned pulse_flags,
                                     struct symb_s drv, struct symb_s dest)
{
      vvp_net_t*net = new vvp_net_t;
	/* Bit 0: showcancelled; bit 1: pulsestyle_ondetect. */
      vvp_fun_modpath*obj = new vvp_fun_modpath(net, width, pulse_flags & 1,
						pulse_flags & 2);
      net->fun = obj;

      input_connect(net, 0, drv.text);

      define_functor_symbol(label, net);

      __vpiModPath*modpath = new __vpiModPath(vpip_peek_current_scope(), obj);
      vpip_attach_to_current_scope(modpath);

      compile_vpi_lookup(&modpath->path_term_out.expr, dest.text);

      modpaths_by_label[label] = modpath;
      free(label);

      return modpath;
}

class modpath_conn_resolv_s : public resolv_list_s {
    public:
      modpath_conn_resolv_s(char*label, __vpiModPath*path, vvp_net_t*stage,
			    unsigned base, unsigned width, int type, unsigned index)
      : resolv_list_s(label), path_(path), stage_(stage), base_(base),
	width_(width), type_(type), index_(index) { }

      bool resolve(bool last) override
      {
	    vpiHandle ref = vvp_lookup_handle(label());
	    unsigned net_base = 0;
	    vpiHandle obj = nullptr;
	    switch (type_) {
		case vpiContAssign:
		  if (ref && ref->get_type_code() == vpiContAssign) obj = ref;
		  break;
		case vpiPrimTerm:
		  if (auto*terms = vpip_primitive_terms(ref)) {
			if (index_ < terms->size()) {
			      vpiHandle term = (*terms)[index_];
			      if (term && term->vpi_get(vpiDirection) != vpiInput)
				    obj = term;
			}
		  }
		  break;
		case vpiPort:
		  obj = vpip_find_scope_port(dynamic_cast<__vpiScope*>(ref), index_);
		  break;
		case vpiNet:
		case vpiOutTerm:
		  if (auto*sig = dynamic_cast<__vpiSignal*>(ref)) {
			if (type_ == vpiOutTerm && sig->node != stage_) {
				/* The path's expression can name a storage
				   carrier, e.g. for an interface member. A
				   direct view of the stage is also valid. */
			      auto*dest = dynamic_cast<__vpiSignal*>(path_->path_term_out.expr);
			      if (!dest || dest->node != sig->node) break;
			}
			if (sig->get_type_code() == vpiNet && index_ < sig->width()
			    && width_ <= sig->width() - index_) {
			      obj = sig;
			      net_base = index_;
			}
		  }
		  break;
	    }
	    if (obj) {
		  path_->connections.push_back({obj, base_, width_, net_base,
						type_ == vpiOutTerm});
		  return true;
	    }
	    if (!last) return false;
	    yyerror(".modpath_conn references an invalid terminal or net");
	    compile_errors += 1;
	    return true;
      }

    private:
      __vpiModPath*path_;
      vvp_net_t*stage_;
      unsigned base_, width_;
      int type_;
      unsigned index_;
};

void compile_modpath_conn(char*stage, uint64_t base, uint64_t width,
			  uint64_t type, char*symbol, uint64_t index)
{
      __vpiModPath*path = compile_find_modpath(stage);
      uint64_t stage_width = path ? path->modpath->delay_input().size() : 0;
      if (!path || !width || base >= stage_width || width > stage_width - base
	  || index > UINT_MAX || (type == vpiContAssign && index != 0)
	  || (type == vpiOutTerm && index != base)
	  || (type != vpiContAssign && type != vpiPrimTerm && type != vpiPort
	      && type != vpiNet && type != vpiOutTerm)) {
	    yyerror("invalid .modpath_conn metadata");
	    compile_errors += 1;
	    free(symbol);
      } else {
	    resolv_submit(new modpath_conn_resolv_s(symbol, path,
			 lookup_functor_symbol(stage), base, width, type, index));
      }
      free(stage);
}

static vvp_fun_modpath_src*last_modpath_src_ = 0;

static struct __vpiModPathSrc*make_modpath_src(struct __vpiModPath*path,
					       char edge,
					       const struct symb_s&src,
					       struct numbv_s&vals,
					       bool ifnone,
					       const char*condition_text)
{
      vvp_fun_modpath*dst = path->modpath;

      vvp_time64_t use_delay[12];
      assert(vals.cnt == 12);
      for (unsigned idx = 0 ; idx < vals.cnt ;  idx += 1) {
	    use_delay[idx] = vals.nvec[idx];
      }

      numbv_clear(&vals);

      vvp_fun_modpath_src*obj = 0;

      int vpi_edge = vpiNoEdge;
      if (edge == 0) {
	    obj = new vvp_fun_modpath_src(use_delay);

      } else {
	    bool posedge, negedge;
	    switch (edge) {
		case '+':
		  vpi_edge = vpiPosedge;
		  posedge = true;
		  negedge = false;
		  break;
		case '-':
		  vpi_edge = vpiNegedge;
		  posedge = false;
		  negedge = true;
		  break;
		case '*':
		  vpi_edge = vpiAnyEdge;
		  posedge = true;
		  negedge = true;
		  break;
		default:
		  posedge = false;
		  negedge = false;
		  fprintf(stderr, "Unknown edge identifier %c(%d).\n", edge,
		          edge);
		  assert(0);
	    }
	    obj = new vvp_fun_modpath_edge(use_delay, posedge, negedge);
      }

      last_modpath_src_ = obj;
      vvp_net_t*net = new vvp_net_t;
      struct __vpiModPathSrc* srcobj = vpip_make_modpath_src(path, net) ;
      srcobj->ifnone = ifnone;
      if (condition_text) srcobj->condition_text = condition_text;
      path->srcs.push_back(srcobj);
      vpip_attach_to_current_scope(srcobj);
      net->fun = obj;

	/* Save the vpiEdge directory into the input path term. */
      srcobj->path_term_in.edge = vpi_edge;
      input_connect(net, 0, src.text);
      dst->add_modpath_src(obj, ifnone);

      return srcobj;
}

void compile_modpath_src(struct __vpiModPath*dst, char edge,
			 const struct symb_s&src,
			 struct numbv_s&vals,
			 const struct symb_s&condit_src,
			 const struct symb_s&path_term_in,
			 const char*condition_text)
{
      struct __vpiModPathSrc*obj =
	    make_modpath_src(dst, edge, src, vals, false, condition_text);
      dst->modpath->set_has_conditional_paths();
      input_connect(obj->net, 1, condit_src.text);
      compile_vpi_lookup(&obj->path_term_in.expr, path_term_in.text);
}

void compile_modpath_src(struct __vpiModPath*dst, char edge,
			 const struct symb_s&src,
			 struct numbv_s&vals,
			 const struct symb_s&condit_src,
			 const struct symb_s&path_term_in)
{
      compile_modpath_src(dst, edge, src, vals, condit_src,
			  path_term_in, 0);
}

void compile_modpath_src(struct __vpiModPath*dst, char edge,
			 const struct symb_s&src,
			 struct numbv_s&vals,
			 int condit_src,
			 const struct symb_s&path_term_in,
			 bool ifnone)
{
      assert(condit_src == 0);
      struct __vpiModPathSrc*obj =
	    make_modpath_src(dst, edge, src, vals, ifnone, 0);
      compile_vpi_lookup(&obj->path_term_in.expr, path_term_in.text);
}

void compile_modpath_src_pulse(struct __vpiModPath*, uint64_t reject,
			       uint64_t error)
{
      assert(last_modpath_src_);
      vvp_time64_t rej[12], err[12];
      for (unsigned idx = 0 ; idx < 12 ; idx += 1) {
	    rej[idx] = reject;
	    err[idx] = error;
      }
      last_modpath_src_->put_pulse_limits12(rej, err);
}

void compile_modpath_src_part(struct __vpiModPath*dst,
			      unsigned dbase, unsigned dwid,
			      unsigned sbase, unsigned swid)
{
      assert(last_modpath_src_);
      last_modpath_src_->set_dst_part(dbase, dwid);
      last_modpath_src_->set_src_part(sbase, swid);
      if (dwid)
	    dst->modpath->set_has_dst_parts();
}

/*
 * The .shift functor takes a data vector and an unsigned shift distance.
 * Bit 0 of the optional flags field checks the data for signed X/Z.
 * Bit 1 preserves .concat delivery for fixed in-range zero-fill shifts.
 */
void compile_shift(char*label, uint64_t wid, bool right, bool sign_fill,
		   uint64_t flags, unsigned argc, struct symb_s*argv)
{
      if (wid == 0 || wid > UINT_MAX || argc != 2
	  || (flags != 0 && flags != 1 && (flags != 3 || sign_fill))) {
	    fprintf(stderr, "invalid .shift width, flags, or input count: %s\n", label);
	    compile_errors += 1;
	    free(label);
	    for (unsigned idx = 0; idx < argc; ++idx)
		  free(argv[idx].text);
	    free(argv);
	    return;
      }

      bool signed_xz = flags & 1;
      bool coalesce = flags & 2;
      vvp_arith_*arith;
      if (right)
	    arith = new vvp_shiftr(wid, sign_fill, signed_xz, coalesce);
      else
	    arith = new vvp_shiftl(wid, signed_xz, coalesce);
      make_arith(arith, label, argc, argv);
}

struct trireg_feedback_resolv_s : public resolv_list_s {
      trireg_feedback_resolv_s(char*label, vvp_net_t*trireg)
      : resolv_list_s(label), trireg_(trireg) { }

      bool resolve(bool mes) override
      {
	    vvp_net_t*net = lookup_functor_symbol(label());
	    if (!net && !mes)
		  return false;

	    auto*port = net ? dynamic_cast<vvp_island_port*>(net->fun) : nullptr;
	    if (!port || !port->attach_charge_feedback(vvp_net_ptr_t(trireg_, 1))) {
		  fprintf(stderr, "vvp: invalid .trireg island feedback port: %s\n", label());
		  compile_errors += 1;
	    }
	    return true;
      }

    private:
      vvp_net_t*trireg_;
};

void compile_mixed_var(char*label, uint64_t width, uint64_t two_state,
                       char*mask, char*input)
{
      if (width == 0 || width > UINT_MAX || two_state > 1
	  || strlen(mask) != width || strspn(mask, "01") != width) {
	    yyerror("invalid .var/mixed width, state or driver mask");
	    compile_errors += 1;
	    free(input);
      } else {
	    vvp_vector2_t driven(vvp_vector2_t::FILL0, width);
	    for (unsigned bit = 0; bit < width; bit += 1)
		  driven.set_bit(bit, mask[width-1-bit] == '1');

	    vvp_net_t*net = new vvp_net_t;
	    net->fun = new vvp_fun_mixed_var(driven);
	    auto*fil = new vvp_wire_vec4(width, two_state ? BIT4_0 : BIT4_X);
	    if (two_state)
		  fil->set_two_state();
	    net->fil = fil;
	    define_functor_symbol(label, net);
	    input_connect(net, 1, input);
      }
      free(mask);
      free(label);
}

void compile_trireg(char*label, unsigned wid, unsigned charge, unsigned mode,
		    vvp_time64_t decay, vvp_time64_t rise, vvp_time64_t fall,
		    unsigned argc, struct symb_s*argv)
{
      unsigned need = 1 + ((mode & 2) ? 1 : 0) + ((mode & 4) ? 1 : 0);
      if (argc != need || wid == 0 || mode > 7 || (mode & 3) == 3
	  || (charge != 1 && charge != 2 && charge != 4)) {
	    fprintf(stderr, "invalid .trireg statement: %s\n", label);
	    compile_errors += 1;
	    free(label);
	    free(argv);
	    return;
      }

      vvp_net_t*net = new vvp_net_t;
      net->fun = new vvp_fun_trireg(net, wid, charge, (mode & 3) != 0, decay,
				    rise, fall, (mode & 4) != 0);
      define_functor_symbol(label, net);

      unsigned arg = 0;
      input_connect(net, 0, argv[arg++].text);
      if (mode & 2)
	    input_connect(net, 2, argv[arg++].text);
      if (mode & 4)
	    resolv_submit(new trireg_feedback_resolv_s(argv[arg++].text, net));

      free(label);
      free(argv);
}

void compile_resolver(char*label, char*type, unsigned argc, struct symb_s*argv)
{
      vvp_net_t*net = new vvp_net_t;

      resolv_core*core = 0;

      if (strcmp(type,"tri") == 0) {
	    core = new resolv_tri(argc, net, vvp_scalar_t(BIT4_Z, 0,0));

      } else if (strcmp(type,"tri0") == 0) {
	    core = new resolv_tri(argc, net, vvp_scalar_t(BIT4_0, 5,5));

      } else if (strcmp(type,"tri1") == 0) {
	    core = new resolv_tri(argc, net, vvp_scalar_t(BIT4_1, 5,5));

      } else if (strcmp(type,"triand") == 0) {
	    core = new resolv_triand(argc, net);

      } else if (strcmp(type,"trior") == 0) {
	    core = new resolv_trior(argc, net);

      } else {
	    fprintf(stderr, "invalid resolver type: %s\n", type);
	    compile_errors += 1;
            delete net;
      }

      if (core) {
	    net->fun = core;
	    define_functor_symbol(label, net);

            for (unsigned base = 0 ;  base < argc ;  base += 4) {
	          unsigned nports = argc - base;
                  if (nports > 4)
                        nports = 4;

                  if (base > 0) {
                        net = new vvp_net_t;
                        net->fun = new resolv_extend(core, base);
                  }
                  inputs_connect(net, nports, argv+base);
            }
      }
      free(type);
      free(label);
      free(argv);
}

void compile_udp_def(int sequ, char *label, char *name,
		     unsigned nin, unsigned init, char **table)
{
      if (sequ) {
	    vvp_bit4_t init4;
	    if (init == 0)
		  init4 = BIT4_0;
	    else if (init == 1)
		  init4 = BIT4_1;
	    else
		  init4 = BIT4_X;

	    vvp_udp_seq_s *u = new vvp_udp_seq_s(label, name, nin, init4);
	    u->set_table(table);
	    u->compile_table(table);
      } else {
	    vvp_udp_comb_s *u = new vvp_udp_comb_s(label, name, nin);
	    u->set_table(table);
	    u->compile_table(table);
      }
      free(label);
}

char **compile_udp_table(char **table, char *row)
{
  if (table)
    assert(strlen(*table)==strlen(row));

  char **tt;
  for (tt = table; tt && *tt; tt++) { }
  int n = (tt-table) + 2;

  table = static_cast<char**>(realloc(table, n*sizeof(char*)));
  table[n-2] = row;
  table[n-1] = 0x0;

  return table;
}

static bool validate_container_element_encoding_(const char*opcode,
					 const char*text)
{
      if (vvp_container_element_encoding_is_valid(text))
	    return true;

      fprintf(stderr,
	      "%s:%u: invalid container element encoding '%s' for %s\n",
	      yypath ? yypath : "<unknown>", yyline,
	      text ? text : "<null>", opcode);
      compile_errors += 1;
      return false;
}

static void validate_stream_container_encoding_(const char*opcode,
					 const char*text, bool as_queue)
{
      if (vvp_stream_container_encoding_is_valid(text, as_queue))
	    return;

      fprintf(stderr,
	      "%s:%u: invalid stream container encoding '%s' for %s\n",
	      yypath ? yypath : "<unknown>", yyline,
	      text ? text : "<null>", opcode);
      compile_errors += 1;
}


/*
 * The parser uses this function to compile and link an executable
 * opcode. I do this by looking up the opcode in the opcode_table. The
 * table gives the operand structure that is acceptable, so I can
 * process the operands here as well.
 */
void compile_code(char*label, char*mnem, comp_operands_t opa)
{
	/* First, I can give the label a value that is the current
	   codespace pointer. Don't need the text of the label after
	   this is done. */
      if (label)
	    compile_codelabel(label);

	/* Lookup the opcode in the opcode table. */
      struct opcode_table_s*op = static_cast<struct opcode_table_s*>
                                            (bsearch(mnem, opcode_table, opcode_count,
                                                     sizeof(struct opcode_table_s),
                                                     &opcode_compare));
      if (op == 0) {
	    yyerror("Invalid opcode");
	    compile_errors += 1;
	    return;
      }

      assert(op);

	/* The program has weak references (see vvp_object::weak_in_use). */
      if (op->opcode == &of_WEAK_ID)
	    vvp_object::weak_enable();

	/* Build up the code from the information about the opcode and
	   the information from the compiler. */
      vvp_code_t code = codespace_allocate();
      code->opcode = op->opcode;

      if (op->opcode == of_WAIT_ORDER || op->opcode == of_WAIT_ORDER_HANDLE) {
	    code->wait_order_data = new vvp_wait_order_opcode_data_s;
	    code->wait_order_data->observer = 0;
	    code->wait_order_data->branches.opcode = 0;
	    code->wait_order_data->branches.cptr = 0;
	    code->wait_order_data->branches.cptr2 = 0;
      }

      if (op->argc != (opa? opa->argc : 0)) {
	    yyerror("operand count");
	    compile_errors += 1;
	    return;
      }

	/* Pull the operands that the instruction expects from the
	   list that the parser supplied. */

      for (unsigned idx = 0 ;  idx < op->argc ;  idx += 1) {

	    switch (op->argt[idx]) {
		case OA_NONE:
		  break;

		case OA_ARR_PTR:
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  compile_array_lookup(code, opa->argv[idx].symb.text);
		  break;

		case OA_BIT1:
		  if (opa->argv[idx].ltype != L_NUMB) {
			yyerror("operand format");
			break;
		  }
		  if (opa->argv[idx].numb > UINT32_MAX) {
			yyerror("numeric operand out of range");
			compile_errors += 1;
			break;
		  }
		  if ((op->opcode == of_GLOBAL_PAST_STORE_REAL
		       || op->opcode == of_GLOBAL_PAST_STORE_STR
		       || op->opcode == of_GLOBAL_PAST_STORE_VEC4)
		      && opa->argv[idx].numb > 1) {
			yyerror("global past store requires a zero or one seed flag");
			compile_errors += 1;
			break;
		  }
		  code->bit_idx[0] = opa->argv[idx].numb;
		  break;

		case OA_BIT2:
		  if (opa->argv[idx].ltype != L_NUMB) {
			yyerror("operand format");
			break;
		  }
		  if (opa->argv[idx].numb > UINT32_MAX) {
			yyerror("numeric operand out of range");
			compile_errors += 1;
			break;
		  }
		  code->bit_idx[1] = opa->argv[idx].numb;
		  break;

		case OA_CODE_PTR:
		case OA_CODE_PTR2:
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  assert(opa->argv[idx].symb.idx == 0);
		  code_label_lookup(code, opa->argv[idx].symb.text,
				    op->argt[idx]==OA_CODE_PTR2);
		  break;

		case OA_FUNC_PTR:
		    /* The operand is a functor. Resolve the label to
		       a functor pointer, or postpone the resolution
		       if it is not defined yet. */
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  functor_ref_lookup(&code->net, opa->argv[idx].symb.text);
		  break;

		case OA_FUNC_PTR2:
		    /* The operand is a functor. Resolve the label to
		       a functor pointer, or postpone the resolution
		       if it is not defined yet. */
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  functor_ref_lookup(&code->net2, opa->argv[idx].symb.text);
		  break;

	case OA_WAIT_ORDER_NET:
	  if (opa->argv[idx].ltype != L_SYMB) {
		yyerror("operand format");
		break;
	  }
	  functor_ref_lookup(&code->wait_order_data->observer,
			     opa->argv[idx].symb.text);
	  break;

	case OA_WAIT_ORDER_CODE:
	case OA_WAIT_ORDER_CODE2:
	  if (opa->argv[idx].ltype != L_SYMB) {
		yyerror("operand format");
		break;
	  }
	  assert(opa->argv[idx].symb.idx == 0);
	  code_label_lookup(&code->wait_order_data->branches,
			    opa->argv[idx].symb.text,
			    op->argt[idx] == OA_WAIT_ORDER_CODE2);
	  break;

		case OA_NUMBER:
		  if (opa->argv[idx].ltype != L_NUMB) {
			yyerror("operand format");
			break;
		  }

		  code->number = opa->argv[idx].numb;
		  break;

		case OA_VPI_PTR:
		    /* The operand is a functor. Resolve the label to
		       a functor pointer, or postpone the resolution
		       if it is not defined yet. */
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  compile_vpi_lookup(&code->handle, opa->argv[idx].symb.text);
		  break;

		case OA_VPI_PTR2:
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("operand format");
			break;
		  }

		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&code->cptr2),
				     opa->argv[idx].symb.text);
		  break;

		case OA_STRING:
		  if (opa->argv[idx].ltype != L_STRING) {
			yyerror("operand format");
			break;
		  }

		  if (code->opcode == &of_PROP_INDEX_CHECK)
			code->property_index_data =
			      vvp_property_index_compile(opa->argv[idx].text);
		  else
			code->text = opa->argv[idx].text;
		  break;

		case OA_CONTAINER_STRING:
		  if (opa->argv[idx].ltype != L_STRING) {
			yyerror("container element encoding must be a string");
			compile_errors += 1;
			break;
		  }

		  code->text = opa->argv[idx].text;
		  validate_container_element_encoding_(mnem, code->text);
		  break;

		case OA_STREAM_DAR_STRING:
		case OA_STREAM_QUEUE_STRING:
		  if (opa->argv[idx].ltype != L_STRING) {
			yyerror("stream container encoding must be a string");
			compile_errors += 1;
			break;
		  }

		  code->text = opa->argv[idx].text;
		  validate_stream_container_encoding_(
			mnem, code->text, op->argt[idx] == OA_STREAM_QUEUE_STRING);
		  break;

	case OA_STREAM_STRUCT_STRING:
	      if (opa->argv[idx].ltype != L_STRING) {
		    yyerror("stream struct encoding must be a string");
		    compile_errors += 1;
		    break;
	      }

	      code->text = opa->argv[idx].text;
	      if (!vvp_stream_struct_encoding_is_valid(code->text)) {
		    fprintf(stderr,
			    "%s:%u: invalid stream struct encoding for %s\n",
			    yypath ? yypath : "<unknown>", yyline, mnem);
		    compile_errors += 1;
	      }
	      break;

		case OA_CONTAINER_DATA_STRING:
		  code->container_data = new vvp_container_opcode_data_s;
		  code->container_data->element_encoding = 0;
		  code->container_data->max_size = 0;
		  code->container_data->prototype = 0;
		  code->container_data->nested_spec = UINT32_MAX;
		  if (opa->argv[idx].ltype != L_STRING) {
			yyerror("container element encoding must be a string");
			compile_errors += 1;
			break;
		  }

		  code->container_data->element_encoding = opa->argv[idx].text;
		  if (validate_container_element_encoding_(
			mnem, code->container_data->element_encoding)
		      && strstr(mnem, "/proto")
		      && strcmp(code->container_data->element_encoding, "o") != 0) {
			fprintf(stderr,
			      "%s:%u: %s /proto requires object element "
			      "encoding 'o', got '%s'\n",
			      yypath ? yypath : "<unknown>", yyline, mnem,
			      code->container_data->element_encoding);
			compile_errors += 1;
		  }
		  break;

	case OA_CONTAINER_DATA_MAX:
		  if (opa->argv[idx].ltype != L_NUMB) {
			yyerror("container maximum must be numeric");
			compile_errors += 1;
			break;
		  }
		  assert(code->container_data);
		  code->container_data->max_size = opa->argv[idx].numb;
		  break;

		case OA_CONTAINER_DATA_NESTED:
		  if (opa->argv[idx].ltype != L_NUMB
		      || (opa->argv[idx].numb > 17
			  && opa->argv[idx].numb != UINT32_MAX)) {
			yyerror("nested container spec must be in the supported range");
			compile_errors += 1;
			break;
		  }
		  assert(code->container_data);
		  code->container_data->nested_spec =
			(uint32_t)opa->argv[idx].numb;
		  break;

		case OA_CONTAINER_DATA_PROTO:
		  if (opa->argv[idx].ltype != L_SYMB) {
			yyerror("container prototype must be a symbol");
			compile_errors += 1;
			break;
		  }
		  assert(code->container_data);
		  compile_container_prototype_lookup(code->container_data,
			opa->argv[idx].symb.text, mnem);
		  break;
	    }
      }

      if (op->opcode == of_DEFER_REGISTER)
            deferred_assertion_registrations.push_back(code);
      if (op->opcode == of_ASSERT_REGISTER)
	    immediate_assertion_registrations.push_back(code);

      if (op->opcode == of_EVENT_EXPR_LOAD_VEC4 && code->bit_idx[0] == 0) {
            yyerror("%event/expr/load/v width must be nonzero");
            compile_errors += 1;
      }

      free(opa);

      free(mnem);
}

void compile_codelabel(char*label)
{
      symbol_value_t val;
      vvp_code_t ptr = codespace_next();

      val.ptr = ptr;
      sym_set_value(sym_codespace, label, val);

      symbol_value_t scope_val;
      scope_val.ptr = vpip_peek_current_scope();
      sym_set_value(sym_code_scope, label, scope_val);

      runtime_code_scope_entry_s entry;
      entry.code = ptr;
      entry.scope = reinterpret_cast<__vpiScope*>(scope_val.ptr);
      runtime_code_scope_map[label] = entry;

      free(label);
}

void compile_file_line(char*label, long file_idx, long lineno,
                       char*description)
{
      if (label) compile_codelabel(label);

	/* Create an instruction in the code space. */
      vvp_code_t code = codespace_allocate();
      code->opcode = &of_FILE_LINE;

	/* Create a vpiHandle that contains the information. */
      code->handle = vpip_build_file_line(description, file_idx, lineno);
      assert(code->handle);

	/* Done with the lexor-allocated name string. */
      delete[] description;
}

void compile_vpi_call(char*label, char*name,
                      bool func_as_task_err, bool func_as_task_warn,
                      long file_idx, long lineno,
                      unsigned argc, vpiHandle*argv,
		      unsigned vec4_stack, unsigned real_stack,
		      unsigned string_stack, unsigned object_stack,
		      unsigned defer_observed, const char*display_roles)
{
	/* IEEE 1800-2017/2023 21.2.1: validate the optional display roles
	 * before the call reaches compiletf. */
      if (display_roles && display_roles[0]) {
	    size_t len = strlen(display_roles);
	    if (len != argc) {
		  yyerror("display role count does not match the argument count");
		  compile_errors += 1;
		  display_roles = 0;
	    } else {
		  for (size_t idx = 0; idx < len; idx += 1) {
			if (!strchr("fsv", display_roles[idx])) {
			      yyerror("invalid display argument role");
			      compile_errors += 1;
			      display_roles = 0;
			      break;
			}
		  }
	    }
      }
      if (label)
	    compile_codelabel(label);

	/* Create an instruction in the code space. */
      vvp_code_t code = codespace_allocate();
      code->opcode = &of_VPI_CALL;

	/* Create a vpiHandle that bundles the call information, and
	   store that handle in the instruction. */
      code->handle = vpip_build_vpi_call(name, 0, 0,
					 0, func_as_task_err, func_as_task_warn,
                                         argc, argv, vec4_stack, real_stack,
                                         string_stack, object_stack,
					 file_idx, lineno, display_roles);
      code->bit_idx[0] = defer_observed;
      if (code->handle == 0)
	    compile_errors += 1;

	/* Done with the lexor-allocated name string. */
      delete[] name;
}

void compile_vpi_func_call(char*label, char*name,
			   int val_type, unsigned val_wid,
			   long file_idx, long lineno,
			   unsigned argc, vpiHandle*argv,
			   unsigned vec4_stack,
			   unsigned real_stack,
			   unsigned string_stack,
			   unsigned object_stack)
{
      char*sym_label = label ? strdup(label) : 0;
      if (label)
	    compile_codelabel(label);

	/* Create an instruction in the code space. */
      vvp_code_t code = codespace_allocate();
      code->opcode = &of_VPI_CALL;

	/* Create a vpiHandle that bundles the call information, and
	   store that handle in the instruction. */
      code->handle = vpip_build_vpi_call(name, val_type, val_wid,
					 0, true, false,
                                         argc, argv, vec4_stack, real_stack,
                                         string_stack, object_stack,
					 file_idx, lineno);
      if (code->handle == 0)
	    compile_errors += 1;
      else if (sym_label)
	    compile_vpi_symbol(sym_label, code->handle);
      free(sym_label);

	/* Done with the lexor-allocated name string. */
      delete[] name;
}

/* A metadata evaluation reference to an existing system-function call
   instruction. The label must resolve to a real system-function call
   with the same argument stack layout and return kind, so metadata
   never registers a second call site for one source occurrence. */
void compile_vpi_func_ref(char*label, char kind,
			  unsigned vec4_stack, unsigned real_stack,
			  unsigned string_stack, unsigned object_stack)
{
      symbol_value_t val = sym_get_value(sym_vpi, label);
      vpiHandle handle = static_cast<vpiHandle>(val.ptr);
      if (!vpip_vpi_func_ref_valid(handle, kind, vec4_stack, real_stack,
				   string_stack, object_stack)) {
	    fprintf(stderr, "%s:%u: vvp: invalid system function reference %s\n",
		    yypath, yyline, label);
	    compile_errors += 1;
	    free(label);
	    return;
      }

      vvp_code_t code = codespace_allocate();
      code->opcode = &of_VPI_CALL;
      code->handle = handle;
      free(label);
}

/*
 * When the parser finds a thread statement, I create a new thread
 * with the start address referenced by the program symbol passed to
 * me.
 */
void compile_thread(char*start_sym, char*flag, char*flag2, char*flag3)
{
      bool push_flag = false;
      bool proc_cont_flag = flag && (strcmp(flag,"$proc_continuous") == 0);
      bool function_background_ok = false;
      bool source_static_process = false;
      bool decl_initializer = false;

      if (!vthread_init_design_root_seed()) {
	    free(start_sym);
	    free(flag);
	    free(flag2);
	    free(flag3);
	    return;
      }

      symbol_value_t tmp = sym_get_value(sym_codespace, start_sym);
      vvp_code_t pc = reinterpret_cast<vvp_code_t>(tmp.ptr);
      if (pc == 0) {
	    yyerror("unresolved address");
	    free(start_sym);
	    free(flag);
	    free(flag2);
	    free(flag3);
	    return;
      }

      if (proc_cont_flag || (flag && (strcmp(flag,"$push") == 0)))
	    push_flag = true;
	const char*flags[4] = { flag, flag2, flag3, 0 };
      for (unsigned idx = 0 ; flags[idx] ; idx += 1) {
	    if (strcmp(flags[idx],"$function_background_ok") == 0)
		  function_background_ok = true;
	    if (strcmp(flags[idx],"$source_static_process") == 0)
		  source_static_process = true;
    if (strcmp(flags[idx],"$decl_initializer") == 0)
		  decl_initializer = true;
      }

      // The generated reevaluator is call-free and has no process RNG.
      // Declaration initializers borrow the owning instance RNG without
      // consuming a seed when their wrapper thread starts.
      vthread_t thr = decl_initializer
	    ? vthread_new_decl_initializer(pc, vpip_peek_current_scope())
	    : source_static_process
	    ? vthread_new_source_process(pc, vpip_peek_current_scope())
	    : vthread_new(pc, vpip_peek_current_scope(), !proc_cont_flag);
	if (function_background_ok)
	      vthread_mark_function_background_ok(thr);
	/* These synthesized processes belong to the design-region
	   pipeline even when their declaration scope is a program. */
      if (proc_cont_flag || (flag && (strcmp(flag,"$clocking") == 0)))
	    vthread_mark_active(thr);

      if (flag && (strcmp(flag,"$init") == 0))
	    schedule_init_vthread(thr);
      else if (flag && (strcmp(flag,"$sva_finish") == 0))
	    schedule_sva_finish_vthread(thr);
      else if (flag && (strcmp(flag,"$final") == 0))
	    schedule_final_vthread(thr);
      else if (flag && (strcmp(flag,"$prog") == 0)) {
	      /* M6B: a program INITIAL procedure — schedule normally and
	         register it for program-completion tracking (24.7). */
	    schedule_vthread(thr, 0, false);
	    vthread_mark_program_init(thr);
      } else
	    schedule_vthread(thr, 0, push_flag);

      free(start_sym);
      free(flag);
      free(flag2);
      free(flag3);
}

void compile_param_logic(char*label, const char*name, char*value, bool signed_flag,
                         bool local_flag,
                         long file_idx, long lineno)
{
      vvp_vector4_t value4 = c4string_to_vector4(value);
      vpiHandle obj = vpip_make_binary_param(name, value4, signed_flag,
                                             local_flag, file_idx, lineno);
      compile_vpi_symbol(label, obj);
      vpip_attach_to_current_scope(obj);

      free(label);
      free(value);
}

void compile_param_string(char*label, const char*name, char*value,
                          bool local_flag,
                          long file_idx, long lineno)
{
	// name and value become owned by vpip_make_string_param
      vpiHandle obj = vpip_make_string_param(name, value, local_flag, file_idx, lineno);
      compile_vpi_symbol(label, obj);
      vpip_attach_to_current_scope(obj);

      free(label);
}

void compile_param_real(char*label, const char*name, char*value,
                        bool local_flag,
                        long file_idx, long lineno)
{
      double dvalue = crstring_to_double(value);
      vpiHandle obj = vpip_make_real_param(name, dvalue, local_flag, file_idx, lineno);
      compile_vpi_symbol(label, obj);
      vpip_attach_to_current_scope(obj);

      free(label);
      free(value);
}

static void compile_param_assign(char*label, vpiHandle rhs)
{
      symbol_value_t value = sym_get_value(sym_vpi, label);
      vpiHandle lhs = static_cast<vpiHandle>(value.ptr);
      if (!lhs || lhs->get_type_code() != vpiParameter) {
	    yyerror(".param/assign references an unknown parameter");
	    compile_errors += 1;
	    delete rhs;
	    free(label);
	    return;
      }

      vpiHandle assign = vpip_make_param_assign(vpip_peek_current_scope(),
							 lhs, rhs);
      if (!assign) {
	    yyerror("invalid .param/assign metadata");
	    compile_errors += 1;
	    delete rhs;
	    free(label);
	    return;
      }
      vpip_attach_to_current_scope(assign);
      free(label);
}

void compile_param_assign_logic(char*label, char*value, bool signed_flag)
{
      vvp_vector4_t value4 = c4string_to_vector4(value);
      vpiHandle rhs = vpip_make_binary_const(value4, signed_flag);
      compile_param_assign(label, rhs);
      free(value);
}

void compile_param_assign_string(char*label, char*value)
{
      vpiHandle rhs = vpip_make_string_const(value);
      compile_param_assign(label, rhs);
}

void compile_param_assign_real(char*label, char*value)
{
      vpiHandle rhs = vpip_make_real_const(crstring_to_double(value));
      compile_param_assign(label, rhs);
      free(value);
}

static bool valid_attribute_string(const char*text)
{
      for (; *text; ++text) {
	    if (*text != '\\')
		  continue;
	    if (text[1] < '0' || text[1] > '3'
		|| text[2] < '0' || text[2] > '7'
		|| text[3] < '0' || text[3] > '7')
		  return false;
	    text += 3;
      }
      return true;
}

static bool valid_attribute_real(const char*text)
{
      if (!crstring_test(text) || text[3] != 'm')
	    return false;
      const char*hex = "0123456789abcdef";
      size_t mantissa = strspn(text + 4, hex);
      if (mantissa == 0 || mantissa > 16 || text[4 + mantissa] != 'g')
	    return false;
      const char*exponent = text + 5 + mantissa;
      size_t digits = strspn(exponent, hex);
      return digits > 0 && digits <= 4 && exponent[digits] == '>'
	    && strtoul(exponent, nullptr, 16) <= 0x7fff;
}

static bool decode_decl_attribute(char*kind, bool is_signed, char*&value,
				  vpiHandle&constant, int&natural_format)
{
      constant = nullptr;
      natural_format = vpiObjTypeVal;
      if (!kind && valid_attribute_string(value)) {
	    constant = vpip_make_string_const(value);
	    value = nullptr; // The string constant owns the lexer allocation.
      } else if (kind && strcmp(kind, "real") == 0) {
	    if (!is_signed && valid_attribute_real(value))
		  constant = vpip_make_real_const(crstring_to_double(value));
      } else if (kind && c4string_test(value)) {
	    size_t width = strlen(value) - 4;
	    if (strcmp(kind, "vector") == 0 && width > 0 && width <= INT_MAX)
		  natural_format = vpiVectorVal;
	    else if (strcmp(kind, "scalar") == 0 && width == 1)
		  natural_format = vpiScalarVal;
	    else if (strcmp(kind, "integer") == 0 && width > 0 && width <= 32)
		  natural_format = vpiIntVal;
	    else if (strcmp(kind, "time") == 0 && width == 64)
		  natural_format = vpiTimeVal;

	    if (natural_format != vpiObjTypeVal)
		  constant = vpip_make_binary_const(c4string_to_vector4(value),
						    is_signed);
      }
      return constant != nullptr;
}

void compile_decl_attribute(char*label, char*name, uint64_t file_idx,
			    uint64_t line, char*kind, bool is_signed,
			    char*value)
{
      vpiHandle owner = vvp_lookup_handle(label);
      auto*array = dynamic_cast<__vpiArray*>(owner);
      bool variable = owner && ((owner->backing_net() && owner->get_type_code() != vpiNet)
			       || (array && !array->nets));
      int natural_format = vpiObjTypeVal;
      vpiHandle constant = nullptr;
      if (variable && *name && file_idx <= UINT_MAX && line <= INT_MAX)
	    decode_decl_attribute(kind, is_signed, value, constant, natural_format);

      if (constant) {
	    if (file_idx + 1 > decl_attribute_file_count)
		  decl_attribute_file_count = file_idx + 1;
	    vpip_register_decl_attribute(owner, name, file_idx, line, constant,
					 natural_format, true);
      } else {
	    yyerror("invalid .attribute metadata");
	    compile_errors += 1;
      }

      free(label);
      delete[] name;
      if (kind)
	    free(value);
      else
	    delete[] value;
      free(kind);
}

/* Definition-site attribute of a module (IEEE 1800-2017 37.81, 2023 37.83).
   The origin flag is 1 for a definition and 0 for an instance; part 2 of
   #3069 populates instance records. */
void compile_vpi_attribute(char*label, char*name, uint64_t file_idx,
			   uint64_t line, uint64_t origin, char*kind,
			   bool is_signed, char*value)
{
      vpiHandle owner = vvp_lookup_handle(label);
      int natural_format = vpiObjTypeVal;
      vpiHandle constant = nullptr;
      bool module = owner && owner->get_type_code() == vpiModule;
      if (module && origin <= 1 && *name && file_idx <= UINT_MAX && line <= INT_MAX)
	    decode_decl_attribute(kind, is_signed, value, constant, natural_format);

      if (constant) {
	    if (file_idx + 1 > decl_attribute_file_count)
		  decl_attribute_file_count = file_idx + 1;
	    vpip_register_decl_attribute(owner, name, file_idx, line, constant,
					 natural_format, origin != 0);
      } else {
	    yyerror("invalid .vpi_attribute metadata");
	    compile_errors += 1;
      }

      free(label);
      delete[] name;
      if (kind)
	    free(value);
      else
	    delete[] value;
      free(kind);
}

void compile_island(char*label, char*type)
{
      if (strcmp(type,"tran") == 0)
	    compile_island_tran(label);
      else
	    assert(0);

      free(type);
}

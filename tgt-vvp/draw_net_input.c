/*
 * Copyright (c) 2001-2025 Stephen Williams (steve@icarus.com)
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

# include  "vvp_priv.h"
# include  <stdlib.h>
# include  <stdint.h>
# include  <math.h>
# include  <string.h>
# include  <inttypes.h>
# include  <limits.h>
# include  <assert.h>
# include  "ivl_alloc.h"

static ivl_signal_type_t signal_type_of_nexus(ivl_nexus_t nex)
{
      unsigned idx;
      ivl_signal_type_t out = IVL_SIT_TRI;

      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_signal_type_t stype;
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig == 0)
		  continue;

	    stype = ivl_signal_type(sig);
	    if (stype == IVL_SIT_REG)
		  continue;
	    if (stype == IVL_SIT_TRI)
		  continue;
	    if (stype == IVL_SIT_NONE)
		  continue;
	    if (stype == IVL_SIT_UWIRE) return IVL_SIT_UWIRE;
	    out = stype;
      }

      return out;
}

static ivl_variable_type_t signal_data_type_of_nexus(ivl_nexus_t nex)
{
      unsigned idx;
      ivl_variable_type_t out = IVL_VT_NO_TYPE;

      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_variable_type_t vtype;
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig == 0) continue;

	    vtype = ivl_signal_data_type(sig);
	    if (out == IVL_VT_NO_TYPE && vtype == IVL_VT_BOOL) {
		  out = vtype;
		  continue;
	    }
	    if (out != IVL_VT_LOGIC && vtype == IVL_VT_LOGIC) {
		  out = vtype;
		  continue;
	    }
	    if (vtype == IVL_VT_REAL) {
		  out = vtype;
		  break;
	    }
      }

      return out;
}

/* Return the canonical user-defined nettype resolver attached to this
 * connected net. Signals introduced by plain hierarchy edges need not carry
 * the metadata, but every resolver-bearing signal that does must agree. */
static ivl_scope_t resolution_function_of_nexus(ivl_nexus_t nex)
{
      ivl_scope_t resolver = 0;
      unsigned idx;

      for (idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (!sig)
		  continue;

	    ivl_scope_t candidate = ivl_signal_resolution_function(sig);
	    if (!candidate)
		  continue;
	    if (!resolver) {
		  resolver = candidate;
		  continue;
	    }
	    if (resolver != candidate) {
		  fprintf(stderr, "%s:%u: vvp.tgt error: connected net has "
			  "conflicting user-defined nettype resolution functions.\n",
			  ivl_signal_file(sig), ivl_signal_lineno(sig));
		  vvp_errors += 1;
	    }
      }

      return resolver;
}

static int unresolved_user_nettype_of_nexus(ivl_nexus_t nex)
{
      unsigned idx;
      for (idx = 0 ; idx < ivl_nexus_ptrs(nex) ; idx += 1) {
	    ivl_nexus_ptr_t nptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(nptr);
	    if (sig && ivl_signal_attr(sig, "_ivl_udnt_unresolved"))
		  return 1;
      }
      return 0;
}

/* Island flag 0 is used for emission. Flag 1 keeps non-built-in
 * resolution on the original EVCD sampling path. */
int evcd_island_sources(ivl_island_t island)
{
      ivl_design_t design = vvp_get_saved_design();
      const char*flag = ivl_design_flag(design, "DUMPPORTS");
      if (!flag || !*flag || (island && ivl_island_flag_test(island, 1)))
	    return 0;
      /* An SDF interconnect annotation can replace an instantaneous link. */
      flag = ivl_design_flag(design, "SDF_INOUT");
      return !flag || !*flag;
}

static int evcd_builtin_nexus(ivl_nexus_t nex)
{
      for (unsigned idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ivl_nexus_ptr(nex, idx));
	    if (sig && (ivl_signal_resolution_function(sig)
			|| ivl_signal_attr(sig, "_ivl_udnt_unresolved")
			|| ivl_signal_data_type(sig) == IVL_VT_REAL))
		  return 0;
      }
      return 1;
}

void classify_evcd_islands(ivl_scope_t scope)
{
      for (unsigned idx = 0; idx < ivl_scope_switches(scope); idx += 1) {
	    ivl_switch_t sw = ivl_scope_switch(scope, idx);
	    ivl_island_t island = ivl_switch_island(sw);
	    if (ivl_island_flag_test(island, 1)) continue;
	    if (!evcd_builtin_nexus(ivl_switch_a(sw))
		|| !evcd_builtin_nexus(ivl_switch_b(sw)))
		  ivl_island_flag_set(island, 1, 1);
      }
      for (size_t idx = 0; idx < ivl_scope_childs(scope); idx += 1)
	    classify_evcd_islands(ivl_scope_child(scope, idx));
}

static char* draw_C4_to_string(ivl_net_const_t cptr)
{
      const char*bits = ivl_const_bits(cptr);
      unsigned idx;

      size_t result_len = 5 + ivl_const_width(cptr);
      char*result = malloc(result_len);
      char*dp = result;
      strcpy(dp, "C4<");
      dp += strlen(dp);

      for (idx = 0 ;  idx < ivl_const_width(cptr) ;  idx += 1) {
	    char bitchar = bits[ivl_const_width(cptr)-idx-1];
	    *dp++ = bitchar;
	    assert(dp >= result);
	    assert((unsigned)(dp - result) < result_len);
      }

      strcpy(dp, ">");
      return result;
}

static char* draw_C8_to_string(ivl_net_const_t cptr,
			       ivl_drive_t dr0, ivl_drive_t dr1)
{
      size_t nresult = 5 + 3*ivl_const_width(cptr);
      char*result = malloc(nresult);
      const char*bits = ivl_const_bits(cptr);
      unsigned idx;

      char dr0c = "01234567"[dr0];
      char dr1c = "01234567"[dr1];
      char*dp = result;

      strcpy(dp, "C8<");
      dp += strlen(dp);

      for (idx = 0 ;  idx < ivl_const_width(cptr) ;  idx += 1) {
	    switch (bits[ivl_const_width(cptr)-idx-1]) {
		case '0':
		  *dp++ = dr0c;
		  *dp++ = dr0c;
		  *dp++ = '0';
		  break;
		case '1':
		  *dp++ = dr1c;
		  *dp++ = dr1c;
		  *dp++ = '1';
		  break;
		case 'x':
		case 'X':
		  *dp++ = dr0c;
		  *dp++ = dr1c;
		  *dp++ = 'x';
		  break;
		case 'z':
		case 'Z':
		  *dp++ = '0';
		  *dp++ = '0';
		  *dp++ = 'z';
		  break;
		default:
		  assert(0);
		  break;
	    }
	    assert(dp >= result);
	    assert((unsigned)(dp - result) < nresult);
      }

      strcpy(dp, ">");
      return result;
}

static struct vvp_nexus_data*new_nexus_data(void)
{
      struct vvp_nexus_data*data = calloc(1, sizeof(struct vvp_nexus_data));
      return data;
}

/*
 * Union resolver records (IEEE 1800 4.9.5). When user-defined nettype
 * nets join through tran switches, the nets joined by the enabled
 * switches resolve as if they were a single net, so the user resolver
 * must see the union of the original drivers of the endpoint nets of
 * each electrically connected component. The endpoints register here
 * while their net inputs are drawn; draw_island_union_resolvers()
 * groups them into components over the island's switch terminals and
 * emits one union record per component after all drawing is done, so
 * that every driver and port label it references is defined.
 */
struct union_port_data {
      ivl_nexus_t nex;
      char*port;
      char**labels;
      unsigned count, alloc;
};

struct union_island_data {
      ivl_island_t island;
      ivl_scope_t resolver;
      ivl_signal_t formal_sig;
      ivl_signal_t return_sig;
      struct union_port_data*ports;
      unsigned port_count, port_alloc;
};

/* The switch terminals of each island, so the union endpoints can be
   grouped into the electrically connected components of the island. */
struct island_switch_edge {
      ivl_island_t island;
      ivl_nexus_t a, b;
};

static struct union_island_data*union_islands;
static unsigned union_island_count, union_island_alloc;
static struct island_switch_edge*island_edges;
static unsigned island_edge_count, island_edge_alloc;

void note_island_switch_edge(ivl_island_t island, ivl_nexus_t nex_a,
			     ivl_nexus_t nex_b)
{
      if (island_edge_count >= island_edge_alloc) {
	    island_edge_alloc = island_edge_alloc ? 2*island_edge_alloc : 16;
	    island_edges = realloc(island_edges,
				   island_edge_alloc*sizeof(*island_edges));
	    assert(island_edges);
      }
      island_edges[island_edge_count].island = island;
      island_edges[island_edge_count].a = nex_a;
      island_edges[island_edge_count].b = nex_b;
      island_edge_count += 1;
}

static void union_port_add_driver(struct union_port_data*pdat,
				  const char*label)
{
      unsigned idx;
      for (idx = 0 ; idx < pdat->count ; idx += 1)
	    if (strcmp(pdat->labels[idx], label) == 0)
		  return;
      if (pdat->count >= pdat->alloc) {
	    pdat->alloc = pdat->alloc ? 2*pdat->alloc : 8;
	    pdat->labels = realloc(pdat->labels, pdat->alloc*sizeof(*pdat->labels));
	    assert(pdat->labels);
      }
      pdat->labels[pdat->count] = strdup(label);
      pdat->count += 1;
}

static void note_union_endpoint(ivl_island_t island, ivl_scope_t resolver,
				ivl_signal_t formal_sig, ivl_signal_t return_sig,
				ivl_nexus_t nex, const char*port,
				char**driver_labels, unsigned ndrivers)
{
      struct union_island_data*data = 0;
      struct union_port_data*pdat;
      unsigned idx;

      for (idx = 0 ; idx < union_island_count ; idx += 1)
	    if (union_islands[idx].island == island) {
		  data = &union_islands[idx];
		  break;
	    }
      if (data == 0) {
	    if (union_island_count >= union_island_alloc) {
		  union_island_alloc = union_island_alloc ? 2*union_island_alloc : 8;
		  union_islands = realloc(union_islands,
					   union_island_alloc*sizeof(*union_islands));
		  assert(union_islands);
	    }
	    data = &union_islands[union_island_count];
	    data->island = island;
	    data->resolver = resolver;
	    data->formal_sig = formal_sig;
	    data->return_sig = return_sig;
	    data->ports = 0;
	    data->port_count = data->port_alloc = 0;
	    union_island_count += 1;
      }
      if (data->port_count >= data->port_alloc) {
	    data->port_alloc = data->port_alloc ? 2*data->port_alloc : 4;
	    data->ports = realloc(data->ports, data->port_alloc*sizeof(*data->ports));
	    assert(data->ports);
      }
      pdat = &data->ports[data->port_count];
      pdat->nex = nex;
      pdat->port = strdup(port);
      pdat->labels = 0;
      pdat->count = pdat->alloc = 0;
      data->port_count += 1;
      for (idx = 0 ; idx < ndrivers ; idx += 1)
	    union_port_add_driver(pdat, driver_labels[idx]);
}

static unsigned union_find_root(unsigned*root, unsigned idx)
{
      while (root[idx] != idx) {
	    root[idx] = root[root[idx]];
	    idx = root[idx];
      }
      return idx;
}

static void union_add_label(char***labels, unsigned*count, unsigned*alloc,
			    const char*label)
{
      unsigned idx;
      for (idx = 0 ; idx < *count ; idx += 1)
	    if (strcmp((*labels)[idx], label) == 0)
		  return;
      if (*count >= *alloc) {
	    *alloc = *alloc ? 2**alloc : 8;
	    *labels = realloc(*labels, *alloc*sizeof(**labels));
	    assert(*labels);
      }
      (*labels)[*count] = strdup(label);
      *count += 1;
}

void draw_island_union_resolvers(void)
{
      unsigned idx;
      for (idx = 0 ; idx < union_island_count ; idx += 1) {
	    struct union_island_data*data = &union_islands[idx];
	    const char*resolver_type;
	    unsigned jdx, kdx;

	      /* Real resolvers have no vector8 union encoding; the per-net
	       * resolver records keep their ordinary behavior. */
	    switch (ivl_signal_data_type(data->return_sig)) {
		case IVL_VT_LOGIC:
		  resolver_type = "/vec4";
		  break;
		case IVL_VT_BOOL:
		  resolver_type = "/vec2";
		  break;
		default:
		  continue;
	    }

	    /* IEEE 1800 4.9.5 treats the user nets joined by an enabled
	     * switch as one net, but switches of one island that are not
	     * connected to each other stay electrically separate. Group the
	     * island's union endpoints into connected components over the
	     * island's switch terminals, and emit one union resolver record
	     * per component with the union of that component's original
	     * drivers and endpoints. */
	    unsigned*root = malloc(data->port_count*sizeof(*root));
	    assert(root);
	    for (jdx = 0 ; jdx < data->port_count ; jdx += 1)
		  root[jdx] = jdx;
	    for (kdx = 0 ; kdx < island_edge_count ; kdx += 1) {
		  int ia = -1, ib = -1;
		  unsigned ra, rb;
		  if (island_edges[kdx].island != data->island)
			continue;
		  for (jdx = 0 ; jdx < data->port_count ; jdx += 1) {
			if (data->ports[jdx].nex == island_edges[kdx].a)
			      ia = jdx;
			if (data->ports[jdx].nex == island_edges[kdx].b)
			      ib = jdx;
		  }
		  if (ia < 0 || ib < 0 || ia == ib)
			continue;
		  ra = union_find_root(root, ia);
		  rb = union_find_root(root, ib);
		  if (ra != rb)
			root[ra] = rb;
	    }

	    for (jdx = 0 ; jdx < data->port_count ; jdx += 1) {
		  char**labels = 0;
		  unsigned count = 0, alloc = 0;
		  if (union_find_root(root, jdx) != jdx)
			continue;
		  for (kdx = 0 ; kdx < data->port_count ; kdx += 1) {
			unsigned mdx;
			if (union_find_root(root, kdx) != jdx)
			      continue;
			for (mdx = 0 ; mdx < data->ports[kdx].count ; mdx += 1)
			      union_add_label(&labels, &count, &alloc,
					      data->ports[kdx].labels[mdx]);
		  }
		  fprintf(vvp_out, "RSU_%p_%u .ufunc/resolv%s TD_%s, %u",
			  data->island, jdx, resolver_type,
			  vvp_mangle_id(ivl_scope_name(data->resolver)),
			  ivl_signal_width(data->return_sig));
		  for (kdx = 0 ; kdx < count ; kdx += 1)
			fprintf(vvp_out, ", %s", labels[kdx]);
		      /* The empty driver list uses the same activation
		       * sentinel as the per-net resolver records. */
		  if (count == 0)
			fprintf(vvp_out, ", E_0x0");
		      /* The trailing island label and island port labels bind
		       * this resolver to the component's endpoints at link
		       * time. */
		  fprintf(vvp_out, " (v%p_0) S_%p, I%p",
			  data->formal_sig, data->resolver, data->island);
		  for (kdx = 0 ; kdx < data->port_count ; kdx += 1)
			if (union_find_root(root, kdx) == jdx)
			      fprintf(vvp_out, ", %s", data->ports[kdx].port);
		  fprintf(vvp_out, ";\n");
		  for (kdx = 0 ; kdx < count ; kdx += 1)
			free(labels[kdx]);
		  free(labels);
	    }
	    free(root);
      }
}

static int nexus_drive_is_strength_aware(ivl_nexus_ptr_t nptr)
{
      ivl_net_logic_t logic;
      ivl_lpm_t lpm = ivl_nexus_ptr_lpm(nptr);

      /* Part-select devices pass through the strength of their input. */
      if (lpm && ivl_lpm_type(lpm) == IVL_LPM_PART_PV)
	    return 1;
      if (lpm && ivl_lpm_type(lpm) == IVL_LPM_PART_VP)
            return 1;
	/* A concatenation of strength-aware drivers keeps their strengths. */
      if (lpm && ivl_lpm_type(lpm) == IVL_LPM_CONCATZ)
	    return 1;

      if (ivl_nexus_ptr_drive0(nptr) != IVL_DR_STRONG)
	    return 1;
      if (ivl_nexus_ptr_drive1(nptr) != IVL_DR_STRONG)
	    return 1;

      logic = ivl_nexus_ptr_log(nptr);
      if (logic != 0) {
	      /* These logic gates are able to generate unusual
	         strength values and so their outputs are considered
	         strength aware. */
	    if (ivl_logic_type(logic) == IVL_LO_BUFIF0)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_BUFIF1)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_NOTIF0)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_NOTIF1)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_PMOS)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_NMOS)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_RPMOS)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_RNMOS)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_RCMOS)
		  return 1;
	    if (ivl_logic_type(logic) == IVL_LO_CMOS)
		  return 1;
      }

      return 0;
}

/*
 * Given a nexus, look for a signal that has module delay
 * paths. Return that signal. (There should be no more than 1.) If we
 * don't find any, then return nil.
 */
static ivl_signal_t find_modpath(ivl_nexus_t nex)
{
      unsigned idx;
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex,idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig == 0)
		  continue;
	    if (ivl_signal_npath(sig) == 0)
		  continue;

	    return sig;
      }

      return 0;
}

static void str_repeat(char*buf, const char*str, unsigned rpt)
{
      unsigned idx;
      size_t len = strlen(str);
      for (idx = 0 ;  idx < rpt ;  idx += 1) {
	    strcpy(buf, str);
	    buf += len;
      }
}

/*
 * This function draws a BUFT to drive a net pullup or pulldown value.
 * If the drive strength is strong we can draw a C4<> constant as the
 * pull value, otherwise we need to draw a C8<> constant.
 *
 * A supply-strength pull is the value of the declared supply0/supply1 net
 * itself (IEEE 1800-2017/2023 28.15 and 28.15.3), so it must already drive
 * the net before time 0. A lowercase constant is queued on the init
 * schedule, which runs before static variable initializers and time-0
 * processes; an uppercase one is only delivered when time 0 starts.
 */
static char* draw_net_pull(ivl_net_logic_t lptr, ivl_drive_t drive, const char*level)
{
      int init_drive = (drive == IVL_DR_SUPPLY);
      char*result;
      char tmp[32];
      if (drive == IVL_DR_STRONG) {
            size_t result_len = 5 + ivl_logic_width(lptr);
            result = malloc(result_len);
            char*dp = result;
            strcpy(dp, "C4<");
            dp += strlen(dp);
            str_repeat(dp, level, ivl_logic_width(lptr));
            dp += ivl_logic_width(lptr);
            *dp++ = '>';
            *dp = 0;
            assert(dp >= result);
            assert((unsigned)(dp - result) <= result_len);
      } else {
            char val[4];
            size_t result_len = 5 + 3*ivl_logic_width(lptr);
            result = malloc(result_len);
            char*dp = result;

            val[0] = "01234567"[drive];
            val[1] = val[0];
            val[2] = level[0];
            val[3] = 0;

            strcpy(dp, init_drive ? "c8<" : "C8<");
            dp += strlen(dp);
            str_repeat(dp, val, ivl_logic_width(lptr));
            dp += 3*ivl_logic_width(lptr);
            *dp++ = '>';
            *dp = 0;
            assert(dp >= result);
            assert((unsigned)(dp - result) <= result_len);
      }

        /* Make the constant an argument to a BUFZ, which is
           what we use to drive the PULLed value. */
      fprintf(vvp_out, "L_%p .functor BUFT 1, %s, C4<0>, C4<0>, C4<0>;\n",
              lptr, result);
      snprintf(tmp, sizeof tmp, "L_%p", lptr);
      result = realloc(result, strlen(tmp)+1);
      strcpy(result, tmp);
      return result;
}

/*
 * This function takes a nexus and looks for an input functor. It then
 * draws to the output a string that represents that functor. What we
 * are trying to do here is find the input to the net that is attached
 * to this nexus.
 */

/*
 * A transparent BUFZ is a continuous assignment: a module port connection
 * or `assign net = var'. When its only input driver is a scalar or vector
 * variable assigned by an always_comb or always_latch process, the
 * assignment is a process that runs after the
 * writing process suspends (IEEE 1800-2017/2023 10.3, 23.3.3). Eliding the
 * BUFZ would forward every intermediate blocking assignment instead, so
 * deliver through a .sample functor. Processes that wait on the variable
 * itself keep seeing each change.
 */
int bufz_input_is_var(ivl_net_logic_t bufz)
{
      ivl_nexus_t in_n = ivl_logic_pin(bufz, 1);
      ivl_signal_t var = 0;
      unsigned drivers = 0;
      unsigned idx;
      for (idx = 0 ; idx < ivl_nexus_ptrs(in_n) ; idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(in_n, idx);
	    if (ivl_nexus_ptr_log(ptr) == bufz) continue;
	    if (ivl_nexus_ptr_drive0(ptr) == IVL_DR_HiZ
		&& ivl_nexus_ptr_drive1(ptr) == IVL_DR_HiZ)
		  continue;
	    drivers += 1;
	    var = ivl_nexus_ptr_sig(ptr);
      }
      if (drivers != 1 || !var || ivl_signal_type(var) != IVL_SIT_REG
	  || ivl_signal_dimensions(var) > 0 || !ivl_signal_comb_driven(var))
	    return 0;
      switch (ivl_signal_data_type(var)) {
	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC:
	    return 1;
	  default:
	    return 0;
      }
}

static char* draw_net_input_drive(const ivl_nexus_t nex, ivl_nexus_ptr_t nptr)
{
      unsigned nptr_pin = ivl_nexus_ptr_pin(nptr);
      ivl_net_const_t cptr;
      ivl_net_logic_t lptr;
      ivl_signal_t sptr;
      ivl_lpm_t lpm;

      lptr = ivl_nexus_ptr_log(nptr);
      if (lptr
	  && ((ivl_logic_type(lptr)==IVL_LO_BUFZ)||(ivl_logic_type(lptr)==IVL_LO_BUFT))
	  && (nptr_pin == 0))
	    do {
		  if (! can_elide_bufz(lptr, nptr))
			break;

		  if (bufz_input_is_var(lptr)) {
			char label[64];
			snprintf(label, sizeof label, "S_%p", lptr);
			fprintf(vvp_out, "%s .sample %s;\n", label,
				draw_net_input(ivl_logic_pin(lptr, 1)));
			return strdup(label);
		  }
		  return strdup(draw_net_input(ivl_logic_pin(lptr, 1)));
	    } while(0);

      if (lptr && (ivl_logic_type(lptr) == IVL_LO_PULLDOWN)) {
	    return draw_net_pull(lptr, ivl_nexus_ptr_drive0(nptr), "0");
      }

      if (lptr && (ivl_logic_type(lptr) == IVL_LO_PULLUP)) {
	    return draw_net_pull(lptr, ivl_nexus_ptr_drive1(nptr), "1");
      }

      if (lptr && (nptr_pin == 0)) {
	    char tmp[128];
	    snprintf(tmp, sizeof tmp, "L_%p", lptr);
	    return strdup(tmp);
      }

      sptr = ivl_nexus_ptr_sig(nptr);
      if (sptr && (ivl_signal_type(sptr) == IVL_SIT_REG)) {
	    char tmp[128];
	      /* Input is a .var. This device may be a non-zero pin
	         because it may be an array of reg vectors. */
	    snprintf(tmp, sizeof tmp, "v%p_%u", sptr, nptr_pin);

	    if (ivl_signal_dimensions(sptr) > 0) {
		  fprintf(vvp_out, "v%p_%u .array/port v%p, %u;\n",
			  sptr, nptr_pin, sptr, nptr_pin);
	    }

	    return strdup(tmp);
      }

      cptr = ivl_nexus_ptr_con(nptr);
      if (cptr) {
	    char tmp[64];
	    char *result = 0;
	    ivl_expr_t d_rise, d_fall, d_decay;
            unsigned dly_width = 0;
	    const char *dly;

	      /* Constants should have exactly 1 pin, with a literal value. */
	    assert(nptr_pin == 0);

	    switch (ivl_const_type(cptr)) {
		case IVL_VT_LOGIC:
		case IVL_VT_BOOL:
		case IVL_VT_STRING:
		  if ((ivl_nexus_ptr_drive0(nptr) == IVL_DR_STRONG)
		      && (ivl_nexus_ptr_drive1(nptr) == IVL_DR_STRONG)) {

			result = draw_C4_to_string(cptr);

		  } else {
			result = draw_C8_to_string(cptr,
						   ivl_nexus_ptr_drive0(nptr),
						   ivl_nexus_ptr_drive1(nptr));
		  }
                  dly_width = ivl_const_width(cptr);
		  break;

		case IVL_VT_REAL:
		  result = draw_Cr_to_string(ivl_const_real(cptr));
                  dly_width = 0;
		  break;

		default:
		  assert(0);
		  break;
	    }

            /* Event operands must be ready before pushed waiters arm.
               Lowercase constants use the existing pre-simulation queue. */
            if (ivl_const_event_synchronous(cptr))
                  result[0] = 'c';

	    d_rise = ivl_const_delay(cptr, 0);
	    d_fall = ivl_const_delay(cptr, 1);
	    d_decay = ivl_const_delay(cptr, 2);

	    dly = "";
	    if (d_rise != 0) {
		  draw_delay(cptr, dly_width, 0, d_rise, d_fall, d_decay, 0, 0);
		  dly = "/d";
	    }
	    fprintf(vvp_out, "L_%p%s .functor BUFT 1, %s, C4<0>, C4<0>, C4<0>;\n",
		    cptr, dly, result);
	    free(result);

	    snprintf(tmp, sizeof tmp, "L_%p", cptr);
	    return strdup(tmp);
      }

      lpm = ivl_nexus_ptr_lpm(nptr);
      if (lpm) switch (ivl_lpm_type(lpm)) {
          case IVL_LPM_VIF_PROXY:
            if (ivl_lpm_q(lpm) == nex || ivl_lpm_vif_validity(lpm) == nex) {
                  char tmp[128];
                  snprintf(tmp, sizeof tmp, "L_%p%s", lpm,
                           ivl_lpm_q(lpm) == nex ? "" : "/valid");
                  return strdup(tmp);
            }
            break;


	  case IVL_LPM_FF:
	  case IVL_LPM_LATCH:
	  case IVL_LPM_ABS:
	  case IVL_LPM_ADD:
	  case IVL_LPM_ARRAY:
	  case IVL_LPM_CAST_INT2:
	  case IVL_LPM_CAST_INT:
	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_WEQ:
	  case IVL_LPM_CMP_WNE:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
	  case IVL_LPM_SFUNC:
	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	  case IVL_LPM_SIGN_EXT:
	  case IVL_LPM_SUB:
	  case IVL_LPM_MULT:
	  case IVL_LPM_MUX:
	  case IVL_LPM_POW:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_UFUNC:
	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV: /* NOTE: This is only a partial driver. */
	  case IVL_LPM_REPEAT:
	  case IVL_LPM_SUBSTITUTE:
	    if (ivl_lpm_q(lpm) == nex) {
		  char tmp[128];
		  snprintf(tmp, sizeof tmp, "L_%p", lpm);
		  return strdup(tmp);
	    }
	    break;

      }

      fprintf(stderr, "vvp.tgt error: no input to nexus.\n");
      assert(0);
      return strdup("C<z>");
}

static char* draw_island_port(ivl_island_t island, int island_input_flag,
			      ivl_nexus_t nex, struct vvp_nexus_data*nex_data,
			      const char*src, const char*resolver)
{
      char result[64];
      if (ivl_island_flag_test(island,0) == 0) {
	    fprintf(vvp_out, "I%p .island tran;\n", island);
	    ivl_island_flag_set(island,0,1);
      }

      snprintf(result, sizeof result, "p%p", nex);
      assert(nex_data->island == 0);
      nex_data->island = island;
      assert(nex_data->island_input == 0);
      nex_data->island_input = strdup(result);
      assert(nex_data->island_local_input == 0);
      nex_data->island_local_input = strdup(src);

      if (island_input_flag) {
	    fprintf(vvp_out, "p%p .import I%p, %s;\n", nex, island, src);
	    return strdup(src);
      } else {
	    if (evcd_island_sources(island)) {
		  ivl_signal_type_t type = signal_type_of_nexus(nex);
		  unsigned pull = type == IVL_SIT_TRI0 ? 1 : type == IVL_SIT_TRI1 ? 2 : 0;
		  fprintf(vvp_out, "p%p .port/evcd I%p, %s, %u, %u, %u",
			  nex, island, src, width_of_nexus(nex),
			  nex_data->drivers_count, pull);
		  if (resolver) fprintf(vvp_out, ", %s", resolver);
		  fprintf(vvp_out, ";\n");
	    } else {
		  fprintf(vvp_out, "p%p .port I%p, %s;\n", nex, island, src);
	    }
	    return strdup(nex_data->island_input);
      }
}

/*
 * This routine is called to display an error message when a uwire or
 * wire real has multiple drivers.
 */
typedef enum mdriver_type_e {
      MDRV_UWIRE = 0,
      MDRV_REAL  = 1
} mdriver_type_t;

static void display_multi_driver_error(ivl_nexus_t nex, unsigned ndrivers,
                                       mdriver_type_t type)
{
      unsigned idx;
      unsigned scope_len = UINT_MAX;
      ivl_signal_t sig = 0;
	/* Find the signal. */
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t tsig = ivl_nexus_ptr_sig(ptr);
	    if (tsig != 0) {
		  ivl_scope_t scope;
		  unsigned len;
		  if (ivl_signal_local(tsig)) continue;

		    /* If this is not a local signal then find the signal
		     * that has the shortest scope (is the furthest up
		     * the hierarchy). */
		  scope = ivl_signal_scope(tsig);
		  assert(scope);
		  len = strlen(ivl_scope_name(scope));
		  if (len < scope_len) {
			scope_len = len;
			sig = tsig;
		  }
	    }
      }
      assert(sig);

      fprintf(stderr, "%s:%u: vvp.tgt error: ",
                      ivl_signal_file(sig), ivl_signal_lineno(sig));
      switch (type) {
	  case MDRV_UWIRE:
	    if (ivl_signal_type(sig) != IVL_SIT_UWIRE) {
		  fprintf(stderr, "(implicit) ");
	    }
	    fprintf(stderr, "uwire");
	    break;

	  case MDRV_REAL:
	    assert(ivl_signal_type(sig) == IVL_SIT_TRI);
	    if (ivl_signal_data_type(sig) != IVL_VT_REAL) {
		  fprintf(stderr, "(implicit) ");
	    }
	    fprintf(stderr, "wire real");
	    break;

	  default:
	    assert(0);;
      }
      fprintf(stderr, " \"%s\" must have a single driver, found (%u).\n",
                      ivl_signal_basename(sig), ndrivers);
      vvp_errors += 1;
}

/*
 * This function draws the input to a net into a string. What that
 * means is that it returns a static string that can be used to
 * represent a resolved driver to a nexus. If there are multiple
 * drivers to the nexus, then it writes out the resolver declarations
 * needed to perform strength resolution.
 *
 * The string that this returns is malloced, and that means that the
 * caller must free the string or store it permanently. This function
 * does *not* check for a previously calculated string. Use the
 * draw_net_input for the general case.
 */

static ivl_nexus_ptr_t *drivers = 0x0;
/* Continuous assignments to different bits of one variable are legal (IEEE
 * 1800-2017/2023 6.5): each reaches the nexus as a part-select driver, and
 * tri resolution of their disjoint ranges is exact. Only overlapping writes
 * break the single-driver rule. */
static int part_drivers_are_disjoint_(ivl_nexus_ptr_t*list, unsigned count)
{
      unsigned idx, jdx;
      for (idx = 0 ; idx < count ; idx += 1) {
	    ivl_lpm_t lpm = ivl_nexus_ptr_lpm(list[idx]);
	    if (!lpm || ivl_lpm_type(lpm) != IVL_LPM_PART_PV)
		  return 0;
      }
      for (idx = 0 ; idx < count ; idx += 1) {
	    ivl_lpm_t a = ivl_nexus_ptr_lpm(list[idx]);
	    unsigned abase = ivl_lpm_base(a), aend = abase + ivl_lpm_width(a);
	    for (jdx = idx + 1 ; jdx < count ; jdx += 1) {
		  ivl_lpm_t b = ivl_nexus_ptr_lpm(list[jdx]);
		  unsigned bbase = ivl_lpm_base(b), bend = bbase + ivl_lpm_width(b);
		  if (abase < bend && bbase < aend)
			return 0;
	    }
      }
      return 1;
}

static unsigned adrivers = 0;

static ivl_scope_t evcd_driver_scope(ivl_nexus_ptr_t ptr)
{
      ivl_net_logic_t log = ivl_nexus_ptr_log(ptr);
      if (log) return ivl_logic_scope(log);
      ivl_lpm_t lpm = ivl_nexus_ptr_lpm(ptr);
      if (lpm) return ivl_lpm_scope(lpm);
      ivl_net_const_t con = ivl_nexus_ptr_con(ptr);
      if (con) return ivl_const_scope(con);
      ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
      return sig ? ivl_signal_scope(sig) : 0;
}

static ivl_nexus_ptr_t evcd_part_driver(ivl_lpm_t part)
{
      ivl_nexus_t input = ivl_lpm_data(part, 0);
      ivl_nexus_ptr_t driver = 0;
      for (unsigned idx = 0; idx < ivl_nexus_ptrs(input); idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(input, idx);
	    if (ivl_nexus_ptr_drive0(ptr) == IVL_DR_HiZ &&
		ivl_nexus_ptr_drive1(ptr) == IVL_DR_HiZ)
		  continue;
	    if (driver) return 0;
	    driver = ptr;
      }
      return driver;
}

/* Slot order matches the built-in resolver inputs. Record the owner from
 * the driving pin, since driver emission can elide its assignment buffer. */
static void draw_evcd_sources(ivl_nexus_t nex, unsigned count,
			      ivl_signal_type_t type)
{
      unsigned width = width_of_nexus(nex);
      for (unsigned idx = 0; idx < count; idx += 1) {
	    ivl_nexus_ptr_t ptr = drivers[idx];
	    ivl_scope_t scope = evcd_driver_scope(ptr);
	    ivl_lpm_t lpm = ivl_nexus_ptr_lpm(ptr);
	    unsigned base = 0, part = width;
	    if (lpm && ivl_lpm_type(lpm) == IVL_LPM_PART_PV) {
		  // A selected lvalue places its adapter in the destination
		  // scope, even when the assignment is in another instance.
		  ivl_nexus_ptr_t driver = evcd_part_driver(lpm);
		  if (driver) scope = evcd_driver_scope(driver);
		  base = ivl_lpm_base(lpm);
		  part = ivl_lpm_width(lpm);
		  if (base < width && part > width - base)
			part = width - base;
	    }
	    assert(scope);
	    fprintf(vvp_out, " .evcd/source p%p, %u, S_%p, %u, %u;\n",
		    nex, idx, scope, base, part);
      }
      if (type == IVL_SIT_TRI0 || type == IVL_SIT_TRI1) {
	    /* The implicit pull is the last slot, owned by its declaration. */
	    for (unsigned idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
		  ivl_signal_t sig = ivl_nexus_ptr_sig(ivl_nexus_ptr(nex, idx));
		  if (!sig || ivl_signal_type(sig) != type) continue;
		  fprintf(vvp_out, " .evcd/source p%p, %u, S_%p, 0, %u;\n",
			  nex, count, ivl_signal_scope(sig), width);
		  break;
	    }
      }
}

void EOC_cleanup_drivers(void)
{
      free(drivers);
      drivers = NULL;
      adrivers = 0;
}

/*
 * A trireg nexus has one IVL_LO_TRIREG device on it (see ivl_target.h).
 * Draw the charge storage between the resolved drivers INPUT and the net,
 * or the tran island port of the net when ISLAND_PORT is not nil:
 *
 *    L_<cap>  .delay <wid> (rise,fall,min) <input>;    with dynamic delays
 *    TR_<nex> .trireg <wid>, <charge>, <mode>, <decay>, <rise>, <fall>,
 *                     <input> [, <decay net>] [, <island port>];
 *
 * Constant rise and fall delays live in the charge storage functor so a
 * driver turning off becomes capacitive at once, without a delayed
 * transition to HiZ (IEEE 1800-2023 28.16.2). A dynamic delay still uses
 * the .delay functor. The third declaration delay is the charge decay time.
 */
static char* draw_trireg(ivl_nexus_t nex, ivl_net_logic_t cap,
			 const char*input, const char*island_port)
{
      unsigned wid = width_of_nexus(nex);
      ivl_expr_t rise = ivl_logic_delay(cap, 0);
      ivl_expr_t fall = ivl_logic_delay(cap, 1);
      ivl_expr_t decay = ivl_logic_delay(cap, 2);
      char dly_label[64];
      char result[64];
      unsigned mode = 0;
      uint64_t decay_val = 0;
      uint64_t rise_val = 0, fall_val = 0;
      const char*decay_net = 0;

      snprintf(dly_label, sizeof dly_label, "L_%p", cap);
      if (rise && number_is_immediate(rise, 64, 0)
	  && fall && number_is_immediate(fall, 64, 0)) {
	    rise_val = get_number_immediate64(rise);
	    fall_val = get_number_immediate64(fall);
      } else if (rise) {
	      /* Without a decay expression draw_delay makes a two-delay
		 .delay, which takes the smaller one at run time. */
	    draw_delay(cap, wid, input, rise, fall, 0, wid > 1, 0);
	    input = dly_label;
      }

      if (decay && number_is_immediate(decay, 64, 0)) {
	    decay_val = get_number_immediate64(decay);
	    mode |= 1;
      } else if (decay) {
	    ivl_signal_t sig = ivl_expr_signal(decay);
	    assert(sig && ivl_signal_dimensions(sig) == 0);
	    decay_net = draw_net_input(ivl_signal_nex(sig,0));
	    mode |= 2;
      }
      if (island_port)
	    mode |= 4;

      fprintf(vvp_out, "TR_%p .trireg %u, %u, %u, %" PRIu64 ", %" PRIu64
	      ", %" PRIu64 ", %s",
	      nex, wid, (unsigned)ivl_logic_drive0(cap), mode, decay_val,
	      rise_val, fall_val, input);
      if (decay_net)
	    fprintf(vvp_out, ", %s", decay_net);
      if (island_port)
	    fprintf(vvp_out, ", %s", island_port);
      fprintf(vvp_out, ";\n");

      snprintf(result, sizeof result, "TR_%p", nex);
      return strdup(result);
}

/*
 * Collect the port nexuses of an island that can be resolved as if all
 * of its nets were a single net (IEEE 1800-2023 28.8 with 4.9.5):
 * every branch must be an unconditional (always conductive) whole-net
 * tran switch, and every port nexus must carry the same user-defined
 * nettype resolver, the same packed width, plain logic data, no charge
 * storage and no modpath override. On success returns 1 and sets *out
 * (malloced array of nexuses, *nout entries); returns 0 otherwise
 * (and *out is unset), leaving the caller to fall back to per-net
 * resolution.
 */
static int union_tran_island_ok(ivl_nexus_t start, ivl_island_t island,
				ivl_scope_t resolver, unsigned width,
				ivl_nexus_t**out, unsigned*nout)
{
      ivl_nexus_t*members = malloc(8*sizeof(ivl_nexus_t));
      unsigned count = 1, cap = 8, head = 0;
      int ok = 1;

      if (!members)
	    return 0;
      members[0] = start;

      while (head < count && ok) {
	    ivl_nexus_t nex = members[head];
	    unsigned idx, j;

	    head += 1;
	    for (idx = 0 ; idx < ivl_nexus_ptrs(nex) && ok ; idx += 1) {
		  ivl_nexus_ptr_t nptr = ivl_nexus_ptr(nex, idx);

		  if (ivl_nexus_ptr_log(nptr)
		      && ivl_logic_type(ivl_nexus_ptr_log(nptr)) == IVL_LO_TRIREG) {
			ok = 0;
			break;
		  }

		  ivl_switch_t sw = ivl_nexus_ptr_switch(nptr);
		  if (!sw)
			continue;

		      /* Only unconditional whole-net tran switches join the
			 * union; tranif, resistive and part-select branches
			 * make the resolved value depend on the switch state
			 * and cannot be folded into one resolver. */
		  if (ivl_switch_island(sw) != island
		      || ivl_switch_type(sw) != IVL_SW_TRAN
		      || ivl_switch_part(sw) != 0) {
			ok = 0;
			break;
		  }

		  ivl_nexus_t other = nex == ivl_switch_a(sw)
			? ivl_switch_b(sw) : ivl_switch_a(sw);
		  if (!other) {
			ok = 0;
			break;
		  }
		  for (j = 0 ; j < count ; j += 1)
			if (members[j] == other)
			      break;
		  if (j < count)
			continue;

		      /* The far side must resolve identically as one net. */
		  if (resolution_function_of_nexus(other) != resolver
		      || width_of_nexus(other) != width
		      || signal_data_type_of_nexus(other) != IVL_VT_LOGIC
		      || find_modpath(other)) {
			ok = 0;
			break;
		  }
		  for (j = 0 ; j < ivl_nexus_ptrs(other) ; j += 1) {
			ivl_nexus_ptr_t p2 = ivl_nexus_ptr(other, j);
			if (ivl_nexus_ptr_log(p2)
			    && ivl_logic_type(ivl_nexus_ptr_log(p2))
			    == IVL_LO_TRIREG) {
			      ok = 0;
			      break;
			}
		  }
		  if (!ok)
			break;

		  if (count >= cap) {
			cap *= 2;
			ivl_nexus_t*tmp = realloc(members, cap*sizeof(ivl_nexus_t));
			if (!tmp) {
			      free(members);
			      return 0;
			}
			members = tmp;
		  }
		  members[count++] = other;
	    }
      }

      if (!ok) {
	    free(members);
	    return 0;
      }
      *out = members;
      *nout = count;
      return 1;
}

/*
 * Emit the union resolver for an island whose ports were validated by
 * union_tran_island_ok: every external driver of every port nexus feeds
 * one resolution-function call, whose output becomes the single driver
 * of each island port. Returns the malloced resolver label, or 0 when
 * the nexus data for a member could not be recorded.
 */
static char*draw_union_tran_resolver(ivl_nexus_t nex, ivl_scope_t resolver,
				     const char*resolver_type,
				     ivl_signal_t formal_sig,
				     ivl_signal_t return_sig,
				     ivl_nexus_t*members, unsigned nmembers)
{
      char result[64];
      unsigned total = 0, k, m, idx;

      for (m = 0 ; m < nmembers ; m += 1) {
	    for (idx = 0 ; idx < ivl_nexus_ptrs(members[m]) ; idx += 1) {
		  ivl_nexus_ptr_t nptr = ivl_nexus_ptr(members[m], idx);
		  if (ivl_nexus_ptr_switch(nptr))
			continue;
		  if ((ivl_nexus_ptr_drive0(nptr) == IVL_DR_HiZ)
		      && (ivl_nexus_ptr_drive1(nptr) == IVL_DR_HiZ))
			continue;
		  if (ivl_nexus_ptr_log(nptr)
		      && ivl_logic_type(ivl_nexus_ptr_log(nptr)) == IVL_LO_TRIREG)
			continue;
		  total += 1;
	    }
      }

      char**driver_labels = total ? malloc(total*sizeof(char*)) : 0;
      if (total && !driver_labels)
	    return 0;

      k = 0;
      for (m = 0 ; m < nmembers ; m += 1) {
	    for (idx = 0 ; idx < ivl_nexus_ptrs(members[m]) ; idx += 1) {
		  ivl_nexus_ptr_t nptr = ivl_nexus_ptr(members[m], idx);
		  if (ivl_nexus_ptr_switch(nptr))
			continue;
		  if ((ivl_nexus_ptr_drive0(nptr) == IVL_DR_HiZ)
		      && (ivl_nexus_ptr_drive1(nptr) == IVL_DR_HiZ))
			continue;
		  if (ivl_nexus_ptr_log(nptr)
		      && ivl_logic_type(ivl_nexus_ptr_log(nptr)) == IVL_LO_TRIREG)
			continue;
		  driver_labels[k++] = draw_net_input_drive(members[m], nptr);
	    }
      }
      assert(k == total);

      const char*mangled = vvp_mangle_id(ivl_scope_name(resolver));
      note_td_reference(mangled);

      snprintf(result, sizeof result, "RS_%p", nex);
      fprintf(vvp_out, "%s .ufunc/resolv%s TD_%s, %u",
	      result, resolver_type, mangled,
	      ivl_signal_width(return_sig));
      for (idx = 0 ; idx < total ; idx += 1) {
	    fprintf(vvp_out, ", %s", driver_labels[idx]);
	    free(driver_labels[idx]);
      }
      /* As above: an empty driver list uses the activation sentinel. */
      if (total == 0)
	    fprintf(vvp_out, ", E_0x0");
      fprintf(vvp_out, " (v%p_0) S_%p;\n", formal_sig, resolver);
      free(driver_labels);

      /* Record the shared label on every member port. */
      for (m = 0 ; m < nmembers ; m += 1) {
	    struct vvp_nexus_data*md = (struct vvp_nexus_data*)
		  ivl_nexus_get_private(members[m]);
	    if (!md) {
		  md = new_nexus_data();
		  ivl_nexus_set_private(members[m], md);
	    }
	    assert(!md->union_resolver);
	    md->union_resolver = strdup(result);
	    if (!md->union_resolver)
		  return 0;
      }
      return strdup(result);
}

static void draw_net_input_raw(ivl_nexus_t nex,
			     struct vvp_nexus_data*nex_data)
{
      ivl_net_logic_t trireg = 0;
      ivl_island_t island = 0;
      int island_input_flag = -1;
      ivl_signal_type_t res;
      char result[512];
      unsigned idx;
      char**driver_labels;
      unsigned ndrivers = 0;
      ivl_scope_t user_resolver = resolution_function_of_nexus(nex);
      int unresolved_user_nettype = unresolved_user_nettype_of_nexus(nex);

      const char*resolv_type;

      char*nex_private = 0;

	/* Accumulate nex_data flags. */
      int nex_flags = 0;

      res = signal_type_of_nexus(nex);
      switch (res) {
	  case IVL_SIT_TRI:
	  case IVL_SIT_UWIRE:
	    resolv_type = "tri";
	    break;
	  case IVL_SIT_TRI0:
	    resolv_type = "tri0";
	    nex_flags |= VVP_NEXUS_DATA_STR;
	    break;
	  case IVL_SIT_TRI1:
	    resolv_type = "tri1";
	    nex_flags |= VVP_NEXUS_DATA_STR;
	    break;
	  case IVL_SIT_TRIAND:
	    resolv_type = "triand";
	    break;
	  case IVL_SIT_TRIOR:
	    resolv_type = "trior";
	    break;
	  default:
	    fprintf(stderr, "vvp.tgt: Unsupported signal type: %d\n", res);
	    assert(0);
	    resolv_type = "tri";
	    break;
      }


      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_switch_t sw = 0;
	    ivl_nexus_ptr_t nptr = ivl_nexus_ptr(nex, idx);

	      /* If this object is part of an island, then we'll be
	         making a port. If this nexus is an output from any
	         switches in the island, then set island_input_flag to
	         false. Save the island cookie. */
	    if ( (sw = ivl_nexus_ptr_switch(nptr)) ) {
		  assert(island == 0 || island == ivl_switch_island(sw));
		  island = ivl_switch_island(sw);
		  if (nex == ivl_switch_a(sw)) {
			nex_flags |= VVP_NEXUS_DATA_STR;
			island_input_flag = 0;
		  } else if (nex == ivl_switch_b(sw)) {
			nex_flags |= VVP_NEXUS_DATA_STR;
			island_input_flag = 0;
		  } else if (island_input_flag == -1) {
			assert(nex == ivl_switch_enable(sw));
			island_input_flag = 1;
		  }
	    }

	      /* The charge storage of a trireg net is not a driver. The
		 first one found serves the nexus; port collapsing leaves
		 one (IEEE 1800-2023 Table 23-1). Its output has charge
		 strengths, so the net must be strength-aware. */
	    if (ivl_nexus_ptr_log(nptr)
		&& ivl_logic_type(ivl_nexus_ptr_log(nptr)) == IVL_LO_TRIREG) {
		  if (trireg == 0)
			trireg = ivl_nexus_ptr_log(nptr);
		  nex_flags |= VVP_NEXUS_DATA_STR;
		  continue;
	    }

	      /* Skip input only pins. */
	    if ((ivl_nexus_ptr_drive0(nptr) == IVL_DR_HiZ)
		&& (ivl_nexus_ptr_drive1(nptr) == IVL_DR_HiZ))
		  continue;

	      /* Mark the strength-aware flag if the driver can
		 generate values other than the standard "6"
		 strength. */
	    if (nexus_drive_is_strength_aware(nptr))
		  nex_flags |= VVP_NEXUS_DATA_STR;

	      /* Save this driver. */
	    if (ndrivers >= adrivers) {
		  adrivers += 4;
		  drivers = realloc(drivers, adrivers*sizeof(ivl_nexus_ptr_t));
	    }
	    drivers[ndrivers] = nptr;
	    ndrivers += 1;
      }

      if (island_input_flag < 0)
	    island_input_flag = 0;

	/* Save the nexus driver count in the nex_data. */
      assert(nex_data);
      nex_data->drivers_count = ndrivers;
      nex_data->flags |= nex_flags;

      int evcd_sources = island && !island_input_flag && evcd_island_sources(island);
      if (evcd_sources)
	    draw_evcd_sources(nex, ndrivers, res);

	/* If the nexus has no drivers, then send a constant HiZ or
	   0.0 into the net. Use a lower case 'c' prefix for the
	   constant to inform vvp that this is an undriven value. */
	  if (ndrivers == 0 && !user_resolver) {
	    unsigned wid = width_of_nexus(nex);
	    int pull = (res == IVL_SIT_TRI0) || (res == IVL_SIT_TRI1);
	      /* For real nets put 0.0. */
	    if (signal_data_type_of_nexus(nex) == IVL_VT_REAL) {
		  nex_private = draw_Cr_to_string(0.0);
		  nex_private[0] = 'c';
	    } else if (unresolved_user_nettype
		       && signal_data_type_of_nexus(nex) == IVL_VT_LOGIC) {
		  unsigned jdx;
		  nex_private = malloc(wid + 5);
		  strcpy(nex_private, "c4<");
		  for (jdx = 0 ; jdx < wid ; jdx += 1)
			nex_private[jdx + 3] = 'x';
		  nex_private[wid + 3] = '>';
		  nex_private[wid + 4] = 0;
	    } else {
		  unsigned jdx;
		  char*tmp = malloc((pull ? 3 : 1) * wid + 5);
		  nex_private = tmp;
		  strcpy(tmp, pull ? "c8<" : "c4<");
		  tmp += strlen(tmp);
		  switch (res) {
		      case IVL_SIT_TRI:
		      case IVL_SIT_TRIAND:
		      case IVL_SIT_TRIOR:
		      case IVL_SIT_UWIRE:
			for (jdx = 0 ;  jdx < wid ;  jdx += 1)
			      *tmp++ = 'z';
			break;
		      case IVL_SIT_TRI0:
			for (jdx = 0 ;  jdx < wid ;  jdx += 1) {
			      *tmp++ = '5';
			      *tmp++ = '5';
			      *tmp++ = '0';
			}
			break;
		      case IVL_SIT_TRI1:
			for (jdx = 0 ;  jdx < wid ;  jdx += 1) {
			      *tmp++ = '5';
			      *tmp++ = '5';
			      *tmp++ = '1';
			}
			break;
		      default:
			assert(0);
		  }
		  *tmp++ = '>';
		  *tmp = 0;
	    }

	      /* Create an "open" driver to hold the HiZ or 0.0. We need
	         to do this so that .nets have something to hang onto. */
	    char buf[64];
	    snprintf(buf, sizeof buf, "o%p", nex);
	    if (pull) {
		  fprintf(vvp_out, "%s .functor BUFT %u, %s, C4<0>, C4<0>, C4<0>; pull drive\n",
			  buf, wid, nex_private);
	    } else {
		  fprintf(vvp_out, "%s .functor BUFZ %u, %s; HiZ drive\n",
			  buf, wid, nex_private);
	    }
	    nex_private = realloc(nex_private, strlen(buf)+1);
	    strcpy(nex_private, buf);

	    if (trireg) {
		  char port_label[64];
		  char*tmp2;
		  snprintf(port_label, sizeof port_label, "p%p", nex);
		  tmp2 = draw_trireg(nex, trireg, nex_private,
				     island && !island_input_flag ? port_label : 0);
		  free(nex_private);
		  nex_private = tmp2;
	    }

	    if (island) {
		  char*tmp2 = draw_island_port(island, island_input_flag, nex, nex_data, nex_private, 0);
		  free(nex_private);
		  nex_private = tmp2;
	    }
	    assert(nex_data->net_input == 0);
	    nex_data->net_input = nex_private;
	    return;
      }

	/* A user-defined resolver must see an array containing every current
	 * driver, even when there is exactly one. Emit this before the ordinary
	 * single-driver shortcut and before the built-in real-net restriction. */
      if (user_resolver) {
	    ivl_signal_t return_sig = 0;
	    ivl_signal_t formal_sig = 0;
	    const char*resolver_type = 0;

	    if (ivl_scope_ports(user_resolver) == 2) {
		  return_sig = ivl_scope_port(user_resolver, 0);
		  formal_sig = ivl_scope_port(user_resolver, 1);
	    } else if (ivl_scope_ports(user_resolver) == 3) {
		  /* Class methods carry an implicit this port between their return
		   * signal and explicit arguments. The frontend has already checked
		   * that a class resolver is static, so its this value is unused. */
		  return_sig = ivl_scope_port(user_resolver, 0);
		  formal_sig = ivl_scope_port(user_resolver, 2);
	    }
	    if (!return_sig || !formal_sig
		|| ivl_signal_data_type(formal_sig) != IVL_VT_DARRAY) {
		  fprintf(stderr, "vvp.tgt error: user-defined nettype resolver `%s' "
			  "does not have one dynamic-array input.\n",
			  ivl_scope_name(user_resolver));
		  vvp_errors += 1;
		  user_resolver = 0;
	    } else {
		  switch (ivl_signal_data_type(return_sig)) {
		      case IVL_VT_LOGIC:
			resolver_type = "/vec4";
			break;
		      case IVL_VT_BOOL:
			resolver_type = "/vec2";
			break;
		      case IVL_VT_REAL:
			resolver_type = "/real";
			break;
		      default:
			fprintf(stderr, "vvp.tgt error: user-defined nettype resolver `%s' "
				"has unsupported return type %d.\n",
				ivl_scope_name(user_resolver),
				ivl_signal_data_type(return_sig));
			vvp_errors += 1;
			user_resolver = 0;
			break;
		  }
	    }

	    if (user_resolver) {
		  /*
		   * Union resolution across an always-on tran island
		   * (IEEE 1800-2023 28.8/4.9.5): when this port belongs to
		   * an island of unconditional tran switches whose nets all
		   * share this resolution function, the resolver must see
		   * the drivers of every net in the island as if they were
		   * one net. Emit a single shared resolver over the union
		   * of the drivers and let every island port take its
		   * output as its one driver. A sibling port drawn earlier
		   * has already recorded the shared label for us.
		   */
		  const char*union_rs = nex_data->union_resolver;

		  if (!union_rs
		      && island && !island_input_flag && !trireg
		      && signal_data_type_of_nexus(nex) == IVL_VT_LOGIC
		      && !find_modpath(nex)) {
			ivl_nexus_t*members = 0;
			unsigned nmembers = 0;
			if (union_tran_island_ok(nex, island, user_resolver,
						 width_of_nexus(nex),
						 &members, &nmembers)) {
			      union_rs = draw_union_tran_resolver(nex,
								  user_resolver,
								  resolver_type,
								  formal_sig,
								  return_sig,
								  members,
								  nmembers);
			      free(members);
			}
		  }
		  if (union_rs) {
			/* Downstream sees the resolver output as the one
			 * effective driver, without drive strength. */
			nex_data->drivers_count = 1;
			nex_data->flags &= ~VVP_NEXUS_DATA_STR;
			nex_private = draw_island_port(island,
						       island_input_flag,
						       nex, nex_data,
						       union_rs, 0);
			assert(nex_data->net_input == 0);
			nex_data->net_input = nex_private;
			return;
		  }

		  const char*mangled =
			vvp_mangle_id(ivl_scope_name(user_resolver));
		  note_td_reference(mangled);

		  driver_labels = malloc(ndrivers * sizeof(char*));
		  ivl_signal_t path_sig = find_modpath(nex);
		  if (path_sig && ndrivers) {
			ivl_nexus_ptr_t*path_drivers = malloc(ndrivers * sizeof(*path_drivers));
			memcpy(path_drivers, drivers, ndrivers * sizeof(*path_drivers));
			for (idx = 0; idx < ndrivers; idx += 1) {
			      ivl_nexus_ptr_t driver = path_drivers[idx];
			      char*nex_str = draw_net_input_drive(nex, driver);
			      char modpath_label[64];
			      snprintf(modpath_label, sizeof modpath_label,
				       "V_%p_%u/m", path_sig, idx);
			      driver_labels[idx] = strdup(modpath_label);
			      draw_modpath(path_sig, nex_str, idx, driver);
			}
			free(path_drivers);
		  } else {
			for (idx = 0; idx < ndrivers; idx += 1)
			      driver_labels[idx] =
				    draw_net_input_drive(nex, drivers[idx]);
		  }

		  fprintf(vvp_out, "RS_%p .ufunc/resolv%s TD_%s, %u",
			  nex, resolver_type, mangled,
			  ivl_signal_width(return_sig));
		      /* Register this net as an island union-resolver endpoint while
	       * the original driver labels below are still live. */
	    if (island && !island_input_flag) {
		  char port_label[64];
		  snprintf(port_label, sizeof port_label, "p%p", nex);
		  note_union_endpoint(island, user_resolver, formal_sig,
				      return_sig, nex, port_label,
				      driver_labels, ndrivers);
	    }
	  for (idx = 0; idx < ndrivers; idx += 1)
		fprintf(vvp_out, ", %s", driver_labels[idx]);
		  /* The VVP grammar requires a symbol list. Use its existing
		   * time-zero activation sentinel to represent an empty driver list;
		   * the runtime treats it as an activation, not a driver value. */
		  if (ndrivers == 0)
			fprintf(vvp_out, ", E_0x0");
		  fprintf(vvp_out, " (v%p_0) S_%p;\n", formal_sig,
			  user_resolver);
		  for (idx = 0; idx < ndrivers; idx += 1)
			free(driver_labels[idx]);
		  free(driver_labels);

		    /* Downstream net declarations see the resolver output as their
		     * one effective driver. Its return value has no Verilog drive
		     * strength, even when one of the original inputs did. */
		  nex_data->drivers_count = 1;
		  nex_data->flags &= ~VVP_NEXUS_DATA_STR;

		  snprintf(result, sizeof result, "RS_%p", nex);
		  if (island)
			nex_private = draw_island_port(island, island_input_flag,
					       nex, nex_data, result, 0);
		  else
			nex_private = strdup(result);

		  assert(nex_data->net_input == 0);
		  nex_data->net_input = nex_private;
		  return;
	    }
      }

	/* A uwire is a tri with only one driver. */
      if (res == IVL_SIT_UWIRE) {
	    if (ndrivers > 1 && !part_drivers_are_disjoint_(drivers, ndrivers)) {
		  /* Compile-progress: uwire multi-driver is an error per the standard,
		   * but in DV testbenches with struct ports this is common. Downgrade
		   * to a warning and continue (treat as regular tri resolution). */
		  ivl_signal_t sig_dbg = 0;
		  unsigned dbg_idx;
		  for (dbg_idx = 0; dbg_idx < ivl_nexus_ptrs(nex); dbg_idx++) {
			ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, dbg_idx);
			ivl_signal_t ts = ivl_nexus_ptr_sig(ptr);
			if (ts && !ivl_signal_local(ts)) { sig_dbg = ts; break; }
		  }
		  if (sig_dbg) {
			fprintf(stderr, "%s:%u: vvp.tgt warning: uwire \"%s\" has %u "
				"drivers (compile-progress: treated as wire).\n",
				ivl_signal_file(sig_dbg), ivl_signal_lineno(sig_dbg),
				ivl_signal_basename(sig_dbg), ndrivers);
		  }
	    }
	    res = IVL_SIT_TRI;
      }

	/* If the nexus has exactly one driver, then simply draw
	   it. Note that this will *not* work if the nexus is not a
	   TRI type nexus. */
      if (ndrivers == 1 && res == IVL_SIT_TRI && !trireg) {
	    ivl_signal_t path_sig = find_modpath(nex);
	    if (path_sig) {
		  ivl_nexus_ptr_t driver = drivers[0];
		  char*nex_str = draw_net_input_drive(nex, driver);
		  char modpath_label[64];
		  snprintf(modpath_label, sizeof modpath_label,
			   "V_%p_0/m", path_sig);
		  nex_private = strdup(modpath_label);
		  draw_modpath(path_sig, nex_str, 0, driver);

	    } else {
		  nex_private = draw_net_input_drive(nex, drivers[0]);
	    }
	    if (island) {
		  char*tmp = draw_island_port(island, island_input_flag, nex, nex_data, nex_private, 0);
		  free(nex_private);
		  nex_private = tmp;
	    }
	    assert(nex_data->net_input == 0);
	    nex_data->net_input = nex_private;
	    return;
      }

	/* We currently only support one driver on real nets. */
      if (ndrivers > 1 && signal_data_type_of_nexus(nex) == IVL_VT_REAL) {
	    display_multi_driver_error(nex, ndrivers, MDRV_REAL);
      }

      driver_labels = malloc(ndrivers * sizeof(char*));
      /* Eliding an assignment buffer can recursively draw its input nexus.
       * Preserve the original driver of each modpath or EVCD resolver slot. */
      ivl_signal_t path_sig = find_modpath(nex);
      ivl_nexus_ptr_t*local_drivers = 0;
      if ((path_sig || evcd_sources) && ndrivers > 1) {
	    local_drivers = malloc(ndrivers * sizeof(*local_drivers));
	    memcpy(local_drivers, drivers, ndrivers * sizeof(*local_drivers));
      }
      if (path_sig) {
	    for (idx = 0; idx < ndrivers; idx += 1) {
		  ivl_nexus_ptr_t driver = local_drivers ? local_drivers[idx] : drivers[idx];
		  char*nex_str = draw_net_input_drive(nex, driver);
		  char modpath_label[64];
		  snprintf(modpath_label, sizeof modpath_label,
			   "V_%p_%u/m", path_sig, idx);
		  driver_labels[idx] = strdup(modpath_label);
		  draw_modpath(path_sig, nex_str, idx, driver);
	    }
      } else {
	    for (idx = 0; idx < ndrivers; idx += 1) {
		  ivl_nexus_ptr_t driver = local_drivers ? local_drivers[idx] : drivers[idx];
		  driver_labels[idx] = draw_net_input_drive(nex, driver);
	    }
      }
      free(local_drivers);
      fprintf(vvp_out, "RS_%p .resolv %s", nex, resolv_type);
      for (idx = 0; idx < ndrivers; idx += 1) {
            fprintf(vvp_out, ", %s", driver_labels[idx]);
	    free(driver_labels[idx]);
      }
      fprintf(vvp_out, ";\n");
      free(driver_labels);

      snprintf(result, sizeof result, "RS_%p", nex);

      if (trireg) {
	    char port_label[64];
	    char*tmp;
	    snprintf(port_label, sizeof port_label, "p%p", nex);
	    tmp = draw_trireg(nex, trireg, result,
			      island && !island_input_flag ? port_label : 0);
	    snprintf(result, sizeof result, "%s", tmp);
	    free(tmp);
      }

      if (island) {
	    char resolver[64];
	    snprintf(resolver, sizeof resolver, "RS_%p", nex);
	    nex_private = draw_island_port(island, island_input_flag, nex, nex_data, result, resolver);
      }
      else
	    nex_private = strdup(result);

      assert(nex_data->net_input == 0);
      nex_data->net_input = nex_private;
}

static void draw_net_input_x(ivl_nexus_t nex, struct vvp_nexus_data*nex_data)
{
      unsigned idx;
      draw_net_input_raw(nex, nex_data);

      for (idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (!sig || ivl_signal_type(sig) != IVL_SIT_UWIRE
		|| !ivl_signal_coerced_to_uwire(sig))
		  continue;

	    ivl_variable_type_t type = ivl_signal_data_type(sig);
	    if (type != IVL_VT_LOGIC && type != IVL_VT_BOOL)
		  continue;

	    unsigned word = ivl_nexus_ptr_pin(ptr);
	    unsigned width = ivl_signal_width(sig);
	    unsigned driven = 0;
	    char*mask = malloc((size_t)width + 1);
	    for (unsigned bit = 0; bit < width; bit += 1) {
		  int has_driver = ivl_signal_word_bit_driven(sig, word, bit);
		  mask[width-1-bit] = has_driver ? '1' : '0';
		  driven += has_driver;
	    }
	    mask[width] = 0;

	      /* Implicit whole-port connections can have a structural driver
	         without a recorded mask. With no driver, an empty mask
	         represents a word that is entirely procedural storage. */
	    if (driven < width && (driven || nex_data->drivers_count == 0)) {
		  char label[64];
		  snprintf(label, sizeof label, "MV_%p", nex);
		  fprintf(vvp_out, "%s .var/mixed %u, %u, \"%s\", %s;\n",
			  label, width, (unsigned)(type == IVL_VT_BOOL),
			  mask, nex_data->net_input);
		  free((char*)nex_data->net_input);
		  nex_data->net_input = strdup(label);
		  nex_data->flags &= ~VVP_NEXUS_DATA_STR;
		  nex_data->flags |= VVP_NEXUS_DATA_MIXED_VAR;
		  free(mask);
		  return;
	    }
	    free(mask);
      }
}

/*
 * Get a cached description of the nexus input, or create one if this
 * nexus has not been cached yet. This is a wrapper for the common
 * case call to draw_net_input_x.
 */
const char*draw_net_input(ivl_nexus_t nex)
{
      struct vvp_nexus_data*nex_data = (struct vvp_nexus_data*)
	    ivl_nexus_get_private(nex);

	/* If this nexus already has a label, then its input is
	   already figured out. Just return the existing label. */
      if (nex_data && nex_data->net_input)
	    return nex_data->net_input;

      if (nex_data == 0) {
	    nex_data = new_nexus_data();
	    ivl_nexus_set_private(nex, nex_data);
      }

      assert(nex_data->net_input == 0);
      draw_net_input_x(nex, nex_data);

      return nex_data->net_input;
}

const char*draw_island_net_input(const ivl_island_t island, ivl_nexus_t nex)
{
      struct vvp_nexus_data*nex_data = (struct vvp_nexus_data*)
	    ivl_nexus_get_private(nex);

	/* If this nexus already has a label, then its input is
	   already figured out. Just return the existing label. */
      if (nex_data && nex_data->island_input) {
	    assert(nex_data->island == island);
	    return nex_data->island_input;
      }

      if (nex_data == 0) {
	    nex_data = new_nexus_data();
	    ivl_nexus_set_private(nex, nex_data);
      }

      assert(nex_data->net_input == 0);
      draw_net_input_x(nex, nex_data);

      assert(nex_data->island == island);
      assert(nex_data->island_input);

      return nex_data->island_input;
}

const char*draw_island_local_input(const ivl_island_t island, ivl_nexus_t nex)
{
      struct vvp_nexus_data*nex_data;

      (void)draw_island_net_input(island, nex);
      nex_data = (struct vvp_nexus_data*)ivl_nexus_get_private(nex);
      assert(nex_data);
      assert(nex_data->island == island);
      assert(nex_data->island_local_input);
      return nex_data->island_local_input;
}

unsigned draw_island_local_drivers(const ivl_island_t island, ivl_nexus_t nex)
{
      struct vvp_nexus_data*nex_data;

      (void)draw_island_net_input(island, nex);
      nex_data = (struct vvp_nexus_data*)ivl_nexus_get_private(nex);
      assert(nex_data);
      assert(nex_data->island == island);
      return nex_data->drivers_count;
}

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

/*
 * This file keeps the table of system/task definitions. This table is
 * built up before the input source file is parsed, and is used by the
 * compiler when %vpi_call statements are encountered.
 */
# include  "vpi_priv.h"
# include  "vthread.h"
# include  "compile.h"
# include  "codes.h"
# include  "schedule.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <iostream>
# include  <cstdio>
# include  <cstdlib>
# include  <cstring>
# include  <cassert>
# include  <climits>
# include  <deque>
# include  <map>
# include  <memory>
# include  <utility>
# include  <vector>
# include  "ivl_alloc.h"

using namespace std;

inline __vpiUserSystf::__vpiUserSystf()
{ }

int __vpiUserSystf::get_type_code(void) const
{ return vpiUserSystf; }


static vpiHandle systask_handle(int type, vpiHandle ref)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);

      switch (type) {
	  case vpiScope:
	    return rfp->scope;

	  case vpiUserSystf:
	      /* Assert that vpiUserDefn is true! */
	    assert(rfp->defn->is_user_defn);
	    return rfp->defn;

	  default:
	    return 0;
      };
}

static int systask_get(int type, vpiHandle ref)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);

      switch (type) {
	    /* This is not the correct way to get this information, but
	     * some of the code that implements the acc and tf routines
	     * use this method so we will keep it in for now. */
	  case vpiTimeUnit:
	    return rfp->scope->time_units;
	  case vpiTimePrecision:
	    return rfp->scope->time_precision;

	  case vpiLineNo:
	    return rfp->lineno;

	  case vpiUserDefn:
	    return rfp->defn->is_user_defn;

	  default:
	    return vpiUndefined;
      }
}

// support getting vpiSize for a system function call
static int sysfunc_get(int type, vpiHandle ref)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);

      switch (type) {
	  case vpiSize:
	    assert(0); // This should be handled by derived classes
	    return 0;

	  case vpiLineNo:
	    return rfp->lineno;

	  case vpiUserDefn:
	    return rfp->defn->is_user_defn;

	  default:
	    return vpiUndefined;
      }
}

/*
 * the get_str function only needs to support vpiName
 */

static char *systask_get_str(int type, vpiHandle ref)
{
      const struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);

      switch (type) {
          case vpiFile:
            assert(rfp->file_idx < file_names.size());
            return simple_set_rbuf_str(file_names[rfp->file_idx]);

          case vpiName:
            return simple_set_rbuf_str(rfp->defn->info.tfname);

          case _vpiDisplayRoles:
            return rfp->display_roles
		  ? simple_set_rbuf_str(rfp->display_roles) : 0;
      }

      return 0;
}

/*
 * the iter function only supports getting an iterator of the
 * arguments. This works equally well for tasks and functions.
 */
static vpiHandle systask_iter(int, vpiHandle ref)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);

      if (rfp->nargs == 0)
	    return 0;

      return vpip_make_iterator(rfp->nargs, rfp->args, false);
}

struct systask_def : public __vpiSysTaskCall {
      virtual int get_type_code(void) const   override { return vpiSysTaskCall; }
      virtual int vpi_get(int code)           override { return systask_get(code, this); }
      virtual char*vpi_get_str(int code)      override { return systask_get_str(code, this); }
      virtual vpiHandle vpi_handle(int code)  override { return systask_handle(code, this); }
      virtual vpiHandle vpi_iterate(int code) override { return systask_iter(code, this); }
};

struct sysfunc_def : public systask_def {
      virtual int get_type_code(void) const override { return vpiSysFuncCall; }
      virtual int vpi_get(int code) override { return sysfunc_get(code, this); }
      virtual void push_return(vthread_t) const { }
};

struct sysfunc_real : public sysfunc_def {
      void push_return(vthread_t thr) const override { vthread_push(thr, return_value()); }
      void vpi_get_value(p_vpi_value val) override { vpip_real_get_value(return_value_, val); }
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      inline double return_value() const { return return_value_; }

    private:
      double return_value_ = 0.0;
};

vpiHandle sysfunc_real::vpi_put_value(p_vpi_value vp, int)
{
      put_value = true;

      return_value_ = 0.0;
      switch (vp->format) {
	  case vpiRealVal:
	    return_value_ = vp->value.real;
	    break;
	  default:
	    fprintf(stderr, "Unsupported format %d.\n", (int)vp->format);
	    assert(0);
      }

      return 0;
}

struct sysfunc_str : public sysfunc_def {
      void push_return(vthread_t thr) const override { vthread_push(thr, return_value()); }
      void vpi_get_value(p_vpi_value val) override { vpip_string_get_value(return_value_, val); }
      int vpi_get(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      inline const std::string& return_value() const { return return_value_; };
      void set_counted_result(const char*value, size_t size)
      {
	    return_value_.assign(value, size);
	    put_value = true;
      }

    private:
      std::string return_value_;
};

extern "C" void vpip_set_counted_string_result(vpiHandle call,
					      const char*value, size_t size)
{
      sysfunc_str*func = dynamic_cast<sysfunc_str*>(call);
      assert(func);
      func->set_counted_result(value, size);
}

int sysfunc_str::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return return_value_.size();

	  case vpiLineNo:
	    return lineno;

	  case vpiUserDefn:
	    return defn->is_user_defn;

	  default:
	    return vpiUndefined;
      }
}

vpiHandle sysfunc_str::vpi_put_value(p_vpi_value vp, int)
{
      put_value = true;

      switch (vp->format) {
	  case vpiStringVal:
	    return_value_ = std::string(vp->value.str);
	    break;
	  default:
	    fprintf(stderr, "Unsupported format %d.\n", (int)vp->format);
	    assert(0);
      }

      return 0;
}

class sysfunc_vec4 : public sysfunc_def {
    public:
      explicit inline sysfunc_vec4(unsigned wid): return_value_(wid, BIT4_X) { }
      void push_return(vthread_t thr) const override { vthread_push(thr, return_value()); }
      void vpi_get_value(p_vpi_value val) override
      { vpip_vec4_get_value(return_value_, return_value_.size(), true, val); }
      int vpi_get(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      inline const vvp_vector4_t& return_value() const { return return_value_; }

    private:
      vpiHandle put_value_scalar_(p_vpi_value vp);
      vpiHandle put_value_int_(p_vpi_value vp);
      vpiHandle put_value_string_(p_vpi_value vp);
      vpiHandle put_value_vector_(p_vpi_value vp);
      vpiHandle put_value_time_(p_vpi_value vp);

      vvp_vector4_t return_value_;
};

int sysfunc_vec4::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return return_value_.size();

	  case vpiLineNo:
	    return lineno;

	  case vpiUserDefn:
	    return defn->is_user_defn;

	  default:
	    return vpiUndefined;
      }
}

vpiHandle sysfunc_vec4::put_value_scalar_(const p_vpi_value vp)
{
      switch (vp->value.scalar) {
	  case vpi0:
	    return_value_.set_bit(0, BIT4_0);
	    break;
	  case vpi1:
	    return_value_.set_bit(0, BIT4_1);
	    break;
	  case vpiX:
	    return_value_.set_bit(0, BIT4_X);
	    break;
	  case vpiZ:
	    return_value_.set_bit(0, BIT4_Z);
	    break;
	  default:
	    fprintf(stderr, "Unsupported value %d.\n", (int)vp->value.scalar);
	    assert(0);
      }
      return 0;
}

vpiHandle sysfunc_vec4::put_value_int_(p_vpi_value vp)
{
      long tmp = vp->value.integer;
      unsigned width = return_value_.size();
      for (unsigned idx = 0 ;  idx < width ;  idx += 1) {
	    return_value_.set_bit(idx, (tmp&1)? BIT4_1 : BIT4_0);
	    tmp >>= 1;
      }

      return 0;
}

vpiHandle sysfunc_vec4::put_value_string_(p_vpi_value vp)
{
      size_t slen = strlen(vp->value.str);
      unsigned wid = return_value_.size();

      for (unsigned idx = 0 ; idx < wid ; idx += 1) {
	    unsigned cidx = idx / 8;
	      // If wider then the string, then pad with zero.
	    if (cidx >= slen) {
		  return_value_.set_bit(idx, BIT4_0);
		  continue;
	    }

	      // Put the end of the string in the LSB of the vector
	    char use_char = vp->value.str[slen - 1 - cidx];

	    if ((use_char >> (idx % 8)) & 1)
		  return_value_.set_bit(idx, BIT4_1);
	    else
		  return_value_.set_bit(idx, BIT4_0);
      }
      return 0;
}

vpiHandle sysfunc_vec4::put_value_vector_(p_vpi_value vp)
{
      unsigned width = return_value_.size();
      for (unsigned idx = 0 ; idx < width ; idx += 1) {
	    unsigned word = idx / 32;
	    unsigned bidx = idx % 32;

	    unsigned long aval = vp->value.vector[word].aval >> bidx;
	    unsigned long bval = vp->value.vector[word].bval >> bidx;

	    int bit = (aval&1) | ((bval<<1)&2);
	    vvp_bit4_t bit4;

	    switch (bit) {
		case 0:
		  bit4 = BIT4_0;
		  break;
		case 1:
		  bit4 = BIT4_1;
		  break;
		case 2:
		  bit4 = BIT4_Z;
		  break;
		case 3:
		  bit4 = BIT4_X;
		  break;
		default:
		  assert(0);
		  bit4 = BIT4_X;
		  break;
	    }
	    return_value_.set_bit(idx, bit4);
      }
      return 0;
}

vpiHandle sysfunc_vec4::put_value_time_(p_vpi_value vp)
{
      unsigned width = return_value_.size();
      long tmp = 0;
      for (unsigned idx = 0 ; idx < width ; idx += 1) {
	    if (idx == 0)
		  tmp = vp->value.time->low;
	    else if (idx == 32)
		  tmp = vp->value.time->high;
	    else if (idx == 64)
		  tmp = 0;

	    return_value_.set_bit(idx, (tmp&1)? BIT4_1 : BIT4_0);
	    tmp >>= 1;
      }
      return 0;
}

vpiHandle sysfunc_vec4::vpi_put_value(p_vpi_value vp, int)
{
      put_value = true;

      switch (vp->format) {
	  case vpiScalarVal:
	    return put_value_scalar_(vp);
	  case vpiIntVal:
	    return put_value_int_(vp);
	  case vpiStringVal:
	    return put_value_string_(vp);
	  case vpiVectorVal:
	    return put_value_vector_(vp);
	  case vpiTimeVal:
	    return put_value_time_(vp);
	  default:
	    fprintf(stderr, "Unsupported format %d setting sysfunc vec4 value.\n", (int)vp->format);
	    assert(0);
      }

      return 0;
}

struct sysfunc_4net : public sysfunc_def {
      explicit inline sysfunc_4net(unsigned wid) : vwid_(wid), return_value_(wid, BIT4_X) { }
      void vpi_get_value(p_vpi_value val) override
      { vpip_vec4_get_value(return_value_, vwid_, true, val); }
      int vpi_get(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;

    private:
      unsigned vwid_;
      vvp_vector4_t return_value_;
};

// support getting vpiSize for a system function call
int sysfunc_4net::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return vwid_;

	  case vpiLineNo:
	    return lineno;

	  case vpiUserDefn:
	    return defn->is_user_defn;

	  default:
	    return vpiUndefined;
      }
}

vpiHandle sysfunc_4net::vpi_put_value(p_vpi_value vp, int)
{
      put_value = true;

      vvp_vector4_t val (vwid_);

      switch (vp->format) {

          case vpiScalarVal: {
	        switch(vp->value.scalar) {
		      case vpi0:
			val.set_bit(0, BIT4_0);
                        break;
		      case vpi1:
                        val.set_bit(0, BIT4_1);
                        break;
		      case vpiX:
                        val.set_bit(0, BIT4_X);
                        break;
		      case vpiZ:
                        val.set_bit(0, BIT4_Z);
                        break;
		      default:
                        fprintf(stderr, "Unsupported bit value %d.\n",
                                (int)vp->value.scalar);
                        assert(0);
                }
		break;
          }

	  case vpiIntVal: {
		long tmp = vp->value.integer;
		for (unsigned idx = 0 ;  idx < vwid_ ;  idx += 1) {
		      val.set_bit(idx, (tmp&1)? BIT4_1 : BIT4_0);
		      tmp >>= 1;
		}
		break;
	  }

          case vpiTimeVal: {
                unsigned long tmp = vp->value.time->low;
                for (unsigned idx = 0 ;  idx < vwid_ ;  idx += 1) {
                      val.set_bit(idx, (tmp&1)? BIT4_1 : BIT4_0);

                      if (idx == 31)
                            tmp = vp->value.time->high;
                      else
                            tmp >>= 1;
                }
                break;
          }

	  case vpiVectorVal:

	    for (unsigned wdx = 0 ;  wdx < vwid_ ;  wdx += 32) {
		  unsigned word = wdx / 32;
		  unsigned long aval = vp->value.vector[word].aval;
		  unsigned long bval = vp->value.vector[word].bval;

		  for (unsigned idx = 0 ;  (wdx+idx) < vwid_ && idx < 32;
		       idx += 1) {
			int bit = (aval&1) | ((bval<<1)&2);
			vvp_bit4_t bit4;

			switch (bit) {
			    case 0:
			      bit4 = BIT4_0;
			      break;
			    case 1:
			      bit4 = BIT4_1;
			      break;
			    case 2:
			      bit4 = BIT4_Z;
			      break;
			    case 3:
			      bit4 = BIT4_X;
			      break;
			    default:
			      bit4 = BIT4_X;
			      fprintf(stderr, "Unsupported bit value %d.\n",
			              bit);
			      assert(0);
			}
			val.set_bit(wdx+idx, bit4);

			aval >>= 1;
			bval >>= 1;
		  }
	    }
	    break;

	  default:
	    fprintf(stderr, "XXXX format=%d, vwid_=%u\n", (int)vp->format, vwid_);
	    assert(0);
      }

      return_value_ = val;
      fnet->send_vec4(val, vthread_get_wt_context());
      return 0;
}

struct sysfunc_rnet : public sysfunc_def {
      void vpi_get_value(p_vpi_value val) override { vpip_real_get_value(return_value_, val); }
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;

    private:
      double return_value_ = 0.0;
};

vpiHandle sysfunc_rnet::vpi_put_value(p_vpi_value vp, int)
{
      put_value = true;

      double value;
      switch (vp->format) {

	  case vpiRealVal:
	    value = vp->value.real;
	    break;

	  default:
	    value = 0.0;
	    fprintf(stderr, "Unsupported format %d.\n", (int)vp->format);
	    assert(0);
      }

      fnet->send_real(value, vthread_get_wt_context());
      return_value_ = value;

      return 0;
}

struct sysfunc_no : public sysfunc_def {
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
};

vpiHandle sysfunc_no::vpi_put_value(p_vpi_value, int)
{
      return 0;
}


  /* **** Manipulate the internal data structures. **** */

/*
 * We keep a table of all the __vpiUserSystf objects that are created
 * so that the user can iterate over them. The def_table is an array
 * of pointers to __vpiUserSystf objects. This table can be searched
 * by name using the vpi_find_systf function, and they can be
 * collected into an iterator using the vpip_make_systf_iterator function.
 */
static struct __vpiUserSystf**def_table = 0;
static unsigned def_count = 0;

static struct __vpiUserSystf* allocate_def(void)
{
      if (def_table == 0) {
	    def_table = static_cast<struct __vpiUserSystf**>
	                (malloc(sizeof(struct __vpiUserSystf*)));

	    def_table[0] = new __vpiUserSystf;

	    def_count = 1;
	    return def_table[0];
      }

      def_table = static_cast<struct __vpiUserSystf**>
                  (realloc(def_table,
                   (def_count+1)*sizeof(struct __vpiUserSystf*)));

      def_table[def_count] = new __vpiUserSystf;

      return def_table[def_count++];
}

#ifdef CHECK_WITH_VALGRIND
void def_table_delete(void)
{
      for (unsigned idx = 0; idx < def_count; idx += 1) {
	    free(const_cast<char *>(def_table[idx]->info.tfname));
	    delete def_table[idx];
      }
      free(def_table);
      def_table = 0;
      def_count = 0;
}
#endif

class __vpiSystfIterator : public __vpiIteratorBase {
    public:
      explicit __vpiSystfIterator(unsigned idx);
      vpiHandle vpi_index(int idx) override;
      free_object_fun_t free_object_fun(void) override;

      unsigned next;
};

static vpiHandle systf_iterator_scan(vpiHandle ref, int)
{
      __vpiSystfIterator*obj = dynamic_cast<__vpiSystfIterator*>(ref);

      if (obj->next >= def_count) {
	    vpi_free_object(ref);
	    return 0;
      }

      unsigned use_index = obj->next;
      while (!def_table[use_index]->is_user_defn) {
	    obj->next += 1;
	    use_index = obj->next;
	    if (obj->next >= def_count) {
		  vpi_free_object(ref);
		  return 0;
	    }
      }
      obj->next += 1;
      return def_table[use_index];
}

static int systf_iterator_free_object(vpiHandle ref)
{
      __vpiSystfIterator*obj = dynamic_cast<__vpiSystfIterator*>(ref);
      delete obj;
      return 1;
}

inline __vpiSystfIterator::__vpiSystfIterator(unsigned idx)
{ next = idx; }

vpiHandle __vpiSystfIterator::vpi_index(int idx)
{ return systf_iterator_scan(this, idx); }

__vpiHandle::free_object_fun_t __vpiSystfIterator::free_object_fun(void)
{ return &systf_iterator_free_object; }

vpiHandle vpip_make_systf_iterator(void)
{
	/* Check to see if there are any user defined functions. */
      bool have_user_defn = false;
      unsigned idx;
      for (idx = 0; idx < def_count; idx += 1) {
	    if (def_table[idx]->is_user_defn) {
		  have_user_defn = true;
		  break;
	    }
      }
      if (!have_user_defn) return 0;

      __vpiSystfIterator*res = new __vpiSystfIterator(idx);
      res->next = idx;
      return res;
}

struct __vpiUserSystf* vpip_find_systf(const char*name)
{
      for (unsigned idx = 0 ;  idx < def_count ;  idx += 1)
	    if (strcmp(def_table[idx]->info.tfname, name) == 0)
		  return def_table[idx];

      return 0;
}

void vpip_make_systf_system_defined(vpiHandle ref)
{
      assert(ref);
      struct __vpiUserSystf*obj = dynamic_cast<__vpiUserSystf*>(ref);
      assert(obj);
      obj->is_user_defn = false;
}

/*
 * To get better error message we need to cache the vpi_call fail
 * information so that we can print the file name.
 */
enum vpi_call_error_type {VPI_CALL_NO_DEF, VPI_CALL_TASK_AS_FUNC,
                          VPI_CALL_FUNC_AS_TASK, VPI_CALL_FUNC_AS_TASK_WARN};
typedef struct vpi_call_error {
      vpi_call_error_type type;
      char *name;
      long file_idx;
      long lineno;
} vpi_call_error_s, *vpi_call_error_p;

static vpi_call_error_p vpi_call_error_lst = NULL;
static unsigned vpi_call_error_num = 0;

static void add_vpi_call_error(vpi_call_error_type type, const char *name,
                               long file_idx, long lineno)
{
      vpi_call_error_lst = static_cast<vpi_call_error_p>
                           (realloc(vpi_call_error_lst,
                                    (vpi_call_error_num + 1) *
                                    sizeof(vpi_call_error_s)));
      vpi_call_error_lst[vpi_call_error_num].type = type;
      vpi_call_error_lst[vpi_call_error_num].name = strdup(name);
      vpi_call_error_lst[vpi_call_error_num].file_idx = file_idx;
      vpi_call_error_lst[vpi_call_error_num].lineno = lineno;
      vpi_call_error_num += 1;
}

static bool suppress_func_as_task_warn(const char*name)
{
      /* UVM frequently uses $cast in task form to test conversion
       * success while intentionally discarding the return value.
       * IEEE 1800 also explicitly permits $system and (in 2023)
       * $stacktrace as tasks. */
      return (name && (strcmp(name, "$cast") == 0 ||
                       strcmp(name, "$system") == 0 ||
                       strcmp(name, "$stacktrace") == 0));
}

void print_vpi_call_errors()
{
      for (unsigned idx = 0; idx < vpi_call_error_num; idx += 1) {
	    switch (vpi_call_error_lst[idx].type) {
		case VPI_CALL_NO_DEF:
		  fprintf(stderr, "%s:%d: Error: System task/function %s() is "
		                  "not defined by any module.\n",
		                  file_names[vpi_call_error_lst[idx].file_idx],
		                  (int)vpi_call_error_lst[idx].lineno,
		                  vpi_call_error_lst[idx].name);
		  break;
		case VPI_CALL_TASK_AS_FUNC:
		  fprintf(stderr, "%s:%d: Error: %s() is a system task, it "
			          "cannot be called as a function.\n",
		                  file_names[vpi_call_error_lst[idx].file_idx],
		                  (int)vpi_call_error_lst[idx].lineno,
		                  vpi_call_error_lst[idx].name);
		  break;
		case VPI_CALL_FUNC_AS_TASK:
		  fprintf(stderr, "%s:%d: Error: %s() is a system function, it "
			          "cannot be called as a task.\n",
		                  file_names[vpi_call_error_lst[idx].file_idx],
		                  (int)vpi_call_error_lst[idx].lineno,
		                  vpi_call_error_lst[idx].name);
		  break;
		case VPI_CALL_FUNC_AS_TASK_WARN:
                 fprintf(stderr, "%s:%d: Warning: Calling system function "
                                 "%s() as a task.\n",
		                  file_names[vpi_call_error_lst[idx].file_idx],
		                  (int)vpi_call_error_lst[idx].lineno,
		                  vpi_call_error_lst[idx].name);
                 fprintf(stderr, "%s:%d:          The functions return "
                                 "value will be ignored.\n",
                                 file_names[vpi_call_error_lst[idx].file_idx],
                                 (int)vpi_call_error_lst[idx].lineno);
		  break;
	    }
	    free(vpi_call_error_lst[idx].name);
      }
      free(vpi_call_error_lst);
      fflush(stderr);
}

#ifdef CHECK_WITH_VALGRIND
static void cleanup_vpi_call_args(unsigned argc, vpiHandle*argv)
{
      if (argc) {
	      /* Since this is just being used to cleanup the arguments a
	       * system task definition can be used. */
	    struct __vpiSysTaskCall*obj = new systask_def;
	    obj->nargs = argc;
	    obj->args  = argv;
	    vpi_call_delete(obj);
      }
}
#endif

/*
 * A vpi_call is actually built up into a vpiSysTaskCall VPI object
 * that refers back to the vpiUserSystf VPI object that is the
 * definition. So this function is called by the compiler when a
 * %vpi_call statement is encountered. Create here a vpiHandle that
 * describes the call, and return it. The %vpi_call instruction will
 * store this handle for when it is executed.
 */
vpiHandle vpip_build_vpi_call(const char*name, int val_code, unsigned return_width,
			      vvp_net_t*fnet,
			      bool func_as_task_err, bool func_as_task_warn,
			      unsigned argc, vpiHandle*argv,
			      unsigned vec4_stack, unsigned real_stack,
			      unsigned string_stack, unsigned object_stack,
			      long file_idx, long lineno, const char*display_roles)
{
      assert(!(func_as_task_err && func_as_task_warn));

      struct __vpiUserSystf*defn = vpip_find_systf(name);
      if (defn == 0) {
	    add_vpi_call_error(VPI_CALL_NO_DEF, name, file_idx, lineno);
#ifdef CHECK_WITH_VALGRIND
	    cleanup_vpi_call_args(argc, argv);
#endif
	    return 0;
      }

	/* Built-in VPI callbacks use blank string arguments as internal
	 * placeholders (for example, $monitor's optional format argument).
	 * Keep that legacy representation inside the built-ins; user-registered
	 * system tasks and functions receive the IEEE vpiNullOp expression. */
      if (!defn->is_user_defn) {
	    for (unsigned idx = 0; idx < argc; idx += 1) {
		  if (dynamic_cast<__vpiNullOp*>(argv[idx])) {
			delete dynamic_cast<__vpiNullOp*>(argv[idx]);
			argv[idx] = vpip_make_string_const(strdup(" "));
		  }
	    }
      }

      switch (defn->info.type) {
	  case vpiSysTask:
	    if (val_code != 0 || fnet != 0) {
		  add_vpi_call_error(VPI_CALL_TASK_AS_FUNC, name, file_idx,
		                     lineno);
#ifdef CHECK_WITH_VALGRIND
		  cleanup_vpi_call_args(argc, argv);
#endif
		  return 0;
	    }
	    break;

	  case vpiSysFunc:
	    if (val_code == 0 && fnet == 0) {
		  if (func_as_task_err) {
			add_vpi_call_error(VPI_CALL_FUNC_AS_TASK,
			                   name, file_idx, lineno);
#ifdef CHECK_WITH_VALGRIND
			cleanup_vpi_call_args(argc, argv);
#endif
			return 0;
		  } else if (func_as_task_warn &&
		             !suppress_func_as_task_warn(name)) {
			add_vpi_call_error(VPI_CALL_FUNC_AS_TASK_WARN,
			                   name, file_idx, lineno);
		  }
	    }
	    break;

	  default:
	    fprintf(stderr, "Unsupported vpi_call type %d.\n",
	                    (int)defn->info.type);
	    assert(0);
      }

      struct __vpiSysTaskCall*obj = 0;

      switch (defn->info.type) {
	  case vpiSysTask:
	    obj = new systask_def;
	    break;

	  case vpiSysFunc:
	    if (fnet && val_code == -vpiRealVal) {
		  obj = new sysfunc_rnet;

	    } else if (fnet && val_code == -vpiVectorVal) {
		  obj = new sysfunc_4net(return_width);

	    } else if (val_code == -vpiRealVal) {
		  obj = new sysfunc_real;

	    } else if (val_code == -vpiVectorVal) {
		  obj = new sysfunc_vec4(return_width);

	    } else if (val_code == -vpiStringVal) {
		  obj = new sysfunc_str;

           } else if (val_code == 0 && fnet == 0) {
		  obj = new sysfunc_no;

	    } else {
		  fprintf(stderr, "XXXX fnet=%p, val_code=%d\n", fnet, val_code);
		  assert(0);
	    }
	    break;
      }

      obj->scope = vpip_peek_current_scope();
      obj->defn  = defn;
      obj->nargs = argc;
      obj->args  = argv;
      obj->vec4_stack = vec4_stack;
      obj->real_stack = real_stack;
      obj->string_stack = string_stack;
      obj->object_stack = object_stack;
      obj->fnet  = fnet;
      obj->file_idx  = (unsigned) file_idx;
      obj->lineno   = (unsigned) lineno;
      obj->display_roles = display_roles && display_roles[0]
	    ? strdup(display_roles) : 0;
      obj->userdata  = 0;
      obj->put_value = false;

      compile_compiletf(obj);

      return obj;
}

#ifdef CHECK_WITH_VALGRIND
void vpi_call_delete(vpiHandle item)
{
      struct __vpiSysTaskCall*obj = dynamic_cast<__vpiSysTaskCall*>(item);
	/* The object can be NULL if there was an error. */
      if (!obj) return;
      for (unsigned arg = 0; arg < obj->nargs; arg += 1) {
	    if (vpip_delete_positional_element(obj->args[arg]))
		  continue;
	    switch (obj->args[arg]->get_type_code()) {
		case vpiConstant:
		  switch (vpi_get(_vpiFromThr, obj->args[arg])) {
		      case _vpiNoThr:
			constant_delete(obj->args[arg]);
			break;
		      case _vpiString:
			thread_string_delete(obj->args[arg]);
			break;
		      case _vpiVThr:
			thread_vthr_delete(obj->args[arg]);
			break;
		      case _vpiWord:
			thread_word_delete(obj->args[arg]);
			break;
		      default:
			assert(0);
		  }
		  break;
		case vpiOperation:
		  delete dynamic_cast<__vpiNullOp*>(obj->args[arg]);
		  break;
		case vpiClassVar:
		case vpiVirtualInterfaceVar:
		  switch (vpi_get(_vpiFromThr, obj->args[arg])) {
		      case _vpiObj:
			thread_object_delete(obj->args[arg]);
			break;
		      default:
			break;
		  }
		  break;
		case vpiMemoryWord:
		  switch (vpi_get(_vpiFromThr, obj->args[arg])) {
		      case _vpi_at_A:
			A_delete(obj->args[arg]);
			break;
		  }
		  break;
		case vpiBitSelect:
		case vpiPartSelect:
		case vpiIndexedPartSelect:
		  switch (vpi_get(_vpiFromThr, obj->args[arg])) {
		      case _vpi_at_PV:
			PV_delete(obj->args[arg]);
			break;
		      case _vpi_at_APV:
			APV_delete(obj->args[arg]);
			break;
		  }
		  break;
	    }
      }
      free(obj->args);
      delete obj;
}
#endif

/*
 * This function is used by the %vpi_call instruction to actually
 * place the call to the system task/function. For now, only support
 * calls to system tasks.
 */

vthread_t vpip_current_vthread;
vthread_t vpip_lazy_callback_vthread;

static bool system_verilog_mode = false;

void compile_systemverilog_mode(void)
{
      system_verilog_mode = true;
}

extern "C" int vpip_is_system_verilog_mode(void)
{
      return system_verilog_mode;
}

extern "C" int vpip_systf_call_returns_string(void)
{
      return vpip_cur_task
	&& dynamic_cast<sysfunc_str*>(vpip_cur_task) != 0;
}

/*
 * A lazily evaluated system task/function argument (IEEE 1800-2023 36.10.3,
 * 37.42 detail 7, 37.59). The compiler emits one .vpi_expr record per
 * expression node of an argument to a system task or function that Icarus's
 * own modules do not provide. The record carries the node's vpiType,
 * vpiOpType, size, decompiled text, operands and its own evaluation code: no
 * value exists until an application asks for one, and each request
 * evaluates the expression again.
 */
# define IEEE_vpiDecompile 54
# define IEEE_vpiOperand 97

class __vpiLazyExpr : public __vpiHandle {
    public:
      __vpiLazyExpr(int type, int op_type, unsigned width, char kind,
		    bool signed_flag, char*decompile, unsigned nops,
		    vpiHandle*ops, bool alias_operand)
      : type_(type), op_type_(op_type), width_(width), kind_(kind),
	signed_(signed_flag), decompile_(decompile), nops_(nops), ops_(ops),
	scope_(vpip_peek_current_scope()), alias_operand_(alias_operand),
	typespec_slot_(nullptr)
      { thunk_.cptr = 0; }

      int get_type_code(void) const override { return type_; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value vp) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      vpiHandle select_array_word() const;

      int type_, op_type_;
      unsigned width_;
      char kind_;
      bool signed_;
      char*decompile_;
      unsigned nops_;
      vpiHandle*ops_;
      __vpiScope*scope_;
      bool alias_operand_;
	/* Resolved in place after parameter labels are bound. */
      vpiHandle*typespec_slot_;
	/* The evaluation code; thunk_.cptr is resolved like a jump target. */
      struct vvp_code_s thunk_;
};

static int lazy_int_value_(vpiHandle h)
{
      s_vpi_value val;
      if (!h) return vpiUndefined;
      val.format = vpiVectorVal;
      h->vpi_get_value(&val);
      if (val.format == vpiVectorVal) {
	    int words = (h->vpi_get(vpiSize) - 1) / 32 + 1;
	    for (int idx = 0; idx < words; idx += 1)
		  if (val.value.vector[idx].bval != 0) return vpiUndefined;
      }
      val.format = vpiIntVal;
      h->vpi_get_value(&val);
      if (val.format != vpiIntVal) return vpiUndefined;
      return val.value.integer;
}

static bool lazy_key_string_(vpiHandle h, std::string&out)
{
      if (!h) return false;
      if (h->get_type_code() != vpiStringVar
	  && (h->get_type_code() != vpiConstant
	      || h->vpi_get(vpiConstType) != vpiStringConst))
	    return false;
      s_vpi_value val;
      val.format = vpiStringVal;
      h->vpi_get_value(&val);
      if (val.format != vpiStringVal || !val.value.str) return false;
      out = val.value.str;
      return true;
}

int __vpiLazyExpr::vpi_get(int code)
{
      bool packed_bit = type_ == vpiBitSelect && nops_ > 2;
      bool packed_part = type_ == vpiPartSelect && nops_ > 3;
      bool bit = type_ == vpiBitSelect && (nops_ == 2 || packed_bit);
      bool part = type_ == vpiPartSelect && (nops_ == 3 || packed_part);
      bool word = type_ == vpiMemoryWord && nops_ >= 2;
      bool member_index = type_ == vpiMember && nops_ > 1;
      switch (code) {
	  case vpiOpType:
	    return type_ == vpiOperation ? op_type_ : vpiUndefined;
	  case vpiIndexedPartSelectType:
	    return type_ == vpiIndexedPartSelect && nops_ == 3
		  ? op_type_ : vpiUndefined;
	  case vpiSize:
	    return (int)width_;
	  case vpiSigned:
	    return signed_;
	  case vpiIndex:
	    if (word) {
		  std::string key;
		  if (lazy_key_string_(ops_[1], key)) return vpiUndefined;
		  return lazy_int_value_(ops_[1]);
	    }
	    if (member_index) return lazy_int_value_(ops_[1]);
	    return bit ? lazy_int_value_(ops_[1]) : vpiUndefined;
	  case vpiLeftRange:
	    return part ? lazy_int_value_(ops_[1]) : vpiUndefined;
	  case vpiRightRange:
	    return part ? lazy_int_value_(ops_[2]) : vpiUndefined;
	  case vpiConstantSelect:
	    if (alias_operand_ && (type_ == vpiPartSelect
				   || type_ == vpiIndexedPartSelect))
		  return 1;
	    if (word || member_index)
		  return nops_ > 1 && ops_[1]
			&& ops_[1]->get_type_code() == vpiConstant;
	    return (bit || part) && ops_[1]
		  && !dynamic_cast<__vpiLazyExpr*>(ops_[1]);
	  case vpiAutomatic:
	    if (word && ops_[0]) return ops_[0]->vpi_get(code);
	    return vpiUndefined;
	  default:
	    return vpiUndefined;
      }
}

/* The source name of a lazy member, function or system-function call is
   the final identifier of its decompiled text, without the call
   arguments. */
static std::string lazy_expr_name_(const char*text)
{
      std::string name = text ? text : "";
      size_t open = name.find('(');
      size_t dot, bracket;
      if (open != std::string::npos) name.erase(open);
      dot = name.rfind('.');
      if (dot != std::string::npos) name.erase(0, dot + 1);
      bracket = name.find('[');
      if (bracket != std::string::npos) name.erase(bracket);
      return name;
}

char* __vpiLazyExpr::vpi_get_str(int code)
{
      if (code == IEEE_vpiDecompile) return simple_set_rbuf_str(decompile_);
      if ((type_ == vpiMember || type_ == vpiSysFuncCall
	   || type_ == vpiFuncCall) && code == vpiName) {
	    std::string name = lazy_expr_name_(decompile_);
	    return simple_set_rbuf_str(name.c_str());
      }
      if (type_ == vpiMemoryWord
	  && (code == vpiName || code == vpiFullName)) {
	    std::string key;
	    if (nops_ > 1 && lazy_key_string_(ops_[1], key))
		  return simple_set_rbuf_str(key.c_str());
	    std::string parent;
	    if (nops_ && ops_[0]) {
		  char*p = ops_[0]->vpi_get_str(code);
		  if (p) parent = p;
	    }
	    int idx = nops_ > 1 ? lazy_int_value_(ops_[1]) : vpiUndefined;
	    char suffix[64];
	    if (idx == vpiUndefined) strcpy(suffix, "x");
	    else snprintf(suffix, sizeof suffix, "%d", idx);
	    std::string name = parent + "[" + suffix + "]";
	    return simple_set_rbuf_str(name.c_str());
      }
      return 0;
}

vpiHandle __vpiLazyExpr::select_array_word() const
{
      if ((type_ == vpiBitSelect && nops_ == 2)
	  || (type_ == vpiPartSelect && nops_ == 3))
	    return vpip_array_word_handle(ops_[0]);
      return nullptr;
}

static vpiHandle lazy_event_base_handle_(__vpiScope*scope,
					 const char*decompile)
{
      if (!scope || !decompile) return 0;
      std::string text(decompile);
      size_t dot = text.rfind('.');
      if (dot == std::string::npos) return 0;
      std::string base = text.substr(0, dot);
      size_t end = text.find('.', dot + 1);
      if (end != std::string::npos) return 0;
      if (base.find('.') != std::string::npos
	  || base.find('[') != std::string::npos)
	    return 0;
      const char*scope_name = ::vpi_get_str(vpiFullName, scope);
      if (!scope_name) return 0;
      std::string path(scope_name);
      for (;;) {
	    std::string full = path + "." + base;
	    if (vpiHandle found = vpi_handle_by_name(full.c_str(), 0))
		  return found;
	    size_t cut = path.rfind('.');
	    if (cut == std::string::npos) break;
	    path.erase(cut);
      }
      return 0;
}

vpiHandle __vpiLazyExpr::vpi_handle(int code)
{
	/* A select carries its parent signal, then its declared index or
	   bounds. An indexed part-select carries the source base and width
	   expressions instead (37.59). */
      bool packed_bit = type_ == vpiBitSelect && nops_ > 2;
      bool packed_part = type_ == vpiPartSelect && nops_ > 3;
      bool bit = type_ == vpiBitSelect && (nops_ == 2 || packed_bit);
      bool part = type_ == vpiPartSelect && (nops_ == 3 || packed_part);
      bool indexed = type_ == vpiIndexedPartSelect && nops_ == 3;
      bool word = type_ == vpiMemoryWord && nops_ >= 2;
      bool member_index = type_ == vpiMember && nops_ > 1;
      switch (code) {
	  case vpiScope:
	    return scope_;
	  case vpiParent:
	    if (type_ == vpiMember
		|| (type_ == vpiFuncCall && op_type_ == 1))
	      return nops_ ? vpip_wrap_refobj(ops_[0])
			: lazy_event_base_handle_(scope_, decompile_);
	    if (word) return vpip_wrap_refobj(ops_[0]);
	    if (vpiHandle word = select_array_word()) return word;
	    if (packed_bit || packed_part) {
		  vpiHandle parent = ops_[0];
		  unsigned first = packed_part ? 3 : 2;
		  for (unsigned idx = first; idx < nops_; idx += 1) {
			__vpiSignal*sig = dynamic_cast<__vpiSignal*>(parent);
			if (!sig) return 0;
			parent = sig->get_index(lazy_int_value_(ops_[idx]));
			if (!parent) return 0;
		  }
		  return parent;
	    }
	    return bit || part || indexed ? ops_[0] : 0;
	  case vpiIndex:
	    if (word || member_index) return nops_ > 1 ? ops_[1] : 0;
	    return bit ? ops_[1] : 0;
	  case vpiLeftRange:
	    return part ? ops_[1] : 0;
	  case vpiRightRange:
	    return part ? ops_[2] : 0;
	  case vpiBaseExpr:
	    return indexed ? ops_[1] : 0;
	  case vpiWidthExpr:
	    return indexed ? ops_[2] : 0;
	  case vpiTypespec:
	    return type_ == vpiOperation && op_type_ == vpiCastOp
		  && typespec_slot_ ? *typespec_slot_ : 0;
	  case vpiPrefix:
	    if (type_ == vpiMember || op_type_ == 1)
	      return nops_ ? vpip_wrap_refobj(ops_[0])
			: lazy_event_base_handle_(scope_, decompile_);
	    if (word) return vpip_wrap_refobj(ops_[0]);
	    return 0;
	  default:
	    return 0;
      }
}

bool vpip_lazy_expr_operands(vpiHandle ref, unsigned&nops, vpiHandle*&ops)
{
      __vpiLazyExpr*obj = dynamic_cast<__vpiLazyExpr*>(ref);
      if (!obj || obj->type_ != vpiOperation) return false;
      nops = obj->nops_;
      ops = obj->ops_;
      return true;
}

bool vpip_lazy_expr_ready(vpiHandle ref)
{
      __vpiLazyExpr*obj = dynamic_cast<__vpiLazyExpr*>(ref);
      if (!obj || !obj->thunk_.cptr || obj->thunk_.cptr == codespace_null())
            return false;
      if (obj->type_ != vpiOperation && obj->type_ != vpiMember
	  && obj->type_ != vpiMemoryWord) return true;
      if (obj->nops_ && !obj->ops_) return false;
      for (unsigned idx = 0; idx < obj->nops_; ++idx) {
            vpiHandle child = obj->ops_[idx];
            if (!child) return false;
            if (dynamic_cast<__vpiLazyExpr*>(child)
                && !vpip_lazy_expr_ready(child))
                  return false;
      }
      return true;
}

vpiHandle __vpiLazyExpr::vpi_iterate(int code)
{
      if (type_ == vpiFuncCall || type_ == vpiSysFuncCall) {
	    if (code != IEEE_vpiOperand && code != vpiArgument) return 0;
	    unsigned first = op_type_ == 1 && nops_ ? 1 : 0;
	    if (nops_ <= first) return 0;
	    return vpip_make_iterator(nops_ - first, ops_ + first, false);
      }
      if (type_ == vpiMemoryWord && code == vpiIndex && nops_ > 1 && ops_[1]) {
	    vpiHandle*args = (vpiHandle*)malloc(sizeof(vpiHandle));
	    args[0] = ops_[1];
	    return vpip_make_iterator(1, args, true);
      }
      if (code != IEEE_vpiOperand || type_ != vpiOperation || nops_ == 0)
	    return 0;
      return vpip_make_iterator(nops_, ops_, false);
}

/* A value that cannot be computed yet reads as the stack argument it
   replaces did: all X for a vector, 0.0 for a real, "" for a string. */
static void lazy_placeholder_(char kind, unsigned width, bool signed_flag,
			      p_vpi_value vp)
{
      switch (kind) {
	  case 'o':
	    vp->format = vpiSuppressVal;
	    break;
	  case 'r':
	    vpip_real_get_value(0.0, vp);
	    break;
	  case 's':
	    vpip_string_get_value(std::string(), vp);
	    break;
	  default:
	    vpip_vec4_get_value(vvp_vector4_t(width, BIT4_X), width,
				signed_flag, vp);
	    break;
      }
}

void __vpiLazyExpr::vpi_get_value(p_vpi_value vp)
{
	/* compiletf runs before simulation: there is nothing to evaluate. */
      if (vpi_mode_flag == VPI_MODE_COMPILETF || !thunk_.cptr) {
	    lazy_placeholder_(kind_, width_, signed_, vp);
	    return;
      }
	/* Inside calltf the calling thread lends its automatic contexts. A
	   callback outside the call reaches static storage only. */
      vthread_t caller = vpi_mode_flag == VPI_MODE_CALLTF
	    ? vpip_current_vthread : vpip_lazy_callback_vthread;
	/* A constant select of a static word can run in its lexical scope
	   even after an enclosing automatic task has returned. */
      vpiHandle word = select_array_word();
      bool static_word = word && !word->vpi_get(vpiAutomatic);
      if (static_word) caller = nullptr;
	/* The expression may itself call system tasks and functions. */
      vpi_mode_t saved_mode = vpi_mode_flag;
      __vpiSysTaskCall*saved_task = vpip_cur_task;
      vthread_t saved_thread = vpip_current_vthread;
      vpi_mode_flag = VPI_MODE_NONE;
      vvp_vector4_t vec;
      double real = 0.0;
      std::string str;
      vvp_object_t obj;
      bool done = vthread_eval_thunk(caller, thunk_.cptr, scope_, kind_,
				     vec, real, str, obj);
      vpi_mode_flag = saved_mode;
      vpip_cur_task = saved_task;
      vpip_current_vthread = saved_thread;
      if (!done) {
	    if (!caller && scope_ && scope_->is_automatic() && !static_word) {
		  vpi_printf("Warning: an argument expression in automatic scope %s "
			     "can only be evaluated during its call.\n",
			     ::vpi_get_str(vpiFullName, scope_));
	    }
	    lazy_placeholder_(kind_, width_, signed_, vp);
	    return;
      }
      switch (kind_) {
	  case 'r':
	    vpip_real_get_value(real, vp);
	    break;
	  case 's':
	    vpip_string_get_value(str, vp);
	    break;
	  case 'o':
	    if (vp->format == vpiIntVal)
		  vp->value.integer = obj.test_nil() ? 0 : 1;
	    else if (vp->format == vpiScalarVal)
		  vp->value.scalar = obj.test_nil() ? vpi0 : vpi1;
	    else
		  vp->format = vpiSuppressVal;
	    break;
	  default:
	    vpip_vec4_get_value(vec, width_, signed_, vp);
	    break;
      }
}

/*
 * 37.42 detail 9 and 37.59 detail 2: vpiDecompile of a system task or
 * function call and of the argument objects that carry no compiled text of
 * their own (constants, omitted arguments, named objects). Lazy argument
 * expressions answer from their record. Returns nil for other objects.
 */
static __vpiScope*decompile_scope_ = 0;

static bool decompile_(vpiHandle ref, std::string&out)
{
      char buf[64];
      if (__vpiLazyExpr*expr = dynamic_cast<__vpiLazyExpr*>(ref)) {
	    out += expr->decompile_;
	    return true;
      }
      switch (ref->get_type_code()) {
	  case vpiSysTaskCall:
	  case vpiSysFuncCall: {
	    __vpiSysTaskCall*call = dynamic_cast<__vpiSysTaskCall*>(ref);
	    if (!call) return false;
	    __vpiScope*saved = decompile_scope_;
	    decompile_scope_ = call->scope;
	    out += call->defn->info.tfname;
	    bool ok = true;
	    if (call->nargs) {
		  out += "(";
		  for (unsigned idx = 0; ok && idx < call->nargs; idx += 1) {
			if (idx) out += ", ";
			ok = call->args[idx] && decompile_(call->args[idx], out);
		  }
		  out += ")";
	    }
	    decompile_scope_ = saved;
	    return ok;
	  }
	  case vpiOperation:
	      /* 37.42 detail 8: an omitted argument is a vpiNullOp. */
	    return ref->vpi_get(vpiOpType) == vpiNullOp;
	  case vpiConstant: {
	    s_vpi_value val;
	    switch (ref->vpi_get(vpiConstType)) {
		case vpiNullConst:
		  out += "null";
		  return true;
		case vpiStringConst:
		  val.format = vpiStringVal;
		  ref->vpi_get_value(&val);
		  out += "\"";
		  for (const char*cp = val.value.str; cp && *cp; ++cp) {
			if (*cp == '"' || *cp == '\\') out += '\\';
			out += *cp;
		  }
		  out += "\"";
		  return true;
		case vpiRealConst:
		  val.format = vpiRealVal;
		  ref->vpi_get_value(&val);
		  snprintf(buf, sizeof buf, "%.17g", val.value.real);
		  out += buf;
		  if (!strpbrk(buf, ".eEn")) out += ".0";
		  return true;
		default: {
		  int wid = ref->vpi_get(vpiSize);
		  bool is_signed = ref->vpi_get(vpiSigned) == 1;
		  val.format = vpiBinStrVal;
		  ref->vpi_get_value(&val);
		  std::string bits = val.value.str ? val.value.str : "";
		  if (bits.find_first_not_of("01") != std::string::npos) {
			snprintf(buf, sizeof buf, "%d'%sb", wid, is_signed ? "s" : "");
			out += buf + bits;
			return true;
		  }
		    /* An unsized decimal literal elaborates to a signed 32-bit
		       constant; write it back the same way. Other sizes keep
		       their exact bit pattern. */
		  val.format = wid == 32 && is_signed ? vpiDecStrVal : vpiHexStrVal;
		  ref->vpi_get_value(&val);
		  if (val.format != vpiDecStrVal) {
			snprintf(buf, sizeof buf, "%d'%sh", wid, is_signed ? "s" : "");
			out += buf;
		  }
		  out += val.value.str ? val.value.str : "0";
		  return true;
		}
	    }
	  }
	  default: {
	      /* A named object: its local name in the calling scope, else
		 its full name. */
	    char*name = ref->vpi_get_str(vpiName);
	    if (!name) return false;
	    vpiHandle scope = ref->vpi_handle(vpiScope);
	    if (decompile_scope_ && scope && scope != decompile_scope_) {
		  char*full = ref->vpi_get_str(vpiFullName);
		  if (full) name = full;
	    }
	    out += name;
	    return true;
	  }
      }
}

char* vpip_decompile_str(vpiHandle ref)
{
      std::string text;
      if (!ref || !decompile_(ref, text)) return 0;
      return simple_set_rbuf_str(text.c_str());
}

static void compile_vpi_expr_(char*label, long type, long op_type, long width,
			      char*kind, char*thunk, char*decompile,
			      unsigned argc, vpiHandle*argv, bool alias_operand)
{
      char k = kind[0] == 'r' || kind[0] == 'o' ? kind[0]
	    : kind[0] == 'S' ? 's' : 'v';
      vpiHandle*typespec_slot = nullptr;
      if ((int)type == vpiOperation && (int)op_type == vpiCastOp
	  && argc >= 2) {
	    typespec_slot = &argv[argc - 1];
	    argc -= 1;
      }
      __vpiLazyExpr*obj = new __vpiLazyExpr((int)type, (int)op_type,
					    (unsigned)width, k, kind[0] == 's',
					    decompile, argc, argv, alias_operand);
      obj->typespec_slot_ = typespec_slot;
      code_label_lookup(&obj->thunk_, thunk, false, alias_operand);
      compile_vpi_symbol(label, obj);
      free(label);
      free(kind);
}

void compile_vpi_expr(char*label, long type, long op_type, long width,
		      char*kind, char*thunk, char*decompile,
		      unsigned argc, vpiHandle*argv)
{
      compile_vpi_expr_(label, type, op_type, width, kind, thunk, decompile,
                        argc, argv, false);
}

void compile_vpi_alias_expr_lazy_(char*label, uint64_t type,
                                  uint64_t op_type, uint64_t width,
                                  char*kind, char*thunk, char*decompile,
                                  unsigned argc, vpiHandle*argv)
{
      compile_vpi_expr_(label, type, op_type, width, kind, thunk, decompile,
                        argc, argv, true);
}

/* The bytecode handle describes a store recipe. Every invocation binds
 * its own writer so callbacks from different activations can coexist. */
class __vpiPlaOutput : public __vpiHandle {
    public:
      explicit __vpiPlaOutput(unsigned width)
      : width_(width), scope_(vpip_peek_current_scope()), thunk_{} {}

      int get_type_code(void) const override { return vpiUndefined; }
      int vpi_get(int code) override
      { return code == vpiSize ? (int)width_ : vpiUndefined; }

      const unsigned width_;
      __vpiScope*const scope_;
      struct vvp_code_s thunk_;
};

void compile_vpi_pla_output(char*label, uint64_t width, char*thunk)
{
      static std::vector<std::unique_ptr<__vpiPlaOutput>> recipes;
      if (width == 0 || width > INT_MAX) {
	    fprintf(stderr, "VVP error: invalid width for .vpi_pla_output.\n");
	    compile_errors += 1;
	    free(thunk);
      } else {
	    auto output = new __vpiPlaOutput(width);
	    recipes.emplace_back(output);
	    code_label_lookup(&output->thunk_, thunk, false);
	    compile_vpi_symbol(label, output);
      }
      free(label);
}

extern "C" vpip_pla_writer* vpip_pla_bind_output(vpiHandle ref)
{
      auto output = dynamic_cast<__vpiPlaOutput*>(ref);
      if (vpi_mode_flag != VPI_MODE_CALLTF || !output || !output->scope_
	  || !output->thunk_.cptr || output->thunk_.cptr == codespace_null())
	    return nullptr;
      return vthread_bind_pla_writer(vpip_current_vthread, output->scope_,
				    output->thunk_.cptr, output->width_);
}

namespace {

class pla_input_recipe : public __vpiHandle {
    public:
      explicit pla_input_recipe(unsigned width) : width(width) {}

      int get_type_code() const override { return vpiUndefined; }
      int vpi_get(int code) override
      { return code == vpiSize ? (int)width : vpiUndefined; }

      const unsigned width;
      vvp_code_s thunk{};
      vvp_net_t*probes[2] = {};
};

class pla_probe_ref : public resolv_list_s {
    public:
      pla_probe_ref(char*name, vvp_net_t*&probe)
      : resolv_list_s(name), probe_(probe) {}

      bool resolve(bool last) override
      {
	    vvp_net_t*net = vvp_net_lookup(label());
	    if (net && net->fun && net->fun->as_waitable()) {
		  probe_ = net;
		  return true;
	    }
	    if (last)
		  fprintf(stderr, "VVP error: invalid .vpi_pla_input probe %s.\n",
			  label());
	    return false;
      }

    private:
      vvp_net_t*&probe_;
};

class pla_activation : public vvp_gen_event_s {
    public:
      pla_activation(const pla_input_recipe&recipe, vpip_pla_writer*writer,
		     unsigned output_width,
		     int (*evaluate)(void*, const s_vpi_vecval*, s_vpi_vecval*),
		     void (*cleanup)(void*), void*data)
      : recipe_(recipe), writer_(writer), result_words_((output_width + 31) / 32),
	evaluate_(evaluate), cleanup_(cleanup), data_(data), relay_fun_(*this)
      {
	    relay_.fun = &relay_fun_;
	    for (unsigned port = 0; port < 2; port += 1)
		  if (recipe_.probes[port])
			recipe_.probes[port]->link(vvp_net_ptr_t(&relay_, port));
      }

      ~pla_activation() override
      {
	    for (unsigned port = 0; port < 2; port += 1)
		  if (recipe_.probes[port])
			recipe_.probes[port]->unlink(vvp_net_ptr_t(&relay_, port));
	    cleanup_(data_);
      }

      void initialize()
      {
	    write(sample(true, true));
      }

      void run_run() override
      {
	    pending_ = false;
	    if (!results_.empty()) {
		  result_vector result = std::move(results_.front());
		  results_.pop_front();
		  write(std::move(result));
	    } else if (resample_) {
		  bool force = personality_changed_;
		  resample_ = false;
		  personality_changed_ = false;
		  write(sample(force, false));
	    }
	    if (!results_.empty() || resample_)
		  schedule();
      }

    private:
      using result_vector = std::vector<s_vpi_vecval>;

      result_vector sample(bool force, bool initial)
      {
	    result_vector result;
	    // An input function may itself publish a dependency. Let the
	    // scheduler resample after this recipe returns.
	    bool was_sampling = sampling_;
	    sampling_ = true;
	    vthread_with_pla_context(writer_, initial, [&](vthread_t frame) {
		  const vpi_mode_t saved_mode = vpi_mode_flag;
		  __vpiSysTaskCall*saved_task = vpip_cur_task;
		  vthread_t saved_thread = vpip_current_vthread;
		  vpi_mode_flag = VPI_MODE_NONE;
		  vvp_vector4_t input;
		  double real = 0.0;
		  std::string str;
		  vvp_object_t obj;
		  bool done = vthread_eval_thunk(frame, recipe_.thunk.cptr,
			nullptr, 'v', input, real, str, obj);
		  vpi_mode_flag = saved_mode;
		  vpip_cur_task = saved_task;
		  vpip_current_vthread = saved_thread;
		  if (!done || input.size() != recipe_.width) {
			vpi_printf("VVP error: PLA input recipe did not produce its packed value.\n");
			vpip_set_return_value(1);
			schedule_finish(1);
			return;
		  }
		  if (force || !sample_.eeq(input)) {
			sample_ = std::move(input);
			s_vpi_value value;
			value.format = vpiVectorVal;
			vpip_vec4_get_value(sample_, recipe_.width, false, &value);
			result.resize(result_words_);
			if (!evaluate_(data_, value.value.vector, result.data()))
			      result.clear();
		  }
	    });
	    sampling_ = was_sampling;
	    return result;
      }

      void write(result_vector result)
      {
	    if (result.empty()) return;
	    s_vpi_value value;
	    value.format = vpiVectorVal;
	    value.value.vector = result.data();
	    if (!vpip_pla_write(writer_, &value)) {
		  vpi_printf("VVP error: PLA output store did not consume its result.\n");
		  vpip_set_return_value(1);
		  schedule_finish(1);
	    }
      }

      class relay_fun : public vvp_net_fun_t {
	  public:
	    explicit relay_fun(pla_activation&owner) : owner_(owner) {}
	    void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&,
			   vvp_context_t context) override
	    { owner_.notify(port.port() == 0, context); }
	  private:
	    pla_activation&owner_;
      };

      void notify(bool personality, vvp_context_t context)
      {
	    if (!schedule_regions_live()
		|| !vthread_pla_context_matches(writer_, context))
		  return;
	    if (sampling_) {
		  resample_ = true;
		  personality_changed_ |= personality;
		  schedule();
		  return;
	    }
	    // Capture the expression and personality for this occurrence.
	    // Only the write goes through Active, so successive publications
	    // in one HDL thread retain distinct samples and feedback cannot
	    // recursively dispatch another write.
	    result_vector result = sample(personality, false);
	    if (!result.empty()) {
		  results_.push_back(std::move(result));
		  schedule();
	    }
      }

      void schedule()
      {
	    if (!pending_) {
		  pending_ = true;
		  schedule_generic(this, 0, false);
	    }
      }

      const pla_input_recipe&recipe_;
      vpip_pla_writer*const writer_;
      const unsigned result_words_;
      int (*const evaluate_)(void*, const s_vpi_vecval*, s_vpi_vecval*);
      void (*const cleanup_)(void*);
      void*const data_;
      vvp_net_t relay_;
      relay_fun relay_fun_;
      vvp_vector4_t sample_;
      std::deque<result_vector> results_;
      bool pending_ = false;
      bool resample_ = false;
      bool personality_changed_ = false;
      static bool sampling_;
};

bool pla_activation::sampling_ = false;

PLI_INT32 pla_end_simulation(p_cb_data cb)
{
      // No queued activation is dispatched after end of simulation.
      delete reinterpret_cast<const pla_activation*>(cb->user_data);
      return 0;
}

} // namespace

void compile_vpi_pla_input(char*label, uint64_t width, char*thunk,
			   char*memory_probe, char*input_probe)
{
      static std::vector<std::unique_ptr<pla_input_recipe>> recipes;
      if (width == 0 || width > INT_MAX) {
	    fprintf(stderr, "VVP error: invalid width for .vpi_pla_input.\n");
	    compile_errors += 1;
	    free(thunk);
	    free(memory_probe);
	    free(input_probe);
      } else {
	    auto recipe = new pla_input_recipe(width);
	    recipes.emplace_back(recipe);
	    code_label_lookup(&recipe->thunk, thunk, false);
	    char*names[] = {memory_probe, input_probe};
	    for (unsigned arg = 0; arg < 2; arg += 1) {
		  if (*names[arg])
			resolv_submit(new pla_probe_ref(names[arg], recipe->probes[arg]));
		  else
			free(names[arg]);
	    }
	    compile_vpi_symbol(label, recipe);
      }
      free(label);
}

extern "C" int vpip_pla_start(vpiHandle input, vpip_pla_writer*writer,
			      unsigned output_width,
			      int (*evaluate)(void*, const s_vpi_vecval*, s_vpi_vecval*),
			      void (*cleanup)(void*), void*data)
{
      auto recipe = dynamic_cast<pla_input_recipe*>(input);
      if (vpi_mode_flag != VPI_MODE_CALLTF || !recipe || !recipe->probes[0]
	  || !recipe->thunk.cptr || recipe->thunk.cptr == codespace_null())
	    return 0;

      auto activation = new pla_activation(*recipe, writer, output_width,
					  evaluate, cleanup, data);
      s_cb_data cb{};
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = pla_end_simulation;
      cb.user_data = reinterpret_cast<PLI_BYTE8*>(activation);
      vpi_register_cb(&cb);
      activation->initialize();
      return 1;
}

bool vpip_vpi_func_ref_valid(vpiHandle handle, char kind,
			     unsigned vec4_stack, unsigned real_stack,
			     unsigned string_stack, unsigned object_stack)
{
      if (!handle || handle->get_type_code() != vpiSysFuncCall)
	    return false;
      __vpiSysTaskCall*call = dynamic_cast<__vpiSysTaskCall*>(handle);
      if (!call || call->fnet
	  || call->vec4_stack != vec4_stack
	  || call->real_stack != real_stack
	  || call->string_stack != string_stack
	  || call->object_stack != object_stack)
	    return false;
      switch (kind) {
	  case 'v':
	    return dynamic_cast<sysfunc_vec4*>(call) != 0
		  || dynamic_cast<sysfunc_4net*>(call) != 0
		  || dynamic_cast<sysfunc_no*>(call) != 0;
	  case 'r':
	    return dynamic_cast<sysfunc_real*>(call) != 0;
	  case 's':
	    return dynamic_cast<sysfunc_str*>(call) != 0;
	  default:
	    return false;
      }
}

void vpip_execute_vpi_call(vthread_t thr, vpiHandle ref)
{
      vpip_current_vthread = thr;

      vpip_cur_task = dynamic_cast<__vpiSysTaskCall*>(ref);

      if (vpip_cur_task->defn->info.calltf) {
	    assert(vpi_mode_flag == VPI_MODE_NONE);
	    vpi_mode_flag = VPI_MODE_CALLTF;
	    vpip_cur_task->put_value = false;
	    vpip_cur_task->defn->info.calltf(vpip_cur_task->defn->info.user_data);
	    vpi_mode_flag = VPI_MODE_NONE;
	      /* If the function call did not set a value then put a
	       * default value (0). */
	    if (ref->get_type_code() == vpiSysFuncCall &&
	        !vpip_cur_task->put_value) {
		  s_vpi_value val;
		  val.format = vpiIntVal;
		  val.value.integer = 0;
		  vpi_put_value(ref, &val, 0, vpiNoDelay);
	    }
      }
      if (vpip_cur_task->vec4_stack > 0)
	    vthread_pop_vec4(thr, vpip_cur_task->vec4_stack);
      if (vpip_cur_task->real_stack > 0)
	    vthread_pop_real(thr, vpip_cur_task->real_stack);
      if (vpip_cur_task->string_stack > 0)
	    vthread_pop_str(thr, vpip_cur_task->string_stack);
      if (vpip_cur_task->object_stack > 0)
	    vthread_pop_obj(thr, vpip_cur_task->object_stack);

	/* If the function returns a value, push it to the appropriate stack. */
      if (vpip_cur_task->get_type_code() == vpiSysFuncCall)
	    static_cast<sysfunc_def*>(vpip_cur_task)->push_return(thr);
      vpip_cur_task = 0;
}

/*
 * This is the entry function that a VPI module uses to hook a new
 * task/function into the simulator. The function creates a new
 * __vpi_userSystf to represent the definition for the calls that come
 * to pass later.
 */
vpiHandle vpi_register_systf(const struct t_vpi_systf_data*ss)
{
      struct __vpiUserSystf*cur = allocate_def();
      assert(ss);
      switch (ss->type) {
	  case vpiSysTask:
	  case vpiSysFunc:
	    break;
	  default:
	    fprintf(stderr, "Unsupported type %d.\n", (int)ss->type);
	    assert(0);
      }

      cur->info = *ss;
      cur->info.tfname = strdup(ss->tfname);
      cur->is_user_defn = true;

      return cur;
}

PLI_INT32 vpi_put_userdata(vpiHandle ref, void*data)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);
      if (rfp == 0)
	    return 0;

      rfp->userdata = data;
      return 1;
}

void* vpi_get_userdata(vpiHandle ref)
{
      struct __vpiSysTaskCall*rfp = dynamic_cast<__vpiSysTaskCall*>(ref);
      assert(rfp);

      return rfp->userdata;
}

/* Application data is indexed by the application-defined save/restart ID. */
static map<PLI_INT32, vector<PLI_BYTE8> > saved_application_data;
static map<PLI_INT32, size_t> saved_application_data_read_offset;

PLI_INT32 vpi_put_data(PLI_INT32 id, PLI_BYTE8* dataLoc,
                       PLI_INT32 numOfBytes)
{
      if (!dataLoc || numOfBytes <= 0)
	    return 0;

      vector<PLI_BYTE8>& data = saved_application_data[id];
      data.insert(data.end(), dataLoc, dataLoc + numOfBytes);
      saved_application_data_read_offset[id] = 0;
      return numOfBytes;
}

PLI_INT32 vpi_get_data(PLI_INT32 id, PLI_BYTE8* dataLoc,
                       PLI_INT32 numOfBytes)
{
      if (!dataLoc || numOfBytes <= 0)
	    return 0;

      map<PLI_INT32, vector<PLI_BYTE8> >::const_iterator entry =
	    saved_application_data.find(id);
	  if (entry == saved_application_data.end())
	    return 0;

      size_t& offset = saved_application_data_read_offset[id];
      if (entry->second.size() - offset < (size_t)numOfBytes)
	    return 0;

      copy(entry->second.begin() + offset,
	   entry->second.begin() + offset + numOfBytes, dataLoc);
      offset += numOfBytes;
      return numOfBytes;
}

/*
 * Copyright (c) 2000-2026 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2013 / Stephen Williams (steve@icarus.com)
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

# include "config.h"

# include  <iostream>
# include  <sstream>

# include  <cstring>
# include  <cstdint>
# include  <cstdio> // sprintf()
# include  "compiler.h"
# include  "PTask.h"
# include  "t-dll.h"
# include  "netclass.h"
# include  "netqueue.h"
# include  "netvector.h"
# include  "netmisc.h"
# include  "pform_types.h"
# include  "discipline.h"
# include  <cstdlib>
# include  <functional>
# include  "ivl_assert.h"
# include  "ivl_alloc.h"

using namespace std;

extern "C" const char* ivl_scope_module_definition_key(ivl_scope_t scope)
{
      assert(scope && scope->net_);
      return scope->net_->module_definition_key().str();
}

struct dll_target dll_target_obj;

namespace {

struct dll_process_arena_block_s {
      unsigned char*data;
      size_t capacity;
      size_t used;
};

struct dll_process_arena_state_s {
      bool active;
      size_t block_hint;
      vector<dll_process_arena_block_s> blocks;

      dll_process_arena_state_s() : active(false), block_hint(0) { }
      ~dll_process_arena_state_s()
      {
	    for (size_t idx = 0; idx < blocks.size(); idx += 1)
		  free(blocks[idx].data);
      }
};

static dll_process_arena_state_s dll_process_arena;
static const size_t DLL_PROCESS_ARENA_BLOCK_SIZE = 1024 * 1024;

static void*dll_process_arena_try_alloc_(dll_process_arena_block_s&block,
					 size_t bytes, size_t alignment)
{
      uintptr_t cur = reinterpret_cast<uintptr_t>(block.data + block.used);
      size_t padding = static_cast<size_t>(
	    (alignment - cur % alignment) % alignment);
      if (padding > block.capacity - block.used)
	    return 0;
      if (bytes > block.capacity - block.used - padding)
	    return 0;

      block.used += padding;
      void*res = block.data + block.used;
      block.used += bytes;
      return res;
}

static void*dll_process_arena_alloc_(size_t bytes, size_t alignment)
{
      assert(dll_process_arena.active);
      assert(alignment > 0);
      if (bytes == 0 || alignment == 0)
	    return 0;

      const size_t nblocks = dll_process_arena.blocks.size();
      for (size_t off = 0; off < nblocks; off += 1) {
	    size_t idx = (dll_process_arena.block_hint + off) % nblocks;
	    void*res = dll_process_arena_try_alloc_(
		  dll_process_arena.blocks[idx], bytes, alignment);
	    if (res) {
		  dll_process_arena.block_hint = idx;
		  return res;
	    }
      }

      if (bytes > static_cast<size_t>(-1) - (alignment - 1))
	    return 0;
      size_t capacity = bytes + alignment - 1;
      if (capacity < DLL_PROCESS_ARENA_BLOCK_SIZE)
	    capacity = DLL_PROCESS_ARENA_BLOCK_SIZE;

      unsigned char*data = static_cast<unsigned char*>(malloc(capacity));
      if (!data)
	    return 0;
      dll_process_arena_block_s block = { data, capacity, 0 };
      dll_process_arena.blocks.push_back(block);
      dll_process_arena.block_hint = dll_process_arena.blocks.size() - 1;
      return dll_process_arena_try_alloc_(dll_process_arena.blocks.back(),
					  bytes, alignment);
}

} // namespace

void dll_procedure_begin()
{
      assert(!dll_process_arena.active);
      for (size_t idx = 0; idx < dll_process_arena.blocks.size(); idx += 1)
	    dll_process_arena.blocks[idx].used = 0;
      dll_process_arena.block_hint = 0;
      dll_process_arena.active = true;
}

void dll_procedure_reset()
{
      dll_process_arena.active = false;
      dll_process_arena.block_hint = 0;
      for (size_t idx = 0; idx < dll_process_arena.blocks.size(); idx += 1)
	    dll_process_arena.blocks[idx].used = 0;
}

bool dll_procedure_active()
{
      return dll_process_arena.active;
}

void*dll_procedure_malloc(size_t bytes, size_t alignment)
{
      assert(alignment > 0);
      if (dll_process_arena.active)
	    return dll_process_arena_alloc_(bytes, alignment);

      /* malloc supplies sufficient alignment for every target record used by
       * these helpers. Over-aligned records are not part of the target ABI. */
      assert(alignment <= alignof(max_align_t));
      return malloc(bytes);
}

void*dll_procedure_malloc(size_t bytes)
{
      return dll_procedure_malloc(bytes, alignof(max_align_t));
}

void*dll_procedure_calloc(size_t count, size_t bytes, size_t alignment)
{
      assert(alignment > 0);
      if (bytes != 0 && count > static_cast<size_t>(-1) / bytes)
	    return 0;
      size_t total = count * bytes;
	if (!dll_process_arena.active) {
	    assert(alignment <= alignof(max_align_t));
	    return calloc(count, bytes);
	}

      void*res = dll_process_arena_alloc_(total, alignment);
      if (res)
	    memset(res, 0, total);
      return res;
}

void*dll_procedure_calloc(size_t count, size_t bytes)
{
      return dll_procedure_calloc(count, bytes, alignof(max_align_t));
}

char*dll_procedure_strdup(const char*text)
{
      assert(text);
      size_t bytes = strlen(text) + 1;
      char*res = static_cast<char*>(dll_procedure_malloc(bytes, alignof(char)));
      if (res)
	    memcpy(res, text, bytes);
      return res;
}

#if defined(__WIN32__)

inline ivl_dll_t ivl_dlopen(const char *name)
{
      ivl_dll_t res = static_cast<ivl_dll_t>(LoadLibrary(name));
      return res;
}


inline void * ivl_dlsym(ivl_dll_t dll, const char *nm)
{
      return reinterpret_cast<void*>(GetProcAddress((HMODULE)dll, nm));
}

inline void ivl_dlclose(ivl_dll_t dll)
{
      FreeLibrary((HMODULE)dll);
}

const char *dlerror(void)
{
  static char msg[256];
  unsigned long err = GetLastError();
  FormatMessage(
		FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL,
		err,
		MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // Default language
		(LPTSTR) &msg,
		sizeof(msg) - 1,
		NULL
		);
  return msg;
}
#elif defined(HAVE_DLFCN_H)
inline ivl_dll_t ivl_dlopen(const char*name)
{ return dlopen(name,RTLD_LAZY); }

inline void* ivl_dlsym(ivl_dll_t dll, const char*nm)
{
      void*sym = dlsym(dll, nm);
	/* Not found? try without the leading _ */
      if (sym == 0 && nm[0] == '_')
	    sym = dlsym(dll, nm+1);
      return sym;
}

inline void ivl_dlclose(ivl_dll_t dll)
{ dlclose(dll); }

#elif defined(HAVE_DL_H)
inline ivl_dll_t ivl_dlopen(const char*name)
{ return shl_load(name, BIND_IMMEDIATE, 0); }

inline void* ivl_dlsym(ivl_dll_t dll, const char*nm)
{
      void*sym;
      int rc = shl_findsym(&dll, nm, TYPE_PROCEDURE, &sym);
      return (rc == 0) ? sym : 0;
}

inline void ivl_dlclose(ivl_dll_t dll)
{ shl_unload(dll); }

inline const char*dlerror(void)
{ return strerror( errno ); }
#endif

ivl_scope_s::ivl_scope_s()
: parent(0), child(0), net_(0), aux_(0), child_count_(0),
  func_type(IVL_VT_NO_TYPE), func_width(0)
{
      is_auto = false;
      is_disable_target = false;
      auto_frame = false;
      is_program = false;
      is_interface = false;
      is_cell = false;
      func_signed = false;
      is_dpi_import = false;
      is_dpi_export = false;
      dpi_pure = false;
      dpi_context = false;
      dpi_legacy = false;
      is_virtual_method = false;
}

ivl_scope_aux_s*ivl_scope_s::ensure_aux_()
{
      if (!aux_)
	    aux_ = new ivl_scope_aux_s();
      return aux_;
}

ivl_scope_objects_s*ivl_scope_s::ensure_objects_()
{
      ivl_scope_aux_s*aux = ensure_aux_();
      if (!aux->objects_)
	    aux->objects_ = new ivl_scope_objects_s();
      return aux->objects_;
}

ivl_scope_proc_s*ivl_scope_s::ensure_proc_()
{
      ivl_scope_aux_s*aux = ensure_aux_();
      if (!aux->proc_)
	    aux->proc_ = new ivl_scope_proc_s();
      return aux->proc_;
}

/*
 * The custom new operator for the ivl_nexus_s type allows us to
 * allocate nexus objects in blocks. There are generally lots of them
 * permanently allocated, and allocating them in blocks reduces the
 * allocation overhead.
 */

/* Allocate high-count, zero-initialized target records from monotonic blocks.
 * Their C++ members are still constructed by the caller's scalar
 * new-expression, while the records live through the synchronous target
 * callback without paying one malloc header apiece. */
template <class TYPE> void* pool_zeroalloc(size_t s)
{
      static unsigned char*pool_ptr = 0;
      static size_t pool_remaining = 0;
      static const size_t POOL_SIZE = 4096;

      assert(s == sizeof(TYPE));
      if (pool_remaining == 0) {
	    pool_ptr = static_cast<unsigned char*>(
		  calloc(POOL_SIZE, sizeof(TYPE)));
	    pool_remaining = POOL_SIZE;
      }

      void*tmp = pool_ptr;
      pool_ptr += sizeof(TYPE);
      pool_remaining -= 1;
      return tmp;
}

template <class TYPE> void*procedure_or_pool_zeroalloc_(size_t s)
{
      if (!dll_procedure_active())
	    return pool_zeroalloc<TYPE>(s);

      assert(s == sizeof(TYPE));
      return dll_procedure_calloc(1, s, alignof(TYPE));
}

void* ivl_nexus_s::operator new(size_t s)
{
      /* Raw storage is essential here: `new TYPE[POOL_SIZE]` would construct
       * every vector-bearing nexus once in the pool and the scalar new-
       * expression would then construct the selected slot a second time,
       * leaking the first vector allocation and violating object lifetime. */
      return pool_zeroalloc<struct ivl_nexus_s>(s);
}

void ivl_nexus_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_expr_s::operator new(size_t s)
{
      return procedure_or_pool_zeroalloc_<struct ivl_expr_s>(s);
}

void ivl_expr_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_process_s::operator new(size_t s)
{
      return procedure_or_pool_zeroalloc_<struct ivl_process_s>(s);
}

void ivl_process_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_statement_s::operator new(size_t s)
{
      return procedure_or_pool_zeroalloc_<struct ivl_statement_s>(s);
}

void ivl_statement_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_net_const_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_net_const_s>(s);
}

void ivl_net_const_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_signal_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_signal_s>(s);
}

void ivl_signal_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_scope_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_scope_s>(s);
}

void ivl_scope_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_net_logic_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_net_logic_s>(s);
}

void ivl_net_logic_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_event_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_event_s>(s);
}

void ivl_event_s::operator delete(void*, size_t)
{
      assert(0);
}

void* ivl_lpm_s::operator new(size_t s)
{
      return pool_zeroalloc<struct ivl_lpm_s>(s);
}

void ivl_lpm_s::operator delete(void*, size_t)
{
      assert(0);
}

static StringHeapLex net_const_strings;

/* Expression locations need to outlive progressively released NetExpr
 * objects. There are only as many table entries as source files, while each
 * expression carries a compact 32-bit file id and the full 32-bit line. */
static vector<perm_string> expr_files(1);
static map<perm_string,uint32_t> expr_file_ids;

uint64_t dll_target_expr_location(const LineInfo*info)
{
      assert(info);
      perm_string file = info->get_file();
      uint32_t file_id = 0;

      if (! file.nil()) {
	    map<perm_string,uint32_t>::const_iterator found =
		  expr_file_ids.find(file);
	    if (found != expr_file_ids.end()) {
		  file_id = found->second;
	    } else {
		  assert(expr_files.size() < 0x100000000ULL);
		  file_id = static_cast<uint32_t>(expr_files.size());
		  expr_files.push_back(file);
		  expr_file_ids.insert(make_pair(file, file_id));
	    }
      }

      return (static_cast<uint64_t>(file_id) << 32) | info->get_lineno();
}

const char* dll_target_expr_file(uint64_t location)
{
      uint32_t file_id = static_cast<uint32_t>(location >> 32);
      assert(file_id < expr_files.size());
      return expr_files[file_id].str();
}

static perm_string make_scope_name(const hname_t&name)
{
      if (! name.has_numbers())
	    return name.peek_name();

      ostringstream text;
      text << name;
      return lex_strings.make(text.str());
}

static void drive_from_link(const Link&lnk, ivl_drive_t&drv0, ivl_drive_t&drv1)
{
      drv0 = lnk.drive0();
      drv1 = lnk.drive1();
}

ivl_attribute_s* dll_target::fill_in_attributes(const Attrib*net)
{
      ivl_attribute_s*attr;
      unsigned nattr = net->attr_cnt();

      if (nattr == 0)
	    return 0;

      attr = dll_procedure_new_array<struct ivl_attribute_s>(nattr);

      for (unsigned idx = 0 ;  idx < nattr ;  idx += 1) {
	    verinum tmp = net->attr_value(idx);
	    attr[idx].key = net->attr_key(idx);
	    if (tmp.is_string()) {
		  attr[idx].type = IVL_ATT_STR;
		  attr[idx].val.str = dll_procedure_active()
			? dll_procedure_strdup(tmp.as_string().c_str())
			: strings_.add(tmp.as_string().c_str());

	    } else if (tmp == verinum()) {
		  attr[idx].type = IVL_ATT_VOID;

	    } else {
		  attr[idx].type = IVL_ATT_NUM;
		  attr[idx].val.num = tmp.as_long();
	    }
      }

      return attr;
}

ivl_scope_t dll_target::find_scope(ivl_design_s &des, const NetScope*cur)
{
      assert(cur);
      (void)des;
      return cur->target_scope();
}

ivl_scope_t dll_target::lookup_scope_(const NetScope*cur)
{
      return find_scope(des_, cur);
}

/*
 * This is a convenience function to locate an ivl_signal_t object
 * given the NetESignal that has the signal name.
 */
ivl_signal_t dll_target::find_signal(const NetNet*net)
{
      assert(net);
      ivl_signal_t signal = net->target_signal();
      if (!signal) {
	    /* Event observer expressions can be exported before the ordinary
	     * signal pass reaches their declaring scope. A shared nexus may
	     * already be locked to another NetNet, so materialize this exact
	     * signal here instead of relying on the nexus link list. */
	    scope(net->scope());
	    this->signal(net);
	    signal = net->target_signal();
      }
      assert(signal);
      return signal;
}

/* Count the source links that are exposed through ivl_nexus_ptr(). Event
 * probes have their own event-pin API and are not target nexus pointers. */
static size_t nexus_ptr_count(const Nexus*nex)
{
      size_t count = 0;
      for (const Link*cur = nex->first_nlink()
		 ; cur ; cur = cur->next_nlink()) {
	    const NetPins*obj = cur->get_obj();
	    if (dynamic_cast<const NetNet*>(obj)
		|| dynamic_cast<const NetBranch*>(obj)
		|| (dynamic_cast<const NetNode*>(obj)
		    && !dynamic_cast<const NetEvProbe*>(obj)))
		  count += 1;
      }
      return count;
}

static ivl_nexus_t nexus_sig_make(ivl_signal_t net, unsigned pin,
				  const Nexus*nex = 0)
{
      ivl_nexus_t tmp = new struct ivl_nexus_s;
      tmp->ptrs_.reserve(nex ? nexus_ptr_count(nex) : 1);
      tmp->ptrs_.resize(1);
      tmp->ptrs_[0].pin_   = pin;
      tmp->ptrs_[0].type_  = __NEXUS_PTR_SIG;
      tmp->ptrs_[0].l.sig  = net;

      ivl_drive_t drive = IVL_DR_HiZ;
      switch (ivl_signal_type(net)) {
	  case IVL_SIT_REG:
	    drive = IVL_DR_STRONG;
	    break;
	  default:
	    break;
      }
      tmp->ptrs_[0].drive0 = drive;
      tmp->ptrs_[0].drive1 = drive;

      return tmp;
}

static void nexus_sig_add(ivl_nexus_t nex, ivl_signal_t net, unsigned pin)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);
      ivl_drive_t drive = IVL_DR_HiZ;
      switch (ivl_signal_type(net)) {
	  case IVL_SIT_REG:
	    drive = IVL_DR_STRONG;
	    break;
	  default:
	    break;
      }

      nex->ptrs_[top].type_= __NEXUS_PTR_SIG;
      nex->ptrs_[top].drive0 = drive;
      nex->ptrs_[top].drive1 = drive;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.sig= net;
}

static void nexus_bra_add(ivl_nexus_t nex, ivl_branch_t net, unsigned pin)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);
      nex->ptrs_[top].type_= __NEXUS_PTR_BRA;
      nex->ptrs_[top].drive0 = 0;
      nex->ptrs_[top].drive1 = 0;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.bra= net;
}

/*
 * Add the pin of the logic object to the nexus, and return the nexus
 * pointer used for the pin.
 *
 * NOTE: This pointer is only valid until another pin is added to the
 * nexus.
 */
static ivl_nexus_ptr_t nexus_log_add(ivl_nexus_t nex,
				     ivl_net_logic_t net,
				     unsigned pin)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);

      nex->ptrs_[top].type_= __NEXUS_PTR_LOG;
      nex->ptrs_[top].drive0 = (pin == 0)? IVL_DR_STRONG : IVL_DR_HiZ;
      nex->ptrs_[top].drive1 = (pin == 0)? IVL_DR_STRONG : IVL_DR_HiZ;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.log= net;

      return & (nex->ptrs_[top]);
}

static void nexus_con_add(ivl_nexus_t nex, ivl_net_const_t net, unsigned pin,
			  ivl_drive_t drive0, ivl_drive_t drive1)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);

      nex->ptrs_[top].type_= __NEXUS_PTR_CON;
      nex->ptrs_[top].drive0 = drive0;
      nex->ptrs_[top].drive1 = drive1;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.con= net;
}

static void nexus_lpm_add(ivl_nexus_t nex, ivl_lpm_t net, unsigned pin,
			  ivl_drive_t drive0, ivl_drive_t drive1)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);

      nex->ptrs_[top].type_= __NEXUS_PTR_LPM;
      nex->ptrs_[top].drive0 = drive0;
      nex->ptrs_[top].drive1 = drive1;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.lpm= net;
}

static void nexus_switch_add(ivl_nexus_t nex, ivl_switch_t net, unsigned pin)
{
      unsigned top = nex->ptrs_.size();
      nex->ptrs_.resize(top+1);

      nex->ptrs_[top].type_= __NEXUS_PTR_SWI;
      nex->ptrs_[top].drive0 = IVL_DR_HiZ;
      nex->ptrs_[top].drive1 = IVL_DR_HiZ;
      nex->ptrs_[top].pin_ = pin;
      nex->ptrs_[top].l.swi= net;
}

void scope_add_logic(ivl_scope_t scope, ivl_net_logic_t net)
{
      ivl_scope_objects_s*objects = scope->ensure_objects_();
      if (objects->nlog_ == 0) {
            objects->nlog_ = 1;
            objects->log_ = static_cast<ivl_net_logic_t*>(malloc(sizeof(ivl_net_logic_t)));
            objects->log_[0] = net;

      } else {
            objects->nlog_ += 1;
            objects->log_ = static_cast<ivl_net_logic_t*>
                          (realloc(objects->log_, objects->nlog_*sizeof(ivl_net_logic_t)));
            objects->log_[objects->nlog_-1] = net;
      }

}

void scope_add_event(ivl_scope_t scope, ivl_event_t net)
{
      ivl_scope_objects_s*objects = scope->ensure_objects_();
      if (objects->nevent_ == 0) {
            objects->nevent_ = 1;
            objects->event_ = static_cast<ivl_event_t*>(malloc(sizeof(ivl_event_t)));
            objects->event_[0] = net;

      } else {
            objects->nevent_ += 1;
            objects->event_ = static_cast<ivl_event_t*>
                            (realloc(objects->event_, objects->nevent_*sizeof(ivl_event_t)));
            objects->event_[objects->nevent_-1] = net;
      }

}

static void scope_add_lpm(ivl_scope_t scope, ivl_lpm_t net)
{
      ivl_scope_objects_s*objects = scope->ensure_objects_();
      if (objects->nlpm_ == 0) {
            assert(objects->lpm_ == 0);
            objects->nlpm_ = 1;
            objects->lpm_ = static_cast<ivl_lpm_t*>(malloc(sizeof(ivl_lpm_t)));
            objects->lpm_[0] = net;

      } else {
            assert(objects->lpm_);
            objects->nlpm_ += 1;
            objects->lpm_ = static_cast<ivl_lpm_t*>
                            (realloc(objects->lpm_, objects->nlpm_*sizeof(ivl_lpm_t)));
            objects->lpm_[objects->nlpm_-1] = net;
      }
}

static void scope_add_switch(ivl_scope_t scope, ivl_switch_t net)
{
      ivl_scope_aux_s*aux = scope->ensure_aux_();
      if (!aux->switches)
	    aux->switches = new vector<ivl_switch_t>();
      aux->switches->push_back(net);
}

ivl_parameter_t dll_target::scope_find_param(ivl_scope_t scope,
					     const char*name)
{
      if (!scope->aux_ || !scope->aux_->param)
	    return 0;
      vector<ivl_parameter_s>&param = *scope->aux_->param;
      unsigned idx = 0;
      while (idx < param.size()) {
            if (strcmp(name, param[idx].basename) == 0)
                  return &param[idx];

	    idx += 1;
      }

      return 0;
}

/*
 * This method scans the parameters of the scope, and makes
 * ivl_parameter_t objects. This involves saving the name and scanning
 * the expression value.
 */
void dll_target::make_scope_parameters(ivl_scope_t scop, const NetScope*net)
{
      if (net->parameters.empty())
            return;

      size_t parameter_count = 0;
      for (map<perm_string,NetScope::param_expr_t>::const_iterator cur =
	       net->parameters.begin() ; cur != net->parameters.end() ; ++cur) {
	    if (!cur->second.is_assoc_param)
		  parameter_count += 1;
      }
      if (parameter_count == 0)
	    return;

      ivl_scope_aux_s*aux = scop->ensure_aux_();
      assert(aux->param == 0);
      aux->param = new vector<ivl_parameter_s>(parameter_count);
      vector<ivl_parameter_s>&param = *aux->param;

      unsigned idx = 0;
      typedef map<perm_string,NetScope::param_expr_t>::const_iterator pit_t;

      for (pit_t cur_pit = net->parameters.begin()
		 ; cur_pit != net->parameters.end() ; ++ cur_pit ) {
	    /* ponytail: ivl_parameter_t cannot represent associative maps. These
	       values are compile-time only; add a map-aware target API if runtime
	       parameter introspection is required. */
	    if (cur_pit->second.is_assoc_param)
		  continue;

            assert(idx < param.size());
            ivl_parameter_t cur_par = &param[idx];
	    cur_par->basename = cur_pit->first;
	    cur_par->value = 0;
	    cur_par->assign_expr = 0;
	      /* The default's tree is translated once every scope exists
		 (make_scope_contassigns_); take it before the parameters
		 are released. */
	    cur_par->default_expr = 0;
	    cur_par->default_net = cur_pit->second.default_net;
	    const_cast<NetScope::param_expr_t&>(cur_pit->second).default_net = 0;
	    cur_par->local = cur_pit->second.local_flag ||
			     !cur_pit->second.overridable;
	    cur_par->is_type = cur_pit->second.type_flag;
            cur_par->type = cur_pit->second.ivl_type;
	    cur_par->typedef_aliases = cur_pit->second.typedef_aliases;

	    if (cur_pit->second.ivl_type == 0) {
		  cerr << "?:?: internal error: "
		       << "No type for parameter " << cur_pit->first
		       << " in scope " << net->fullname() << "?" << endl;
	    }
	    assert(cur_pit->second.ivl_type);

	    cur_par->signed_flag = cur_pit->second.ivl_type->get_signed();
	    cur_par->scope = scop;
	    FILE_NAME(cur_par, &(cur_pit->second));

	      // Type parameters don't have a range or expression
	    if (!cur_pit->second.type_flag) {
		  const netvector_t*par_vec =
			dynamic_cast<const netvector_t*>(cur_pit->second.ivl_type);
		  if (par_vec && par_vec->packed_dims().size() > 1) {
			  // A multi-dimensional packed parameter is presented
			  // to the code generator/VPI as its flattened
			  // vector; the element structure only matters to
			  // select elaboration.
			cur_par->msb = par_vec->packed_width() - 1;
			cur_par->lsb = 0;
		  } else {
			calculate_param_range(cur_pit->second,
					      cur_pit->second.ivl_type,
					      cur_par->msb, cur_par->lsb,
					      cur_pit->second.val->expr_width());
		  }

		  NetExpr*etmp = cur_pit->second.val;
		  if (etmp == 0) {
			cerr << "?:?: internal error: What is the parameter "
			     << "expression for " << cur_pit->first
			     << " in " << net->fullname() << "?" << endl;
		  }
		  assert(etmp);
		  make_scope_param_expr(cur_par, etmp);
		  if (cur_pit->second.assign_rhs) {
			expr_ = 0;
			make_scope_param_expr(0, cur_pit->second.assign_rhs,
					      &cur_par->assign_expr);
		  }
	    }

	    idx += 1;
      }
}

void dll_target::make_scope_param_expr(ivl_parameter_t cur_par, const NetExpr*etmp,
				      ivl_expr_t*out)
{
      if (const NetEConst*e = dynamic_cast<const NetEConst*>(etmp)) {

	    expr_const(e);
	    assert(expr_);

	    if (cur_par) switch (expr_->type_) {
		case IVL_EX_STRING:
		  expr_->u_.string_.parameter = cur_par;
		  break;
		case IVL_EX_NUMBER:
		  expr_->u_.number_.parameter = cur_par;
		  break;
		default:
		  assert(0);
	    }

      } else if (const NetECReal*er = dynamic_cast<const NetECReal*>(etmp)) {

	    expr_creal(er);
	    assert(expr_);
	    assert(expr_->type_ == IVL_EX_REALNUM);
	    if (cur_par)
		  expr_->u_.real_.parameter = cur_par;

      } else if (const NetEArrayPattern*ap =
		       dynamic_cast<const NetEArrayPattern*>(etmp)) {

	      /* Keep constant aggregate parameters visible to targets as an
		 IVL_EX_ARRAY_PATTERN. Targets that expose aggregate parameters can
		 consume every typed item; scalar-only targets may omit the runtime
		 parameter object while all compile-time member uses remain exact. */
	    ap->expr_scan(this);

      } else if (dynamic_cast<const NetENull*>(etmp)) {
	    etmp->expr_scan(this);

      }

      if (expr_ == 0) {
	    cerr << etmp->get_fileline() << ": internal error: "
		 << "Parameter expression not reduced to constant? "
		 << *etmp << endl;
      }
      ivl_assert(*etmp, expr_);

	    if (cur_par)
		  cur_par->value = expr_;
	    if (out)
		  *out = expr_;
      expr_ = 0;
}

static void fill_in_scope_function(ivl_scope_t scope, const NetScope*net)
{
      scope->type_ = IVL_SCT_FUNCTION;
      const NetFuncDef*def = net->func_def();
      if (def == 0) {
	    scope->func_type = IVL_VT_VOID;
	    scope->func_signed = 0;
	    scope->func_width = 0;
	    scope->tname_ = net->basename();
	    return;
      }

      if (def->is_void()) {
	      // Special case: If there is no return signal, this is
	      // apparently a VOID function.
	    scope->func_type = IVL_VT_VOID;
	    scope->func_signed = 0;
	    scope->func_width = 0;
      } else {
	    const NetNet*return_sig = def->return_sig();
	    if (return_sig->data_type() == IVL_VT_NO_TYPE
	        && return_sig->struct_type() == 0) {
		  cerr << net->get_fileline() << ": internal debug: "
		       << "function export sees unresolved return type for "
		       << scope_path(net);
		  if (return_sig->net_type())
			cerr << " as `" << *return_sig->net_type() << "`";
		  cerr << "." << endl;
	    }
	    scope->func_type = return_sig->data_type();
	    scope->func_signed = return_sig->get_signed();
	    scope->func_width = return_sig->vector_width();
      }

      scope->tname_ = def->scope()->basename();

      if (const PFunction*pfunc = net->func_pform()) {
            if (pfunc->is_dpi_import()) {
                  scope->is_dpi_import = true;
                  scope->dpi_pure = pfunc->dpi_pure();
                  scope->dpi_context = pfunc->dpi_context();
                  scope->dpi_legacy = pfunc->dpi_legacy();
                  scope->ensure_proc_()->dpi_c_name =
			pfunc->dpi_c_name().c_str();
            }
            if (pfunc->is_dpi_export()) {
                  scope->is_dpi_export = true;
                  scope->dpi_legacy = pfunc->dpi_legacy();
                  scope->ensure_proc_()->dpi_export_c_name =
			pfunc->dpi_export_c_name().c_str();
            }
      }
}

static void scope_prepare_children_(ivl_scope_t scope, const NetScope*net)
{
      size_t count = net->children().size();
      scope->child = count ? new ivl_scope_t[count] : 0;
}

static void scope_add_child_(ivl_scope_t parent, ivl_scope_t child)
{
      assert(parent);
      assert(parent->net_);
      assert(parent->child_count_ < parent->net_->children().size());
      parent->child[parent->child_count_++] = child;
}

static void scope_add_typedefs_(ivl_scope_t target, const NetScope*scope)
{
	const std::map<perm_string,ivl_type_t>&typedefs =
	      scope->local_typedef_types();
      if (typedefs.empty()) return;
      std::vector<std::pair<const char*, ivl_type_t> >*&items =
	    target->ensure_aux_()->typedefs_;
      if (!items)
	    items = new std::vector<std::pair<const char*, ivl_type_t> >();
	for (std::map<perm_string,ivl_type_t>::const_iterator cur =
		 typedefs.begin(); cur != typedefs.end(); ++cur) {
	      items->push_back(std::make_pair(cur->first.str(), cur->second));
      }
}

void dll_target::scope_decl_attrs_(ivl_scope_t scop, const NetScope*net)
{
	// Instance-site records come first, then definition-site records. A
	// repeated name deliberately yields two VPI objects with separate
	// origins, as IEEE 1800-2017 37.81 requires.
      std::vector<const NetNet::decl_attribute_t*> attrs;
      const auto& inst_attrs = net->inst_attributes();
      const auto& def_attrs = net->def_attributes();
      attrs.reserve(inst_attrs.size() + def_attrs.size());
      for (const auto&attr : inst_attrs)
	    attrs.push_back(&attr);
      for (const auto&attr : def_attrs)
	    attrs.push_back(&attr);
      if (attrs.empty())
	    return;
      ivl_scope_aux_s*aux = scop->ensure_aux_();
      aux->decl_attr_count = attrs.size();
      aux->decl_attrs = dll_procedure_new_array<ivl_decl_attr_s>(attrs.size());
      for (unsigned idx = 0; idx < attrs.size(); ++idx) {
	    const auto&src = *attrs[idx];
	    auto&dst = aux->decl_attrs[idx];
	    dst.name = src.name.str();
	    dst.file = src.get_file().str();
	    dst.lineno = src.get_lineno();
	    dst.integral_kind = src.integral_kind;
	    dst.origin = src.origin;
	    make_scope_param_expr(nullptr, src.value.get(), &dst.value);
      }
}

void dll_target::add_root(const NetScope *s)
{
      ivl_scope_t root_ = new struct ivl_scope_s;
      s->target_scope(root_);
      root_->net_ = s;
      scope_prepare_children_(root_, s);
      root_->sigs_.reserve(s->signals_map().size());
      perm_string name = s->basename();
      root_->name_ = name;
      root_->parent = 0;
      make_scope_parameters(root_, s);
      const_cast<NetScope*>(s)->release_parameters();
      root_->tname_ = root_->name_;
      root_->time_precision = s->time_precision();
      root_->time_units = s->time_unit();
      scope_add_typedefs_(root_, s);
      if (ivl_attribute_s*attr = fill_in_attributes(s))
	    root_->ensure_aux_()->attr = attr;
      scope_decl_attrs_(root_, s);
      root_->is_auto = 0;
      root_->is_disable_target = s->is_disable_target();
      root_->auto_frame = 1;
      root_->is_program = s->program_block();
      root_->is_interface = s->is_interface();
      root_->is_cell = s->is_cell();
      switch (s->type()) {
	  case NetScope::PACKAGE:
	    root_->type_ = IVL_SCT_PACKAGE;
	    break;
	  case NetScope::MODULE:
	    root_->type_ = IVL_SCT_MODULE;
	    break;
	  case NetScope::CLASS:
	    root_->type_ = IVL_SCT_CLASS;
	    break;
	  default:
	    assert(0);
      }

      switch (s->type()) {
	  case NetScope::MODULE:
	    if (unsigned ports = s->module_port_nets())
		  root_->ensure_proc_()->ports = ports;
	    des_.roots.push_back(root_);
	    break;

	  case NetScope::PACKAGE:
	    des_.packages.push_back(root_);
	    break;

	  default:
	    assert(0);
	    break;
      }
}

bool dll_target::start_design(const Design*des)
{
      const char*dll_path_ = des->get_flag("DLL");

      needs_design_ = true;
      stream_processes_ = false;
      order_processes_ = false;
      stream_started_ = false;
      stream_begin_succeeded_ = false;
      stream_finished_ = false;
      stream_result_ = 0;
      target_begin_ = 0;
      target_process_ = 0;
      target_end_ = 0;
      target_process_order_ = 0;

      dll_ = ivl_dlopen(dll_path_);

      if ((dll_ == 0) && (dll_path_[0] != '/')) {
	    size_t len = strlen(basedir) + 1 + strlen(dll_path_) + 1;
	    char*tmp = new char[len];
	    snprintf(tmp, len, "%s/%s", basedir, dll_path_);
	    dll_ = ivl_dlopen(tmp);
	    delete[]tmp;
      }

      if (dll_ == 0) {
	    cerr << "error: " << dll_path_ << " failed to load." << endl;
	    cerr << dll_path_ << ": " << dlerror() << endl;
	    return false;
      }

      target_ = reinterpret_cast<target_design_f>(
	    ivl_dlsym(dll_, LU "target_design" TU));
      if (target_ == 0) {
	    cerr << dll_path_ << ": error: target_design entry "
		  "point is missing." << endl;
	    return false;
      }

	/* target_query is optional for existing target modules. A target that
	   explicitly answers "false" promises to accept a skeletal
	   ivl_design_t without the target-side graph. This lets a
	   validation-only target avoid duplicating a very large elaborated
	   design solely to discard it. Missing and unknown answers preserve
	   the historical full walk. */
      target_query_f targ_query = reinterpret_cast<target_query_f>(
	    ivl_dlsym(dll_, LU "target_query" TU));
      if (targ_query) {
	    const char*answer = (*targ_query)("requires_design");
	    if (answer && strcmp(answer, "false") == 0)
		  needs_design_ = false;

	    answer = (*targ_query)("stream_processes");
	    if (needs_design_ && answer && strcmp(answer, "true") == 0) {
		  target_begin_ = reinterpret_cast<target_design_begin_f>(
			ivl_dlsym(dll_, LU "target_design_begin" TU));
		  target_process_ = reinterpret_cast<target_process_f>(
			ivl_dlsym(dll_, LU "target_process" TU));
		  target_end_ = reinterpret_cast<target_design_end_f>(
			ivl_dlsym(dll_, LU "target_design_end" TU));
		  if (!target_begin_ || !target_process_ || !target_end_) {
			cerr << dll_path_ << ": error: target advertises "
			     << "stream_processes without all incremental entry "
			     << "points." << endl;
			return false;
		  }
		  stream_processes_ = true;

		  answer = (*targ_query)("order_processes");
		  if (answer && strcmp(answer, "true") == 0) {
			target_process_order_ =
			      reinterpret_cast<target_process_order_f>(
				    ivl_dlsym(dll_,
					      LU "target_process_order" TU));
			if (!target_process_order_) {
			      cerr << dll_path_ << ": error: target advertises "
				   << "order_processes without the ordering entry "
				   << "point." << endl;
			      return false;
			}
			order_processes_ = true;
		  }
	    }
      }

      stmt_cur_ = 0;

	// Initialize the design object.
      des_.self = des;
      des_.time_precision = des->get_precision();

      des_.disciplines.resize(disciplines.size());
      unsigned idx = 0;
      for (map<perm_string,ivl_discipline_t>::const_iterator cur = disciplines.begin()
		 ; cur != disciplines.end() ; ++ cur ) {
	    des_.disciplines[idx] = cur->second;
	    idx += 1;
      }
      assert(idx == des_.disciplines.size());

      if (!needs_design_)
	    return true;

      list<NetScope *> scope_list;

      scope_list = des->find_package_scopes();
      for (list<NetScope*>::const_iterator cur = scope_list.begin()
		 ; cur != scope_list.end(); ++ cur ) {
	    add_root(*cur);
      }

      scope_list = des->find_root_scopes();
      for (list<NetScope*>::const_iterator cur = scope_list.begin()
		 ; cur != scope_list.end(); ++ cur ) {
	    add_root(*cur);
      }

      return true;
}

static unsigned process_order_flags_(const Attrib*process)
{
      bool init = false;
      bool transient = false;
      for (unsigned idx = 0; idx < process->attr_cnt(); idx += 1) {
	    if (process->attr_key(idx) == "_ivl_schedule_init")
		  init = true;
	    if (process->attr_key(idx) == "_ivl_synthesis_transient")
		  transient = true;
      }
      unsigned flags = init ? IVL_PROCESS_ORDER_SCHEDULE_INIT : 0;
      /* Only generated interface-port binders currently carry both flags. */
      if (init && transient)
	    flags |= IVL_PROCESS_ORDER_INTERFACE_PORT_BINDING;
      return flags;
}

bool dll_target::order_processes(vector<target_process_ref_t>&processes)
{
      assert(stream_processes_);
      assert(order_processes_);
      assert(target_process_order_);

      vector<ivl_process_order_s> descriptors(processes.size());
      for (size_t idx = 0; idx < processes.size(); idx += 1) {
	    const target_process_ref_t&ref = processes[idx];
	    const LineInfo*line;
	    const Attrib*attr;
	    const NetScope*scope;

	    descriptors[idx].cookie = idx;
	    descriptors[idx].flags = 0;
	    if (ref.analog) {
		  assert(!ref.net);
		  descriptors[idx].type = ref.analog->type();
		  scope = ref.analog->scope();
		  line = ref.analog;
		  attr = ref.analog;
		  descriptors[idx].flags |= IVL_PROCESS_ORDER_ANALOG;
	    } else {
		  assert(ref.net);
		  descriptors[idx].type = ref.net->type();
		  scope = ref.net->scope();
		  line = ref.net;
		  attr = ref.net;
	    }

	    descriptors[idx].scope = lookup_scope_(scope);
	    descriptors[idx].file = line->get_file().str();
	    descriptors[idx].lineno = line->get_lineno();
	    descriptors[idx].flags |= process_order_flags_(attr);
      }

      int rc = (*target_process_order_)(descriptors.data(),
					processes.size());
      if (rc != 0) {
	    stream_result_ = rc;
	    return false;
      }

      vector<unsigned char> seen(processes.size(), 0);
      vector<target_process_ref_t> ordered;
      ordered.reserve(processes.size());
      for (size_t idx = 0; idx < descriptors.size(); idx += 1) {
	    size_t cookie = descriptors[idx].cookie;
	    if (cookie >= processes.size() || seen[cookie]) {
		  cerr << "error: target_process_order returned an invalid "
		       << "process permutation." << endl;
		  stream_result_ = -1;
		  return false;
	    }
	    seen[cookie] = 1;
	    ordered.push_back(processes[cookie]);
      }

      processes.swap(ordered);
      return true;
}

/* Translate the kept continuous assignments (37.47) once every signal
   exists, and before any target code runs. */
void dll_target::make_scope_contassigns_(ivl_scope_t scope)
{
      const NetScope*net = scope->net_;
      if (net && net->fsm_states) {
	    auto*states = new vector<ivl_fsm_state_s>;
	    for (const auto&fsm : *net->fsm_states) {
		  string encodings;
		  for (const string&state : fsm.states) {
			if (!encodings.empty())
			      encodings += ' ';
			encodings += state;
		  }
		  states->push_back({find_signal(fsm.signal->sig()),
		                     std::move(encodings), fsm.has_initializer});
	    }
	    scope->ensure_aux_()->fsm_states = states;
      }
      if (ivl_scope_t decl = ivl_scope_class_chain(scope)) {
	    const auto&args = decl->net_->class_def()->vpi_chain_args();
	    auto*list = new vector<ivl_expr_t>;
	    list->reserve(args.size());
	    for (const auto&arg : args) {
		  assert(!expr_);
		  if (arg)
			arg->expr_scan(this);
		  list->push_back(expr_);
		  expr_ = 0;
	    }
	    scope->ensure_aux_()->class_chain_args = list;
      }
      if (net && net->class_def() && !net->class_def()->vpi_base_params().empty()) {
	    if (ivl_scope_t base = ivl_scope_class_base_declaration(scope)) {
		  auto*list = new vector<ivl_class_base_param_s>;
		  for (const auto&arg : net->class_def()->vpi_base_params()) {
			ivl_parameter_t formal = scope_find_param(base, arg.name.str());
			if (!formal)
			      continue;
			assert(!expr_);
			if (arg.expr)
			      arg.expr->expr_scan(this);
			list->push_back({formal, expr_, arg.by_name});
			expr_ = 0;
		  }
		  scope->ensure_aux_()->class_base_params = list;
	    }
      }
      if (net && !net->contassigns.empty()) {
	    std::vector<ivl_contassign_s>*list = new std::vector<ivl_contassign_s>;
	    list->reserve(net->contassigns.size());
	    for (const NetScope::contassign_t&cur : net->contassigns) {
		  ivl_contassign_s obj;
		  obj.lval = 0;
		  if (cur.lval) {
			assert(expr_ == 0);
			cur.lval->expr_scan(this);
			obj.lval = expr_;
			expr_ = 0;
		  }
		  assert(expr_ == 0);
		  cur.rval->expr_scan(this);
		  obj.rval = expr_;
		  expr_ = 0;
		  obj.driver = cur.driver;
		  obj.file = cur.get_file();
		  obj.lineno = cur.get_lineno();
		  obj.drive0 = cur.drive0;
		  obj.drive1 = cur.drive1;
		  obj.net_decl = cur.net_decl;
		  for (NetExpr*delay : cur.delays) {
			assert(expr_ == 0);
			delay->expr_scan(this);
			obj.delays.push_back(expr_);
			expr_ = 0;
		  }
		  list->push_back(obj);
	    }
	    scope->ensure_aux_()->contassigns = list;
      }
      if (net && !net->alias_stmts.empty()) {
	    auto*list = new std::vector<ivl_alias_stmt_s>;
	    std::function<bool(const net_alias_operand_t&, ivl_expr_t,
			       ivl_alias_operand_s&)> build_operand;
	    build_operand = [&](const net_alias_operand_t&src, ivl_expr_t value,
				ivl_alias_operand_s&out) -> bool {
		  if (!value) return false;
		  if (src.children.empty()) {
			if (!src.net) return false;
			ivl_signal_t sig = src.net->target_signal();
			if (!sig) return false;
			out.signal = sig;
			out.value = value;
			out.selects = src.selects;
			out.unpacked_parent = src.unpacked_parent;
			out.is_pattern = src.is_pattern;
			return true;
		  }
		  if (ivl_expr_type(value) != IVL_EX_CONCAT
		      || ivl_expr_parms(value) != src.children.size())
			return false;
		  out.signal = nullptr;
		  out.value = value;
		  out.selects = src.selects;
		  out.unpacked_parent = src.unpacked_parent;
		  out.is_pattern = src.is_pattern;
		  out.children.resize(src.children.size());
		  for (unsigned idx = 0; idx < src.children.size(); ++idx)
			if (!build_operand(src.children[idx],
					   ivl_expr_parm(value, idx),
					   out.children[idx]))
				  return false;
		  return true;
	    };
	    for (const NetScope::alias_stmt_t&cur : net->alias_stmts) {
		  ivl_alias_stmt_s obj;
		  bool valid = cur.operands.size() >= 2;
		  for (const net_alias_operand_t&op : cur.operands) {
			if (!op.value) { valid = false; break; }
			assert(expr_ == 0);
			op.value->expr_scan(this);
			ivl_expr_t value = expr_;
			expr_ = 0;
			ivl_alias_operand_s operand;
			if (!build_operand(op, value, operand)) {
			      valid = false;
			      break;
			}
			obj.operands.push_back(std::move(operand));
		  }
		  if (!valid) continue;
		  obj.file = cur.get_file();
		  obj.lineno = cur.get_lineno();
		  list->push_back(std::move(obj));
	    }
	    if (!list->empty()) scope->ensure_aux_()->alias_stmts = list;
	    else delete list;
      }
	/* Declared defaults of ordinary sequence formals (16.8, 37.51/37.53).
	   Translated here, once all scopes and signals exist. */
      if (net && !net->sequence_decls().empty()) {
	std::vector<std::vector<ivl_expr_t> >*list = nullptr;
	for (unsigned idx = 0; idx < net->sequence_decls().size(); idx += 1) {
	      unsigned nformal = net->sequence_decl_formal_count(idx);
	      for (unsigned formal = 0; formal < nformal; formal += 1) {
		    NetExpr*tmp = const_cast<NetScope*>(net)
			  ->take_sequence_decl_formal_default_net(idx, formal);
		    if (!tmp) continue;
		    if (!list) {
			  list = new std::vector<std::vector<ivl_expr_t> >;
			  list->resize(net->sequence_decls().size());
		    }
		    if ((*list)[idx].size() < nformal)
			  (*list)[idx].resize(nformal, 0);
		    assert(expr_ == 0);
		    tmp->expr_scan(this);
		    (*list)[idx][formal] = expr_;
		    expr_ = 0;
	      }
	}
	if (list)
	      scope->ensure_aux_()->sequence_formal_exprs = list;
      }
	/* Declared defaults of ordinary property formals (16.8, 37.49/37.51).
	   Translated here, once all scopes and signals exist. */
      if (net && net->property_decl_total_count() != 0) {
	std::vector<std::vector<ivl_expr_t> >*list = nullptr;
	for (unsigned idx = 0; idx < net->property_decl_total_count(); idx += 1) {
	      unsigned nformal = net->property_decl_formal_count(idx);
	      for (unsigned formal = 0; formal < nformal; formal += 1) {
		    NetExpr*tmp = const_cast<NetScope*>(net)
			  ->take_property_decl_formal_default_net(idx, formal);
		    if (!tmp) continue;
		    if (!list) {
			  list = new std::vector<std::vector<ivl_expr_t> >;
			  list->resize(net->property_decl_total_count());
		    }
		    if ((*list)[idx].size() < nformal)
			  (*list)[idx].resize(nformal, 0);
		    assert(expr_ == 0);
		    tmp->expr_scan(this);
		    (*list)[idx][formal] = expr_;
		    expr_ = 0;
	      }
	}
	if (list)
	      scope->ensure_aux_()->property_formal_exprs = list;
      }
	/* Parameter defaults and defparam r-values (37.28). */
      if (scope->aux_ && scope->aux_->param)
	    for (ivl_parameter_s&par : *scope->aux_->param) {
		  if (!par.default_net) continue;
		  assert(expr_ == 0);
		  par.default_net->expr_scan(this);
		  par.default_expr = expr_;
		  expr_ = 0;
		  par.default_net = 0;
	    }
      if (net && !net->defparams_kept.empty()) {
	    std::vector<ivl_defparam_s>*list = new std::vector<ivl_defparam_s>;
	    for (const NetScope::defparam_t&cur : net->defparams_kept) {
		  ivl_scope_t target = find_scope(des_, cur.target);
		  ivl_parameter_t par = target
			? scope_find_param(target, cur.name.str()) : 0;
		  if (!par || !cur.rhs_net) continue;
		  ivl_defparam_s obj;
		  assert(expr_ == 0);
		  cur.rhs_net->expr_scan(this);
		  obj.rhs = expr_;
		  expr_ = 0;
		  obj.param = par;
		  obj.file = cur.get_file();
		  obj.lineno = cur.get_lineno();
		  list->push_back(obj);
	    }
	    if (list->empty())
		  delete list;
	    else
		  scope->ensure_aux_()->defparams = list;
      }
	/* Port expression formals, for vpiLowConn (37.14). */
      if (net && !net->port_lowconns.empty()) {
	    std::vector<ivl_expr_t>*list = new std::vector<ivl_expr_t>(
		  net->port_lowconns.size(), (ivl_expr_t)0);
	    for (size_t idx = 0; idx < net->port_lowconns.size(); idx += 1) {
		  if (!net->port_lowconns[idx]) continue;
		  assert(expr_ == 0);
		  net->port_lowconns[idx]->expr_scan(this);
		  (*list)[idx] = expr_;
		  expr_ = 0;
	    }
	    scope->ensure_aux_()->port_lowconns = list;
      }
	/* Instance arrays declared here (37.11). */
      if (net && !net->vpi_inst_arrays.empty()) {
	    std::vector<ivl_inst_array_s>*list = new std::vector<ivl_inst_array_s>;
	    for (const NetScope::vpi_inst_array_t&cur : net->vpi_inst_arrays) {
		  ivl_inst_array_s arr;
		  arr.name = cur.name.str();
		  arr.left = cur.left;
		  arr.right = cur.right;
		  arr.ranges = cur.ranges;
		  for (NetScope*elem : cur.elements)
			arr.elements.push_back(find_scope(des_, elem));
		  for (NetExpr*conn : cur.conns) {
			assert(expr_ == 0);
			conn->expr_scan(this);
			arr.conns.push_back(expr_);
			expr_ = 0;
		  }
		  list->push_back(arr);
	    }
	    scope->ensure_aux_()->inst_arrays = list;
      }
	/* Port actuals, for vpiHighConn (37.14). */
      if (net && !net->port_highconns.empty()) {
	    std::vector<ivl_expr_t>*list = new std::vector<ivl_expr_t>(
		  net->port_highconns.size(), (ivl_expr_t)0);
	    for (size_t idx = 0; idx < net->port_highconns.size(); idx += 1) {
		  if (!net->port_highconns[idx]) continue;
		  assert(expr_ == 0);
		  net->port_highconns[idx]->expr_scan(this);
		  (*list)[idx] = expr_;
		  expr_ = 0;
	    }
	    scope->ensure_aux_()->port_highconns = list;
      }
	/* Interface port bindings, for their vpiRefObj connections. */
      if (net && !net->port_ifaces.empty()) {
	    std::vector<std::pair<ivl_scope_t, const char*> >*list =
		  new std::vector<std::pair<ivl_scope_t, const char*> >;
	    for (size_t idx = 0; idx < net->port_ifaces.size(); idx += 1) {
		  NetScope*inst = net->port_ifaces[idx].first;
		  perm_string modport = net->port_ifaces[idx].second;
		  list->push_back(std::make_pair(
			inst ? find_scope(des_, inst) : (ivl_scope_t)0,
			modport.nil() ? (const char*)0 : modport.str()));
	    }
	    scope->ensure_aux_()->port_ifaces = list;
      }
      if (unsigned cb_count = net->clocking_decl_count()) {
	    std::vector<std::vector<ivl_clocking_event_term_s> >*all =
		  new std::vector<std::vector<ivl_clocking_event_term_s> >(cb_count);
	    for (unsigned cb_idx = 0 ; cb_idx < cb_count ; cb_idx += 1) {
		  for (unsigned term_idx = 0
			   ; term_idx < net->clocking_event_term_count(cb_idx)
			   ; term_idx += 1) {
			const clocking_event_term_t*src =
			      net->clocking_event_term(cb_idx, term_idx);
			if (!src) continue;
			ivl_clocking_event_term_s dst;
			dst.edge = src->edge;
			dst.named = src->named;
			dst.expr = 0;
			dst.guard = 0;
			if (src->expr) {
			      assert(expr_ == 0);
			      src->expr->expr_scan(this);
			      dst.expr = expr_;
			      expr_ = 0;
			}
			if (src->guard) {
			      assert(expr_ == 0);
			      src->guard->expr_scan(this);
			      dst.guard = expr_;
			      expr_ = 0;
			}
			(*all)[cb_idx].push_back(dst);
		  }
		  scope->ensure_aux_()->clocking_event_terms = all;
	    }
	    std::vector<std::vector<ivl_expr_t> >*io_exprs = nullptr;
	    for (unsigned cb_idx = 0 ; cb_idx < cb_count ; cb_idx += 1) {
		  unsigned io_count = net->clocking_decl_io_count(cb_idx);
		  for (unsigned io_idx = 0 ; io_idx < io_count ; io_idx += 1) {
			NetExpr*tmp = net->clocking_decl_io_expr_node(cb_idx, io_idx);
			if (!tmp) continue;
			if (!io_exprs) {
			      io_exprs = new std::vector<std::vector<ivl_expr_t> >(cb_count);
			}
			if ((*io_exprs)[cb_idx].size() < io_count)
			      (*io_exprs)[cb_idx].resize(io_count, (ivl_expr_t)0);
			assert(expr_ == 0);
			tmp->expr_scan(this);
			(*io_exprs)[cb_idx][io_idx] = expr_;
			expr_ = 0;
		  }
	    }
	    if (io_exprs)
		  scope->ensure_aux_()->clocking_io_exprs = io_exprs;
      }
	/* Event-expression defaults of property and sequence formals
	   (IEEE 1800-2017 16.8/37.49/37.51, 2023 16.8/37.51/37.53). */
	      if (net && net->property_decl_total_count() != 0) {
    typedef std::vector<std::vector<ivl_clocking_event_term_s> > terms_by_formal_t;
    std::vector<terms_by_formal_t>*all = 0;
    for (unsigned idx = 0; idx < net->property_decl_total_count(); idx += 1) {
		  unsigned nformal = net->property_decl_formal_count(idx);
		  for (unsigned formal = 0; formal < nformal; formal += 1) {
			unsigned nterm = net->property_decl_formal_event_term_count(idx, formal);
			if (!nterm) continue;
			if (!all) {
			      all = new std::vector<terms_by_formal_t>(
				    net->property_decl_total_count());
			}
			if ((*all)[idx].size() < nformal)
			      (*all)[idx].resize(nformal);
			for (unsigned term = 0; term < nterm; term += 1) {
			      const clocking_event_term_t*src =
				    net->property_decl_formal_event_term(idx, formal, term);
			      if (!src) continue;
			      ivl_clocking_event_term_s dst;
			      dst.edge = src->edge;
			      dst.named = src->named;
			      dst.expr = 0;
			      dst.guard = 0;
			      if (src->expr) {
				    assert(expr_ == 0);
				    src->expr->expr_scan(this);
				    dst.expr = expr_;
				    expr_ = 0;
			      }
			      if (src->guard) {
				    assert(expr_ == 0);
				    src->guard->expr_scan(this);
				    dst.guard = expr_;
				    expr_ = 0;
			      }
			      (*all)[idx][formal].push_back(dst);
			}
		  }
	    }
	    if (all) scope->ensure_aux_()->property_formal_event_terms = all;
	}
	if (net && !net->sequence_decls().empty()) {
	    typedef std::vector<std::vector<ivl_clocking_event_term_s> > terms_by_formal_t;
	    std::vector<terms_by_formal_t>*all = 0;
	    for (unsigned idx = 0; idx < net->sequence_decls().size(); idx += 1) {
		  unsigned nformal = net->sequence_decl_formal_count(idx);
		  for (unsigned formal = 0; formal < nformal; formal += 1) {
			unsigned nterm = net->sequence_decl_formal_event_term_count(idx, formal);
			if (!nterm) continue;
			if (!all) {
			      all = new std::vector<terms_by_formal_t>(
				    net->sequence_decls().size());
			}
			if ((*all)[idx].size() < nformal)
			      (*all)[idx].resize(nformal);
			for (unsigned term = 0; term < nterm; term += 1) {
			      const clocking_event_term_t*src =
				    net->sequence_decl_formal_event_term(idx, formal, term);
			      if (!src) continue;
			      ivl_clocking_event_term_s dst;
			      dst.edge = src->edge;
			      dst.named = src->named;
			      dst.expr = 0;
			      dst.guard = 0;
			      if (src->expr) {
				    assert(expr_ == 0);
				    src->expr->expr_scan(this);
				    dst.expr = expr_;
				    expr_ = 0;
			      }
			      if (src->guard) {
				    assert(expr_ == 0);
				    src->guard->expr_scan(this);
				    dst.guard = expr_;
				    expr_ = 0;
			      }
			      (*all)[idx][formal].push_back(dst);
			}
		  }
	    }
	    if (all) scope->ensure_aux_()->sequence_formal_event_terms = all;
	}
      for (unsigned idx = 0; idx < scope->child_count_; idx += 1)
	    make_scope_contassigns_(scope->child[idx]);
}

bool dll_target::start_processes()
{
      for (ivl_scope_t scope : des_.packages)
	    make_scope_contassigns_(scope);
      for (ivl_scope_t scope : des_.roots)
	    make_scope_contassigns_(scope);

      if (!stream_processes_)
	    return true;
      assert(!stream_started_);
      assert(!stream_finished_);

      if (verbose_flag)
	    cout << " ... invoking incremental target design begin" << endl;
      stream_started_ = true;
      stream_result_ = (*target_begin_)(&des_);
      stream_begin_succeeded_ = stream_result_ == 0;
      /* Positive target results are ordinary code-generation diagnostics.
       * Only negative results represent an infrastructure failure in the
       * incremental handoff. Preserve that distinction for Design::emit(). */
      return stream_result_ >= 0;
}

bool dll_target::stream_process(ivl_process_t process)
{
      assert(stream_processes_);
      if (!stream_started_ || stream_finished_)
	    return false;

      /* The legacy one-shot target stops after its first diagnosed process.
       * A prior positive result is therefore a successful handoff that has
       * already finished with diagnostics, not a core lowering failure. */
      if (stream_result_ != 0)
	    return stream_result_ > 0;

      int rc = (*target_process_)(process);
      if (rc != 0) {
	    stream_result_ = rc;
	    return rc > 0;
      }
      return true;
}

bool dll_target::end_processes()
{
      if (!stream_processes_)
	    return true;
      if (!stream_started_ || stream_finished_)
	    return false;
	if (!stream_begin_succeeded_) {
	    stream_finished_ = true;
	    return stream_result_ > 0;
	}

      int prior_result = stream_result_;
      int end_result = (*target_end_)(&des_);
      stream_finished_ = true;
	/* A finalize/write infrastructure failure must not be hidden by an
	 * earlier positive code-generation diagnostic count. */
      stream_result_ = end_result < 0 ? end_result
	    : prior_result != 0 ? prior_result : end_result;
	return stream_result_ >= 0;
}

/*
 * Here ivl is telling us that the design is scanned completely, and
 * here is where we call the API to process the constructed design.
 */
int dll_target::end_design(const Design*)
{
      int rc;
      if (stream_processes_) {
	    if (stream_result_ != 0)
		  rc = stream_result_;
	    else if (errors != 0)
		  rc = errors;
	    else
		  rc = stream_result_;
      } else if (errors == 0) {
	    if (verbose_flag) {
		  cout << " ... invoking target_design" << endl;
	    }

	    rc = (target_)(&des_);
      } else {
	    if (verbose_flag) {
		  cout << " ... skipping target_design due to errors." << endl;
	    }
	    rc = errors;
      }

      ivl_dlclose(dll_);
      return rc;
}

void dll_target::switch_attributes(struct ivl_switch_s *obj,
				   const NetNode*net)
{
      obj->nattr = net->attr_cnt();
      obj->attr  = fill_in_attributes(net);
}

void dll_target::logic_attributes(struct ivl_net_logic_s *obj,
				  const NetNode*net)
{
      obj->nattr = net->attr_cnt();
      obj->attr  = fill_in_attributes(net);
}

void dll_target::fill_delays_(ivl_expr_t*delay, const NetObj*net)
{
      delay[0] = 0;
      delay[1] = 0;
      delay[2] = 0;

	/* Translate delay expressions to ivl_target form. Try to
	   preserve pointer equality, not as a rule but to save on
	   expression trees. */
      if (net->rise_time()) {
	    expr_ = 0;
	    net->rise_time()->expr_scan(this);
	    delay[0] = expr_;
	    expr_ = 0;
      }
      if (net->fall_time()) {
	    if (net->fall_time() == net->rise_time()) {
		  delay[1] = delay[0];
	    } else {
		  expr_ = 0;
		  net->fall_time()->expr_scan(this);
		  delay[1] = expr_;
		  expr_ = 0;
	    }
      }
      if (net->decay_time()) {
	    if (net->decay_time() == net->rise_time()) {
		  delay[2] = delay[0];
	    } else {
		  expr_ = 0;
		  net->decay_time()->expr_scan(this);
		  delay[2] = expr_;
		  expr_ = 0;
	    }
      }
}

ivl_expr_t* dll_target::make_sparse_delays_(const NetObj*net)
{
      if (!net->rise_time() && !net->fall_time() && !net->decay_time())
	    return 0;

	/* Delay-bearing target records are uncommon. Keep the common record
	 * compact and allocate the complete transition tuple only when one of
	 * its source expressions exists. Value initialization supplies the
	 * absent transitions before fill_delays_ preserves shared-expression
	 * pointer identity. */
      ivl_expr_t*delay = new ivl_expr_t[3]();
      fill_delays_(delay, net);
      return delay;
}

void dll_target::make_logic_delays_(struct ivl_net_logic_s*obj,
                                    const NetObj*net)
{
      obj->delay = make_sparse_delays_(net);
}

void dll_target::make_switch_delays_(struct ivl_switch_s*obj,
                                    const NetObj*net)
{
      fill_delays_(obj->delay, net);
}

void dll_target::make_lpm_delays_(struct ivl_lpm_s*obj,
				  const NetObj*net)
{
      obj->delay = make_sparse_delays_(net);
}

void dll_target::make_const_delays_(struct ivl_net_const_s*obj,
				    const NetObj*net)
{
      obj->delay = make_sparse_delays_(net);
}

bool dll_target::branch(const NetBranch*net)
{
      struct ivl_branch_s*obj = net->target_obj();
      ivl_assert(*net, net->pin_count() == 2);

      assert(net->pin(0).nexus()->t_cookie());
      obj->pins[0] = net->pin(0).nexus()->t_cookie();
      nexus_bra_add(obj->pins[0], obj, 0);

      assert(net->pin(1).nexus()->t_cookie());
      obj->pins[1] = net->pin(1).nexus()->t_cookie();
      nexus_bra_add(obj->pins[1], obj, 1);

      obj->island = net->get_island();

      return true;
}

/*
 * Add a bufz object to the scope that contains it.
 *
 * Note that in the ivl_target API a BUFZ device is a special kind of
 * ivl_net_logic_t device, so create an ivl_net_logic_t cookie to
 * handle it.
 */
bool dll_target::bufz(const NetBUFZ*net)
{
      struct ivl_net_logic_s *obj = new struct ivl_net_logic_s;

      assert(net->pin_count() == 2);

      obj->type_ = net->transparent()? IVL_LO_BUFT : IVL_LO_BUFZ;
      obj->width_= net->width();
      obj->is_cassign = 0;
      obj->is_port_buffer = net->port_info_index() >= 0;
      obj->is_reactive_output = net->reactive_output();
      obj->delay_is_per_bit = net->per_bit_delay();
      obj->delay_is_whole_vector = net->whole_vector_delay();
      obj->active_preload = net->active_preload();
      ivl_assert(*net, !(obj->delay_is_per_bit
			 && obj->delay_is_whole_vector));
      obj->npins_= 2;
      obj->pins_ = new ivl_nexus_t[2];
      FILE_NAME(obj, net);

	/* Get the ivl_nexus_t objects connected to the two pins.

	   (We know a priori that the ivl_nexus_t objects have been
	   allocated, because the signals have been scanned before
	   me. This saves me the trouble of allocating them.) */

      assert(net->pin(0).nexus()->t_cookie());
      obj->pins_[0] = net->pin(0).nexus()->t_cookie();
      ivl_nexus_ptr_t out_ptr = nexus_log_add(obj->pins_[0], obj, 0);

      out_ptr->drive0 = net->pin(0).drive0();
      out_ptr->drive1 = net->pin(0).drive1();

      assert(net->pin(1).nexus()->t_cookie());
      obj->pins_[1] = net->pin(1).nexus()->t_cookie();
      nexus_log_add(obj->pins_[1], obj, 1);

	/* Attach the logic device to the scope that contains it. */

      assert(net->scope());
      ivl_scope_t scop = find_scope(des_, net->scope());
      assert(scop);

      obj->scope_ = scop;

      obj->name_ = net->name();
      logic_attributes(obj, net);

      make_logic_delays_(obj, net);

      scope_add_logic(scop, obj);

	// Add bufz to the corresponding port_info entry,
	// if it is an input / output buffer
	// This is needed for the SDF interconnect feature
      // to access the buffers directly from the port_info
      if (obj->is_port_buffer) {
	    NetScope*source_scope = const_cast<NetScope*>(net->scope());
	    source_scope->get_module_port_info(net->port_info_index())->buffer = obj;
      }

      return true;
}

bool dll_target::class_type(const NetScope*in_scope, netclass_t*net)
{
      ivl_scope_t use_scope = find_scope(des_, in_scope);
      ivl_scope_aux_s*aux = use_scope->ensure_aux_();
      if (!aux->classes)
	    aux->classes = new vector<ivl_type_t>();
      aux->classes->push_back(net);
      return true;
}

bool dll_target::enumeration(const NetScope*in_scope, netenum_t*net)
{
      ivl_scope_t use_scope = find_scope(des_, in_scope);
	// A scope can be reached through more than one type-emission path
	// (notably a class method and its owning specialization). The enum
	// typespec is identified by NET, so emitting that same object twice
	// creates duplicate labels in the VVP program. Keep one entry per
	// typespec while preserving declaration order.
      ivl_scope_aux_s*aux = use_scope->ensure_aux_();
      if (!aux->enumerations_)
	    aux->enumerations_ = new vector<ivl_enumtype_t>();

	vector<ivl_enumtype_t>&enumerations = *aux->enumerations_;
      for (std::vector<ivl_enumtype_t>::const_iterator cur =
		 enumerations.begin()
		 ; cur != enumerations.end() ; ++cur)
	    if (*cur == net)
		  return true;
      enumerations.push_back(net);
      return true;
}

ivl_event_t dll_target::find_event_(const NetEvent*net)
{
      ivl_scope_t scope = lookup_scope_(net->scope());
      if (!scope)
	    return 0;

      ivl_scope_objects_s*objects = scope->objects_();
      if (!objects)
	    return 0;
      for (unsigned idx = 0; idx < objects->nevent_; idx += 1) {
	    ivl_event_t event = objects->event_[idx];
	    if (strcmp(net->name(), event->name) == 0)
		  return event;
      }
      return 0;
}

bool dll_target::finalize_event_pins_(const NetEvent*net)
{
      ivl_event_t event = find_event_(net);
      if (!event) {
	    cerr << net->get_fileline() << ": internal error: target event `"
		 << net->name() << "' was not materialized." << endl;
	    return false;
      }

      if (event->pins_finalized)
	    return true;
      event->pins_finalized = true;

      unsigned iany = 0;
      unsigned ineg = event->nany;
      unsigned ipos = ineg + event->nneg;
      unsigned iedg = ipos + event->npos;
      unsigned count = iedg + event->nedg;
      unsigned missing = 0;

      for (unsigned idx = 0; idx < net->nprobe(); idx += 1) {
	    const NetEvProbe*probe = net->probe(idx);
	    if (probe->vif_validity()) {
		  const Nexus*validity = probe->vif_validity()->pin(0).nexus();
		  event->vif_validity = validity ? validity->t_cookie() : 0;
		  if (!event->vif_validity)
			missing += 1;
	    }
	    unsigned base = 0;

	    switch (probe->edge()) {
		case NetEvProbe::ANYEDGE:
		  base = iany;
		  iany += probe->pin_count();
		  break;
		case NetEvProbe::NEGEDGE:
		  base = ineg;
		  ineg += probe->pin_count();
		  break;
		case NetEvProbe::POSEDGE:
		  base = ipos;
		  ipos += probe->pin_count();
		  break;
		case NetEvProbe::EDGE:
		  base = iedg;
		  iedg += probe->pin_count();
		  break;
	    }

	    if (base > count || probe->pin_count() > count - base) {
		  missing += probe->pin_count();
		  continue;
	    }
	    for (unsigned bit = 0; bit < probe->pin_count(); bit += 1) {
		  const Nexus*source = probe->pin(bit).nexus();
		  ivl_nexus_t nexus = source ? source->t_cookie() : 0;
		  if (event->pins)
			event->pins[base + bit] = nexus;
		  if (!nexus)
			missing += 1;
	    }
      }

      bool layout_ok = iany == event->nany
	    && ineg == event->nany + event->nneg
	    && ipos == event->nany + event->nneg + event->npos
	    && iedg == event->nany + event->nneg + event->npos + event->nedg;
      if (!layout_ok || missing) {
	    cerr << net->get_fileline() << ": internal error: target event `"
		 << net->name() << "' has " << missing
		 << " unmaterialized nexus pin(s)." << endl;
	    return false;
      }
      return true;
}

bool dll_target::validate_scope_event_pins_(ivl_scope_t scope) const
{
      bool flag = true;
      ivl_scope_objects_s*objects = scope->objects_();
      unsigned nevent = objects ? objects->nevent_ : 0;
      for (unsigned idx = 0; idx < nevent; idx += 1) {
	    ivl_event_t event = objects->event_[idx];
	    unsigned count = event->nany + event->nneg
		  + event->npos + event->nedg;
	    unsigned missing = 0;
	    if (count && !event->pins) {
		  missing = count;
	    } else {
		  for (unsigned pin = 0; pin < count; pin += 1)
			if (!event->pins[pin])
			      missing += 1;
	    }

	    if ((count && !event->pins_finalized) || missing) {
		  cerr << event->file << ":" << event->lineno
		       << ": internal error: target event `" << event->name
		       << "' was not finalized (" << missing
		       << " missing nexus pin(s))." << endl;
		  flag = false;
	    }
      }

      for (unsigned idx = 0; idx < scope->child_count_; idx += 1) {
	    bool child_flag = validate_scope_event_pins_(scope->child[idx]);
	    flag = child_flag && flag;
      }
      return flag;
}

bool dll_target::end_nodes()
{
      bool flag = true;
      for (vector<ivl_scope_t>::const_iterator cur = des_.packages.begin();
	   cur != des_.packages.end(); ++cur) {
	    bool scope_flag = validate_scope_event_pins_(*cur);
	    flag = scope_flag && flag;
      }
      for (vector<ivl_scope_t>::const_iterator cur = des_.roots.begin();
	   cur != des_.roots.end(); ++cur) {
	    bool scope_flag = validate_scope_event_pins_(*cur);
	    flag = scope_flag && flag;
      }
      return flag;
}

/* Events are emitted before the signals in their scope. Dynamic class
 * property selectors are expressions attached to an event, so make the
 * signals read by those expressions available before exporting the
 * expression. The normal signal pass is idempotent and will finish the
 * remaining scope signals and delay paths later. */
static void materialize_event_selector_signals_(dll_target*target,
						 const NetExpr*expr)
{
      NexusSet*inputs = expr->nex_input();
      for (size_t idx = 0 ; idx < inputs->size() ; idx += 1) {
	    const Nexus*nex = (*inputs)[idx].lnk.nexus();
	    for (const Link*cur = nex->first_nlink()
		       ; cur ; cur = cur->next_nlink()) {
		  const NetNet*sig = dynamic_cast<const NetNet*>(cur->get_obj());
		  if (sig) {
			target->scope(sig->scope());
			target->signal(sig);
		  }
	    }
      }
      delete inputs;
}

/* Dynamic mutation descriptors retain pointers into an observer expression.
 * Locate the matching exported child by that exact frontend identity; source
 * location or structural equality would merge distinct function calls. */
static ivl_expr_t find_event_observer_child_(ivl_expr_t expr,
					      const NetExpr*origin)
{
      if (!expr || !origin)
	    return 0;
      if (expr->origin_ == origin)
	    return expr;

      ivl_expr_t found = 0;
      auto find = [&](ivl_expr_t child) {
	    if (!found)
		  found = find_event_observer_child_(child, origin);
      };
      switch (expr->type_) {
	case IVL_EX_BINARY:
	    find(expr->u_.binary_.lef_); find(expr->u_.binary_.rig_); break;
	case IVL_EX_UNARY:
	    find(expr->u_.unary_.sub_); break;
	case IVL_EX_CONCAT:
	    for (unsigned idx = 0 ; idx < expr->u_.concat_.parms ; ++idx)
		  find(expr->u_.concat_.parm[idx]);
	    break;
	case IVL_EX_TERNARY:
	    find(expr->u_.ternary_.cond); find(expr->u_.ternary_.true_e);
	    find(expr->u_.ternary_.false_e); break;
	case IVL_EX_SELECT:
	    find(expr->u_.select_.expr_); find(expr->u_.select_.base_); break;
	case IVL_EX_PROPERTY:
	    if (expr->property_signal_)
		  find(expr->u_.property_.index);
	    else {
		  find(expr->u_.property_.source.base);
		  find(expr->u_.property_.index);
	    }
	    break;
	case IVL_EX_SIGNAL:
	    find(expr->u_.signal_.word); break;
	case IVL_EX_SFUNC:
	    for (unsigned idx = 0 ; idx < expr->u_.sfunc_.parms ; ++idx)
		  find(expr->u_.sfunc_.parm[idx]);
	    break;
	case IVL_EX_UFUNC:
	    for (unsigned idx = 0 ; idx < expr->u_.ufunc_.parms ; ++idx)
		  find(expr->u_.ufunc_.parm[idx]);
	    break;
	default:
	    break;
      }
      return found;
}

void dll_target::event(const NetEvent*net)
{
      ivl_scope_t scop = find_scope(des_, net->scope());
      assert(scop);
      ivl_scope_objects_s*objects = scop->objects_();
      unsigned nevent = objects ? objects->nevent_ : 0;
      for (unsigned idx = 0 ; idx < nevent ; idx += 1) {
            if (strcmp(ivl_event_basename(objects->event_[idx]), net->name()) == 0)
                  return;
      }

      struct ivl_event_s *obj = new struct ivl_event_s;

      FILE_NAME(obj, net);

      obj->name = net->name();
      obj->scope = scop;
      obj->lifetime = net->lifetime_override();
      obj->class_declaration = net->scope()->type() == NetScope::CLASS
			    && net->is_declared_event();
      // Keep an otherwise unused instance event available to VPI without
      // giving it an additional named-event functor in the class scope.
      obj->declaration_only = net->is_class_event() && !net->is_event_array()
			   && !net->nwait() && !net->ntrig()
			   && !net->nnb_trig() && !net->nexpr();
      scope_add_event(scop, obj);

      obj->nany = 0;
      obj->nneg = 0;
      obj->npos = 0;
      obj->nedg = 0;
      obj->any_is_obj_handle_change.clear();
      obj->pins_finalized = false;
      obj->is_vif_posedge = false;
      obj->is_vif_negedge = false;
      obj->is_vif_anyedge = false;
      obj->vif_N = 0;
      obj->vif_M = 0;
      obj->vif_member_word = UINT_MAX;
      obj->vif_pre_N = UINT_MAX;
      obj->vif_root_pin = 0;
      obj->vif_object_expr = 0;
      obj->vif_validity = 0;
      obj->is_obj_mutation = false;
      obj->obj_N = UINT_MAX;
      obj->obj_pre_N = UINT_MAX;
      obj->obj_mutation_paths.clear();
      obj->observer_expr = 0;
      obj->observer_edge = NetEvProbe::ANYEDGE;
      obj->is_array = net->is_event_array();
      obj->array_base = net->array_base_slot();
      obj->array_count = net->array_count();
      obj->array_msb = net->array_msb();
      obj->array_lsb = net->array_lsb();

      if (net->nprobe() >= 1) {

	    for (unsigned idx = 0 ;  idx < net->nprobe() ;  idx += 1) {
		  const NetEvProbe*pr = net->probe(idx);
		  if (const NetExpr*observer_expr = pr->event_observer_expr()) {
			assert(obj->observer_expr == 0);
			materialize_event_selector_signals_(this, observer_expr);
			assert(expr_ == 0);
			observer_expr->expr_scan(this);
			obj->observer_expr = expr_;
                        obj->observer_edge = pr->event_observer_edge();
			expr_ = 0;
		  }
		  if (const NetExpr*vif_expr = pr->vif_object_expr()) {
			assert(obj->vif_object_expr == 0);
			materialize_event_selector_signals_(this, vif_expr);
			/* Events are exported before ordinary scope traversal. The
			 * selected child's concrete parent/child scope pairs must exist
			 * before the expression is scanned into the target event. */
			if (const NetESFunc*nested =
			      dynamic_cast<const NetESFunc*>(vif_expr)) {
			  if (strcmp(nested->name(), "$ivl_vif_nested_value") == 0)
			    for (unsigned parm = 1; parm < nested->nparms(); ++parm)
			      if (const NetEScope*instance =
				    dynamic_cast<const NetEScope*>(nested->parm(parm)))
				scope(instance->scope());
			}
			assert(expr_ == 0);
			vif_expr->expr_scan(this);
			obj->vif_object_expr = expr_;
			expr_ = 0;
		  }
		  if (pr->vif_validity()) {
			const Nexus*nex = pr->vif_validity()->pin(0).nexus();
			obj->vif_validity = nex ? nex->t_cookie() : 0;
		  }
		  if (pr->is_obj_mutation()) {
			assert(pr->edge() == NetEvProbe::ANYEDGE);
			for (unsigned pidx = 0 ; pidx < pr->obj_mutation_count();
			     pidx += 1) {
			      ivl_obj_mutation_path_s path;
			      path.obj_N = pr->obj_mutation_N(pidx);
			      path.obj_pre_N = pr->obj_mutation_pre_N(pidx);
			      path.root_pin = obj->nany
				    + pr->obj_mutation_root_pin(pidx);
			      path.property_N =
				    pr->obj_mutation_property_N(pidx);
			      path.property_word =
				    pr->obj_mutation_property_word(pidx);
			      path.property_word_expr = 0;
			      if (const NetExpr*word_expr =
				  pr->obj_mutation_property_word_expr(pidx)) {
				    path.property_word_expr = find_event_observer_child_(
					  obj->observer_expr,
					  pr->obj_mutation_property_word_observer_expr(pidx));
                                    assert(!obj->observer_expr || path.property_word_expr);
				    if (!path.property_word_expr) {
					  materialize_event_selector_signals_(this, word_expr);
					  assert(expr_ == 0);
					  word_expr->expr_scan(this);
					  path.property_word_expr = expr_;
					  expr_ = 0;
				    }
			      }
			      path.property_bit =
				    pr->obj_mutation_property_bit(pidx);
			      path.property_bit_expr = 0;
			      if (const NetExpr*bit_expr =
				  pr->obj_mutation_property_bit_expr(pidx)) {
				    path.property_bit_expr = find_event_observer_child_(
					  obj->observer_expr,
					  pr->obj_mutation_property_bit_observer_expr(pidx));
                                    assert(!obj->observer_expr || path.property_bit_expr);
				    if (!path.property_bit_expr) {
					  materialize_event_selector_signals_(this, bit_expr);
					  assert(expr_ == 0);
					  bit_expr->expr_scan(this);
					  path.property_bit_expr = expr_;
					  expr_ = 0;
				    }
			      }
			      path.owner_expr = 0;
			      if (const NetExpr*owner_expr =
				  pr->obj_mutation_owner_expr(pidx)) {
				    path.owner_expr = find_event_observer_child_(
					  obj->observer_expr,
					  pr->obj_mutation_owner_observer_expr(pidx));
                                    assert(!obj->observer_expr || path.owner_expr);
				    if (!path.owner_expr) {
					  materialize_event_selector_signals_(this, owner_expr);
					  assert(expr_ == 0);
					  owner_expr->expr_scan(this);
					  path.owner_expr = expr_;
					  expr_ = 0;
				    }
			      }
			      bool duplicate = false;
			      for (unsigned old = 0 ; old < obj->obj_mutation_paths.size();
				   old += 1) {
				    const ivl_obj_mutation_path_s&prior =
					  obj->obj_mutation_paths[old];
				    if (prior.obj_N == path.obj_N
					&& prior.obj_pre_N == path.obj_pre_N
					&& prior.root_pin == path.root_pin
					&& prior.property_N == path.property_N
					&& prior.property_word == path.property_word
					&& prior.property_word_expr
					      == path.property_word_expr
					&& prior.property_bit == path.property_bit
					&& prior.property_bit_expr
					      == path.property_bit_expr
					&& prior.owner_expr == path.owner_expr) {
					  duplicate = true;
					  break;
				    }
			      }
			      if (!duplicate)
				    obj->obj_mutation_paths.push_back(path);
			}
			obj->is_obj_mutation = !obj->obj_mutation_paths.empty();
			if (obj->is_obj_mutation) {
			      obj->obj_N = obj->obj_mutation_paths.front().obj_N;
			      obj->obj_pre_N =
				    obj->obj_mutation_paths.front().obj_pre_N;
			}
		  }
		  switch (pr->edge()) {
		      case NetEvProbe::ANYEDGE:
			for (unsigned pin = 0; pin < pr->pin_count(); pin += 1)
			      obj->any_is_obj_handle_change.push_back(
				    pr->is_obj_handle_change());
			obj->nany += pr->pin_count();
			if (pr->is_vif_anyedge()) {
			      obj->is_vif_anyedge = true;
			      obj->vif_N = pr->vif_N();
			      obj->vif_M = pr->vif_M();
			      obj->vif_member_word = pr->vif_member_word();
			      obj->vif_pre_N = pr->vif_pre_N();
			      obj->vif_path = pr->vif_path();
			      obj->vif_root_pin = pr->vif_root_pin();
			}
			break;
		      case NetEvProbe::NEGEDGE:
			obj->nneg += pr->pin_count();
			if (pr->is_vif_negedge()) {
			      obj->is_vif_negedge = true;
			      obj->vif_N = pr->vif_N();
			      obj->vif_M = pr->vif_M();
			      obj->vif_member_word = pr->vif_member_word();
			      obj->vif_pre_N = pr->vif_pre_N();
			      obj->vif_path = pr->vif_path();
			      obj->vif_root_pin = pr->vif_root_pin();
			}
			break;
		      case NetEvProbe::POSEDGE:
			obj->npos += pr->pin_count();
			if (pr->is_vif_posedge()) {
			      obj->is_vif_posedge = true;
			      obj->vif_N = pr->vif_N();
			      obj->vif_M = pr->vif_M();
			      obj->vif_member_word = pr->vif_member_word();
			      obj->vif_pre_N = pr->vif_pre_N();
			      obj->vif_path = pr->vif_path();
			      obj->vif_root_pin = pr->vif_root_pin();
			}
			break;
		      case NetEvProbe::EDGE:
			obj->nedg += pr->pin_count();
			break;
		  }
	    }

	    unsigned npins = obj->nany + obj->nneg + obj->npos + obj->nedg;
	    assert(obj->any_is_obj_handle_change.size() == obj->nany);
	    obj->pins = static_cast<ivl_nexus_t*>(calloc(npins, sizeof(ivl_nexus_t)));

      } else {
	    obj->pins  = 0;
      }

}

void dll_target::logic(const NetLogic*net)
{
      struct ivl_net_logic_s *obj = new struct ivl_net_logic_s;

      obj->width_ = net->width();
      obj->is_port_buffer = 0;
      obj->event_synchronous = net->event_synchronous();
      obj->signed_xz_mask = net->signed_xz_mask();

      FILE_NAME(obj, net);

      switch (net->type()) {
	  case NetLogic::AND:
	    obj->type_ = IVL_LO_AND;
	    break;
	  case NetLogic::BUF:
	    obj->type_ = IVL_LO_BUF;
	    break;
	  case NetLogic::BUFIF0:
	    obj->type_ = IVL_LO_BUFIF0;
	    break;
	  case NetLogic::BUFIF1:
	    obj->type_ = IVL_LO_BUFIF1;
	    break;
	  case NetLogic::CMOS:
	    obj->type_ = IVL_LO_CMOS;
	    break;
	  case NetLogic::EQUIV:
	    obj->type_ = IVL_LO_EQUIV;
	    break;
	  case NetLogic::IMPL:
	    obj->type_ = IVL_LO_IMPL;
	    break;
	  case NetLogic::NAND:
	    obj->type_ = IVL_LO_NAND;
	    break;
	  case NetLogic::NMOS:
	    obj->type_ = IVL_LO_NMOS;
	    break;
	  case NetLogic::NOR:
	    obj->type_ = IVL_LO_NOR;
	    break;
	  case NetLogic::NOT:
	    obj->type_ = IVL_LO_NOT;
	    break;
	  case NetLogic::NOTIF0:
	    obj->type_ = IVL_LO_NOTIF0;
	    break;
	  case NetLogic::NOTIF1:
	    obj->type_ = IVL_LO_NOTIF1;
	    break;
	  case NetLogic::OR:
	    obj->type_ = IVL_LO_OR;
	    break;
	  case NetLogic::PULLDOWN:
	    obj->type_ = IVL_LO_PULLDOWN;
	    break;
	  case NetLogic::PULLUP:
	    obj->type_ = IVL_LO_PULLUP;
	    break;
	  case NetLogic::TRIREG:
	    obj->type_ = IVL_LO_TRIREG;
	    break;
	  case NetLogic::RCMOS:
	    obj->type_ = IVL_LO_RCMOS;
	    break;
	  case NetLogic::RNMOS:
	    obj->type_ = IVL_LO_RNMOS;
	    break;
	  case NetLogic::RPMOS:
	    obj->type_ = IVL_LO_RPMOS;
	    break;
	  case NetLogic::PMOS:
	    obj->type_ = IVL_LO_PMOS;
	    break;
	  case NetLogic::XNOR:
	    obj->type_ = IVL_LO_XNOR;
	    break;
	  case NetLogic::XOR:
	    obj->type_ = IVL_LO_XOR;
	    break;
	  default:
	    assert(0);
	    obj->type_ = IVL_LO_NONE;
	    break;
      }
	/* Some of the logical gates are used to represent operators in a
	 * continuous assignment, so set a flag if that is the case. */
      obj->is_cassign = net->is_cassign();

	/* Connect all the ivl_nexus_t objects to the pins of the
	   device. */

      obj->npins_ = net->pin_count();
      obj->pins_ = new ivl_nexus_t[obj->npins_];

      for (unsigned idx = 0 ;  idx < obj->npins_ ;  idx += 1) {
	    const Nexus*nex = net->pin(idx).nexus();
	    assert(nex->t_cookie());
	    obj->pins_[idx] = nex->t_cookie();
	    ivl_nexus_ptr_t tmp = nexus_log_add(obj->pins_[idx], obj, idx);
	    if (idx == 0) {
		  tmp->drive0 = net->pin(0).drive0();
		  tmp->drive1 = net->pin(0).drive1();
	    }
      }

      assert(net->scope());
      ivl_scope_t scop = find_scope(des_, net->scope());
      assert(scop);

      obj->scope_= scop;
      obj->name_ = net->name();

      logic_attributes(obj, net);

      make_logic_delays_(obj, net);

      scope_add_logic(scop, obj);
}

bool dll_target::tran(const NetTran*net)
{
      struct ivl_switch_s*obj = new struct ivl_switch_s;
      obj->type = net->type();
      obj->is_primitive = net->is_primitive();
      obj->width = net->vector_width();
      obj->part = 0;
      obj->offset = 0;
      obj->port_info_index = net->port_info_index();
      obj->port_component_index = net->port_component_index();
      obj->name = net->name();
      obj->scope = find_scope(des_, net->scope());
      obj->island = net->get_island();
      assert(obj->scope);
      assert(obj->island);
      FILE_NAME(obj, net);

      const Nexus*nex;

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());
      obj->pins[0] = nex->t_cookie();

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());
      obj->pins[1] = nex->t_cookie();

      nexus_switch_add(obj->pins[0], obj, 0);
      nexus_switch_add(obj->pins[1], obj, 1);

      if (net->pin_count() > 2) {
	    nex = net->pin(2).nexus();
	    assert(nex->t_cookie());
	    obj->pins[2] = nex->t_cookie();
	    nexus_switch_add(obj->pins[2], obj, 2);
      } else {
	    obj->pins[2] = 0;
      }

      if (obj->type == IVL_SW_TRAN_VP) {
	    obj->part  = net->part_width();
	    obj->offset= net->part_offset();
      }

      switch_attributes(obj, net);
      make_switch_delays_(obj, net);
      scope_add_switch(obj->scope, obj);

      return true;
}

bool dll_target::substitute(const NetSubstitute*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_SUBSTITUTE;
      obj->name = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();
      obj->u_.substitute.base = net->base();
      obj->u_.substitute.signed_flag = net->signed_flag();

      obj->u_.substitute.q = net->pin(0).nexus()->t_cookie();
      obj->u_.substitute.a = net->pin(1).nexus()->t_cookie();
      obj->u_.substitute.s = net->pin(2).nexus()->t_cookie();
      obj->u_.substitute.b = net->has_variable_base()
	    ? net->pin(3).nexus()->t_cookie() : 0;
      nexus_lpm_add(obj->u_.substitute.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);
      nexus_lpm_add(obj->u_.substitute.a, obj, 0, IVL_DR_HiZ,    IVL_DR_HiZ);
      nexus_lpm_add(obj->u_.substitute.s, obj, 0, IVL_DR_HiZ,    IVL_DR_HiZ);
      if (obj->u_.substitute.b)
	    nexus_lpm_add(obj->u_.substitute.b, obj, 0,
			  IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);
      scope_add_lpm(obj->scope, obj);

      return true;
}

bool dll_target::sign_extend(const NetSignExtend*net)
{
      struct ivl_lpm_s*obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_SIGN_EXT;
      obj->width = net->width();
      obj->name = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      const Nexus*nex;

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.reduce.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.reduce.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());

      obj->u_.reduce.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.reduce.a, obj, 1, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

bool dll_target::vif_proxy(const NetVifProxy*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_VIF_PROXY;
      obj->name = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);
      obj->width = net->width();
      obj->delay = 0;

      obj->u_.vif_proxy.q = net->pin(0).nexus()->t_cookie();
      obj->u_.vif_proxy.root = net->pin(1).nexus()->t_cookie();
      const Nexus*valid_nexus = net->pin(2).nexus();
      obj->u_.vif_proxy.valid = valid_nexus ? valid_nexus->t_cookie() : 0;
      obj->u_.vif_proxy.root_word = net->root_word();
      obj->u_.vif_proxy.member = net->member();
      obj->u_.vif_proxy.word = net->word();
      obj->u_.vif_proxy.struct_leaf_type = net->struct_leaf_type();
      obj->u_.vif_proxy.path_count = net->path().size();
      obj->u_.vif_proxy.path = obj->u_.vif_proxy.path_count
            ? new unsigned[obj->u_.vif_proxy.path_count] : 0;
      for (unsigned idx = 0; idx < obj->u_.vif_proxy.path_count; ++idx)
            obj->u_.vif_proxy.path[idx] = net->path()[idx];

      nexus_lpm_add(obj->u_.vif_proxy.q, obj, 0,
                    IVL_DR_STRONG, IVL_DR_STRONG);
      nexus_lpm_add(obj->u_.vif_proxy.root, obj, 1,
                    IVL_DR_HiZ, IVL_DR_HiZ);
      if (obj->u_.vif_proxy.valid)
            nexus_lpm_add(obj->u_.vif_proxy.valid, obj, 2,
                          IVL_DR_STRONG, IVL_DR_STRONG);
      scope_add_lpm(obj->scope, obj);
      return true;
}

bool dll_target::ureduce(const NetUReduce*net)
{
      struct ivl_lpm_s*obj = new struct ivl_lpm_s;
      switch (net->type()) {
	  case NetUReduce::NONE:
	    assert(0);
	    delete obj;
	    return false;
	  case NetUReduce::AND:
	    obj->type = IVL_LPM_RE_AND;
	    break;
	  case NetUReduce::OR:
	    obj->type = IVL_LPM_RE_OR;
	    break;
	  case NetUReduce::XOR:
	    obj->type = IVL_LPM_RE_XOR;
	    break;
	  case NetUReduce::NAND:
	    obj->type = IVL_LPM_RE_NAND;
	    break;
	  case NetUReduce::NOR:
	    obj->type = IVL_LPM_RE_NOR;
	    break;
	  case NetUReduce::XNOR:
	    obj->type = IVL_LPM_RE_XNOR;
	    break;
      }

      obj->reduce_signed_xz = net->signed_xz();
      obj->name = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();

      const Nexus*nex;

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.reduce.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.reduce.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());

      obj->u_.reduce.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.reduce.a, obj, 1, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

void dll_target::net_case_cmp(const NetCaseCmp*net)
{
      struct ivl_lpm_s*obj = new struct ivl_lpm_s;
      switch (net->kind()) {
	  case NetCaseCmp::EEQ:
	    obj->type = IVL_LPM_CMP_EEQ;
	    break;
	  case NetCaseCmp::NEQ:
	    obj->type = IVL_LPM_CMP_NEE;
	    break;
	  case NetCaseCmp::WEQ:
	    obj->type = IVL_LPM_CMP_WEQ;
	    break;
	  case NetCaseCmp::WNE:
	    obj->type = IVL_LPM_CMP_WNE;
	    break;
	  case NetCaseCmp::XEQ:
	      obj->type = IVL_LPM_CMP_EQX;
	    break;
	  case NetCaseCmp::ZEQ:
	    obj->type = IVL_LPM_CMP_EQZ;
	    break;
      }
      obj->name  = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();
      obj->u_.arith.signed_flag = 0;

      const Nexus*nex;

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin(2).nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

ivl_event_t dll_target::make_lpm_trigger(const NetEvWait*net)
{
      ivl_event_t trigger = 0;
      if (net) {
            const NetEvent*ev = net->event(0);
            trigger = find_event_(ev);
            ivl_assert(*ev, trigger);

	      /* A structural function may be emitted before its probe node.
	       * Finalize the complete event here as well as from net_probe(). */
            if (!finalize_event_pins_(ev))
		  errors += 1;
      }
      return trigger;
}

bool dll_target::net_sysfunction(const NetSysFunc*net)
{
      unsigned idx;
      const Nexus*nex;

      struct ivl_lpm_s*obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_SFUNC;
      obj->name  = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->u_.sfunc.ports = net->pin_count();

      assert(net->pin_count() >= 1);
      obj->width = net->vector_width();

      obj->u_.sfunc.fun_name = net->func_name();

      obj->u_.sfunc.pins = new ivl_nexus_t[net->pin_count()];

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.sfunc.pins[0] = nex->t_cookie();
      nexus_lpm_add(obj->u_.sfunc.pins[0], obj, 0,
		    IVL_DR_STRONG, IVL_DR_STRONG);

      for (idx = 1 ;  idx < net->pin_count() ;  idx += 1) {
	    nex = net->pin(idx).nexus();
	    assert(nex->t_cookie());

	    obj->u_.sfunc.pins[idx] = nex->t_cookie();
	    nexus_lpm_add(obj->u_.sfunc.pins[idx], obj, 0,
			  IVL_DR_HiZ, IVL_DR_HiZ);
      }

	/* Save information about the trigger event if it exists. */
      obj->u_.sfunc.trigger = make_lpm_trigger(net->trigger());

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
      return true;
}

/*
 * An IVL_LPM_UFUNC represents a node in a combinational expression
 * that calls a user defined function. I create an LPM object that has
 * the right connections, and refers to the ivl_scope_t of the
 * definition.
 */
bool dll_target::net_function(const NetUserFunc*net)
{
      struct ivl_lpm_s*obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_UFUNC;
      obj->name  = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

	/* Get the definition of the function and save it. */
      const NetScope*def = net->def();
      assert(def);

      obj->u_.ufunc.def = lookup_scope_(def);

	/* Save information about the ports in the ivl_lpm_s
	   structure. Note that port 0 is the return value. */
      obj->u_.ufunc.ports = net->pin_count();

      assert(net->pin_count() >= 1);
      obj->width = net->port_width(0);

	/* Now collect all the pins and connect them to the nexa of
	   the net. The output pins have strong drive, and the
	   remaining input pins are HiZ. */

      obj->u_.ufunc.pins = new ivl_nexus_t[net->pin_count()];

      for (unsigned idx = 0 ;  idx < net->pin_count() ;  idx += 1) {
	    const Nexus*nex = net->pin(idx).nexus();
	    assert(nex->t_cookie());
	    ivl_nexus_t nn = nex->t_cookie();
	    assert(nn);

	    obj->u_.ufunc.pins[idx] = nn;
	    ivl_drive_t drive = idx == 0 ? IVL_DR_STRONG : IVL_DR_HiZ;
	    nexus_lpm_add(obj->u_.ufunc.pins[idx], obj, idx, drive, drive);
      }

	/* Save information about the trigger event if it exists. */
      obj->u_.ufunc.trigger = make_lpm_trigger(net->trigger());

      make_lpm_delays_(obj, net);

	/* All done. Add this LPM to the scope. */
      scope_add_lpm(obj->scope, obj);

      return true;
}

void dll_target::udp(const NetUDP*net)
{
      struct ivl_net_logic_s *obj = new struct ivl_net_logic_s;

      obj->type_ = IVL_LO_UDP;
      obj->is_port_buffer = 0;
      FILE_NAME(obj, net);

	/* The NetUDP class hasn't learned about width yet, so we
	   assume a width of 1. */
      obj->width_ = 1;
      obj->is_cassign = 0;

      static map<perm_string,ivl_udp_t> udps;
      ivl_udp_t u;

      if (udps.find(net->udp_name()) != udps.end()) {
	    u = udps[net->udp_name()];
      } else {
	    u = new struct ivl_udp_s;
	    u->nrows = net->rows();
	    u->table = static_cast<ivl_udp_s::ccharp_t*>(malloc((u->nrows+1)*sizeof(char*)));
	    u->table[u->nrows] = 0x0;
	    u->nin = net->nin();
	    u->sequ = net->is_sequential();
	    u->file = net->udp_file();
	    u->lineno = net->udp_lineno();
	    if (u->sequ) u->init = net->get_initial();
	    else u->init = 'x';
	    u->name = net->udp_name();
	    string inp;
	    char out;
	    unsigned int i = 0;
	    if (net->first(inp, out)) do {
		  string tt = inp+out;
		  u->table[i++] = strings_.add(tt.c_str());
	    } while (net->next(inp, out));
	    assert(i==u->nrows);
	    assert((u->nin + 1) == net->port_count());
	    u->ports = new string [u->nin + 1];
	    for(unsigned idx = 0; idx <= u->nin; idx += 1) {
		  u->ports[idx] = net->port_name(idx);
	    }

	    udps[net->udp_name()] = u;
      }

      obj->udp = u;

      // Some duplication of code here, see: dll_target::logic()

        /* Connect all the ivl_nexus_t objects to the pins of the
	   device. */

      obj->npins_ = net->pin_count();
      obj->pins_ = new ivl_nexus_t[obj->npins_];
      for (unsigned idx = 0 ;  idx < obj->npins_ ;  idx += 1) {
	      /* Skip unconnected input pins. These will take on HiZ
		 values by the code generators. */
	    if (! net->pin(idx).is_linked()) {
		  obj->pins_[idx] = 0;
		  continue;
	    }

	    const Nexus*nex = net->pin(idx).nexus();
	    ivl_assert(*net, nex && nex->t_cookie());
	    obj->pins_[idx] = nex->t_cookie();
	    ivl_nexus_ptr_t ptr = nexus_log_add(obj->pins_[idx], obj, idx);
	    if (idx == 0) {
		  ptr->drive0 = net->pin(0).drive0();
		  ptr->drive1 = net->pin(0).drive1();
	    }
      }

      assert(net->scope());
      ivl_scope_t scop = find_scope(des_, net->scope());
      assert(scop);

      obj->scope_= scop;
      obj->name_ = net->name();
      FILE_NAME(obj, net);

      make_logic_delays_(obj, net);

      obj->nattr = 0;
      obj->attr = 0;

      scope_add_logic(scop, obj);
}

void dll_target::lpm_abs(const NetAbs*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_ABS;
      obj->name = net->name(); // NetAddSub names are permallocated.
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->u_.arith.signed_flag = 0;
      obj->width = net->width();

      const Nexus*nex;
	/* the output is pin(0) */
      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());

	/* pin(1) is the input data. */
      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

void dll_target::lpm_add_sub(const NetAddSub*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      if (net->attribute(perm_string::literal("LPM_Direction")) == verinum("SUB"))
	    obj->type = IVL_LPM_SUB;
      else
	    obj->type = IVL_LPM_ADD;
      obj->name = net->name(); // NetAddSub names are permallocated.
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->u_.arith.signed_flag = 0;

	/* Choose the width of the adder. If the carry bit is
	   connected, then widen the adder by one and plan on leaving
	   the fake inputs unconnected. */
      obj->width = net->width();
      if (net->pin_Cout().is_linked()) {
	    obj->width += 1;
      }


      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

	/* If the carry output is connected, then connect the extra Q
	   pin to the carry nexus and zero the a and b inputs. */
      if (net->pin_Cout().is_linked()) {
	    cerr << "XXXX: t-dll.cc: Forgot how to connect cout." << endl;
      }

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

bool dll_target::lpm_array_dq(const NetArrayDq*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_ARRAY;
      obj->name = net->name();
      obj->u_.array.sig = find_signal(net->mem());
      assert(obj->u_.array.sig);
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);
      obj->width = net->width();
      obj->u_.array.swid = net->awidth();
      obj->u_.array.write_flag = net->is_write_port();
      obj->u_.array.negedge_flag = net->is_negedge();
      obj->u_.array.q = 0;
      obj->u_.array.d = 0;
      obj->u_.array.clk = 0;
      obj->u_.array.we = 0;

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      const Nexus*nex;

      nex = net->pin_Address().nexus();
      assert(nex->t_cookie());
      obj->u_.array.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.array.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      if (!net->is_write_port()) {
	    nex = net->pin_Result().nexus();
	    assert(nex->t_cookie());
	    obj->u_.array.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.array.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);
      } else {
	    nex = net->pin_Data().nexus();
	    assert(nex->t_cookie());
	    obj->u_.array.d = nex->t_cookie();
	    nexus_lpm_add(obj->u_.array.d, obj, 2,
			  IVL_DR_HiZ, IVL_DR_HiZ);

	    nex = net->pin_Clock().nexus();
	    assert(nex->t_cookie());
	    obj->u_.array.clk = nex->t_cookie();
	    nexus_lpm_add(obj->u_.array.clk, obj, 3,
			  IVL_DR_HiZ, IVL_DR_HiZ);

	    nex = net->pin_Enable().nexus();
	    assert(nex->t_cookie());
	    obj->u_.array.we = nex->t_cookie();
	    nexus_lpm_add(obj->u_.array.we, obj, 4,
			  IVL_DR_HiZ, IVL_DR_HiZ);
      }

      return true;
}

/*
 * The lpm_clshift device represents both left and right shifts,
 * depending on what is connected to the Direction pin. We convert
 * this device into SHIFTL or SHIFTR devices.
 */
void dll_target::lpm_clshift(const NetCLShift*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_SHIFTL;
      obj->name = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

	/* Look at the direction input of the device, and select the
	   shift direction accordingly. */
      if (net->right_flag())
	    obj->type = IVL_LPM_SHIFTR;
      if (net->signed_flag())
	    obj->u_.shift.signed_flag = 1;
      else
	    obj->u_.shift.signed_flag = 0;
      obj->u_.shift.signed_xz = net->signed_xz();
      obj->u_.shift.coalesce = net->coalesce();

      obj->width = net->width();
      obj->u_.shift.select = net->width_dist();

      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.shift.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.shift.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_Data().nexus();
      assert(nex->t_cookie());

      obj->u_.shift.d = nex->t_cookie();
      nexus_lpm_add(obj->u_.shift.d, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_Distance().nexus();
      assert(nex->t_cookie());

      obj->u_.shift.s = nex->t_cookie();
      nexus_lpm_add(obj->u_.shift.s, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

bool dll_target::lpm_arith1_(ivl_lpm_type_t lpm_type, unsigned width, bool signed_flag, const NetNode*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = lpm_type;
      obj->name = net->name(); // NetCastInt2 names are permallocated
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = width;
      obj->u_.arith.signed_flag = signed_flag? 1 : 0;

      const Nexus*nex;

      nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();

      nex = net->pin(1).nexus();
      assert(nex->t_cookie());
      obj->u_.arith.a = nex->t_cookie();

      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

bool dll_target::lpm_cast_int2(const NetCastInt2*net)
{
      return lpm_arith1_(IVL_LPM_CAST_INT2, net->width(), true, net);
}

bool dll_target::lpm_cast_int4(const NetCastInt4*net)
{
      return lpm_arith1_(IVL_LPM_CAST_INT, net->width(), true, net);
}

bool dll_target::lpm_cast_real(const NetCastReal*net)
{
      return lpm_arith1_(net->binary32() ? IVL_LPM_CAST_REAL32
					: IVL_LPM_CAST_REAL,
			 0, net->signed_flag(), net);
}

/*
 * Make out of the NetCompare object an ivl_lpm_s object. The
 * comparators in ivl_target do not support < or <=, but they can be
 * trivially converted to > and >= by swapping the operands.
 */
void dll_target::lpm_compare(const NetCompare*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->name = net->name(); // NetCompare names are permallocated
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      bool swap_operands = false;

      obj->width = net->width();
      obj->u_.arith.signed_flag = net->get_signed()? 1 : 0;

      const Nexus*nex;

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();


      if (net->pin_AGEB().is_linked()) {
	    nex = net->pin_AGEB().nexus();
	    obj->type = IVL_LPM_CMP_GE;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

      } else if (net->pin_AGB().is_linked()) {
	    nex = net->pin_AGB().nexus();
	    obj->type = IVL_LPM_CMP_GT;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

      } else if (net->pin_ALEB().is_linked()) {
	    nex = net->pin_ALEB().nexus();
	    obj->type = IVL_LPM_CMP_GE;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

	    swap_operands = true;

      } else if (net->pin_ALB().is_linked()) {
	    nex = net->pin_ALB().nexus();
	    obj->type = IVL_LPM_CMP_GT;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

	    swap_operands = true;

      } else if (net->pin_AEB().is_linked()) {
	    nex = net->pin_AEB().nexus();
	    obj->type = IVL_LPM_CMP_EQ;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

      } else if (net->pin_ANEB().is_linked()) {
	    nex = net->pin_ANEB().nexus();
	    obj->type = IVL_LPM_CMP_NE;

	    assert(nex->t_cookie());
	    obj->u_.arith.q = nex->t_cookie();
	    nexus_lpm_add(obj->u_.arith.q, obj, 0,
			  IVL_DR_STRONG, IVL_DR_STRONG);

      } else {
	    assert(0);
      }

      if (swap_operands) {
	    ivl_nexus_t tmp = obj->u_.arith.a;
	    obj->u_.arith.a = obj->u_.arith.b;
	    obj->u_.arith.b = tmp;
      }

      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

void dll_target::lpm_divide(const NetDivide*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_DIVIDE;
      obj->name  = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      unsigned wid = net->width_r();

      obj->width = wid;
      obj->u_.arith.signed_flag = net->get_signed()? 1 : 0;

      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

void dll_target::lpm_modulo(const NetModulo*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_MOD;
      obj->name  = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      unsigned wid = net->width_r();

      obj->width = wid;
      obj->u_.arith.signed_flag = net->get_signed()? 1 : 0;

      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

void dll_target::lpm_ff(const NetFF*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_FF;
      obj->name  = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();

      scope_add_lpm(obj->scope, obj);

      const Nexus*nex;

	/* Set the clock polarity. */
      obj->u_.ff.negedge_flag = net->is_negedge();
      obj->u_.ff.aset_priority_flag = net->async_set_priority();

	/* Set the clk signal to point to the nexus, and the nexus to
	   point back to this device. */
      nex = net->pin_Clock().nexus();
      assert(nex->t_cookie());
      obj->u_.ff.clk = nex->t_cookie();
      assert(obj->u_.ff.clk);
      nexus_lpm_add(obj->u_.ff.clk, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

	/* If there is a clock enable, then connect it up to the FF
	   device. */
      if (net->pin_Enable().is_linked()) {
	    nex = net->pin_Enable().nexus();
	    assert(nex->t_cookie());
	    obj->u_.ff.we = nex->t_cookie();
	    assert(obj->u_.ff.we);
	    nexus_lpm_add(obj->u_.ff.we, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
      } else {
	    obj->u_.ff.we = 0;
      }

      if (net->pin_Aclr().is_linked()) {
	    nex = net->pin_Aclr().nexus();
	    assert(nex->t_cookie());
	    obj->u_.ff.aclr = nex->t_cookie();
	    assert(obj->u_.ff.aclr);
	    nexus_lpm_add(obj->u_.ff.aclr, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
      } else {
	    obj->u_.ff.aclr = 0;
      }

      if (net->pin_Aset().is_linked()) {
	    nex = net->pin_Aset().nexus();
	    assert(nex->t_cookie());
	    obj->u_.ff.aset = nex->t_cookie();
	    assert(obj->u_.ff.aset);
	    nexus_lpm_add(obj->u_.ff.aset, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

	    verinum tmp = net->aset_value();
	    if (tmp.len() > 0)
		  obj->u_.ff.aset_value = expr_from_value_(tmp);
	    else
		  obj->u_.ff.aset_value = 0;

      } else {
	    obj->u_.ff.aset = 0;
	    obj->u_.ff.aset_value = 0;
      }

      if (net->pin_Sclr().is_linked()) {
	    nex = net->pin_Sclr().nexus();
	    assert(nex->t_cookie());
	    obj->u_.ff.sclr = nex->t_cookie();
	    assert(obj->u_.ff.sclr);
	    nexus_lpm_add(obj->u_.ff.sclr, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
      } else {
	    obj->u_.ff.sclr = 0;
      }

      if (net->pin_Sset().is_linked()) {
	    nex = net->pin_Sset().nexus();
	    assert(nex->t_cookie());
	    obj->u_.ff.sset = nex->t_cookie();
	    assert(obj->u_.ff.sset);
	    nexus_lpm_add(obj->u_.ff.sset, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

	    verinum tmp = net->sset_value();
	    if (tmp.len() > 0)
		  obj->u_.ff.sset_value = expr_from_value_(tmp);
	    else
		  obj->u_.ff.sset_value = 0;

      } else {
	    obj->u_.ff.sset = 0;
	    obj->u_.ff.sset_value = 0;
      }

      nex = net->pin_Q().nexus();
      assert(nex->t_cookie());
      obj->u_.ff.q.pin = nex->t_cookie();
      nexus_lpm_add(obj->u_.ff.q.pin, obj, 0,
		    IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_Data().nexus();
      assert(nex->t_cookie());
      obj->u_.ff.d.pin = nex->t_cookie();
      nexus_lpm_add(obj->u_.ff.d.pin, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
}

void dll_target::lpm_latch(const NetLatch*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_LATCH;
      obj->name  = net->name();
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();

      scope_add_lpm(obj->scope, obj);

      const Nexus*nex;

      nex = net->pin_Enable().nexus();
      assert(nex->t_cookie());
      obj->u_.latch.e = nex->t_cookie();
      assert(obj->u_.latch.e);
      nexus_lpm_add(obj->u_.latch.e, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_Q().nexus();
      assert(nex->t_cookie());
      obj->u_.latch.q.pin = nex->t_cookie();
      nexus_lpm_add(obj->u_.latch.q.pin, obj, 0,
		    IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_Data().nexus();
      assert(nex->t_cookie());
      obj->u_.latch.d.pin = nex->t_cookie();
      nexus_lpm_add(obj->u_.latch.d.pin, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
}

/*
 * Make the NetMult object into an IVL_LPM_MULT node.
 */
void dll_target::lpm_mult(const NetMult*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_MULT;
      obj->name  = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      unsigned wid = net->width_r();

      obj->width = wid;
      obj->u_.arith.signed_flag = 0;

      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

/*
 * Hook up the mux devices so that the select expression selects the
 * correct sub-expression with the ivl_lpm_data2 function.
 */
void dll_target::lpm_mux(const NetMux*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_MUX;
      obj->name  = net->name(); // The NetMux permallocates its name.
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();
      obj->event_synchronous = net->event_synchronous();
      obj->u_.mux.size  = net->size();
      obj->u_.mux.swid  = net->sel_width();

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      const Nexus*nex;

	/* Connect the output bits. */
      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());
      obj->u_.mux.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.mux.q, obj, 0,
		    net->pin_Result().drive0(),
		    net->pin_Result().drive1());

	/* Connect the select bits. */
      nex = net->pin_Sel().nexus();
      assert(nex->t_cookie());
      obj->u_.mux.s = nex->t_cookie();
      nexus_lpm_add(obj->u_.mux.s, obj, 0,
		    IVL_DR_HiZ, IVL_DR_HiZ);

      unsigned selects = obj->u_.mux.size;

      obj->u_.mux.d = new ivl_nexus_t [selects];

      for (unsigned sdx = 0 ;  sdx < selects ;  sdx += 1) {
	    nex = net->pin_Data(sdx).nexus();
	    ivl_nexus_t tmp = nex->t_cookie();
	    obj->u_.mux.d[sdx] = tmp;
	    if (tmp == 0) {
		  cerr << net->get_fileline() << ": internal error: "
		       << "dll_target::lpm_mux: "
		       << "Missing data port " << sdx
		       << " of mux " << obj->name << "." << endl;
	    }
	    ivl_assert(*net, tmp);
	    nexus_lpm_add(tmp, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);
      }

}

/*
 * Make the NetPow object into an IVL_LPM_POW node.
 */
void dll_target::lpm_pow(const NetPow*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type  = IVL_LPM_POW;
      FILE_NAME(obj, net);
      obj->name  = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      unsigned wid = net->width_r();
      obj->u_.arith.signed_flag = net->get_signed()? 1 : 0;

      obj->width = wid;

      const Nexus*nex;

      nex = net->pin_Result().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);

      nex = net->pin_DataA().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      nex = net->pin_DataB().nexus();
      assert(nex->t_cookie());

      obj->u_.arith.b = nex->t_cookie();
      nexus_lpm_add(obj->u_.arith.b, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);
}

bool dll_target::concat(const NetConcat*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = net->transparent()? IVL_LPM_CONCATZ : IVL_LPM_CONCAT;
      obj->name = net->name(); // NetConcat names are permallocated
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();

      obj->u_.concat.inputs = net->pin_count() - 1;
      obj->u_.concat.pins = new ivl_nexus_t[obj->u_.concat.inputs+1];

      for (unsigned idx = 0 ;  idx < obj->u_.concat.inputs+1 ; idx += 1) {
	    ivl_drive_t dr = idx == 0? IVL_DR_STRONG : IVL_DR_HiZ;
	    const Nexus*nex = net->pin(idx).nexus();
	    assert(nex->t_cookie());

	    obj->u_.concat.pins[idx] = nex->t_cookie();
	    nexus_lpm_add(obj->u_.concat.pins[idx], obj, 0, dr, dr);
      }

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

bool dll_target::part_select(const NetPartSelect*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      switch (net->dir()) {
	  case NetPartSelect::VP:
	    obj->type = IVL_LPM_PART_VP;
	    break;
	  case NetPartSelect::PV:
	    obj->type = IVL_LPM_PART_PV;
	    break;
      }
      obj->name = net->name(); // NetPartSelect names are permallocated.
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

	/* Part selects are always unsigned, so we use this to indicate
	 * if the part select base signal is signed or not. */
      if (net->signed_flag())
	    obj->u_.part.signed_flag = 1;
      else
	    obj->u_.part.signed_flag = 0;
      obj->u_.part.event_direct = net->event_direct() ? 1 : 0;

	/* Choose the width of the part select. */
      obj->width = net->width();
      obj->event_synchronous = net->event_synchronous();
      obj->u_.part.base  = net->base();
      obj->u_.part.s = 0;

      const Nexus*nex;

      switch (obj->type) {
	  case IVL_LPM_PART_VP:
	      /* NetPartSelect:pin(0) is the output pin. */
	    nex = net->pin(0).nexus();
	    assert(nex->t_cookie());

	    obj->u_.part.q = nex->t_cookie();

	      /* NetPartSelect:pin(1) is the input pin. */
	    nex = net->pin(1).nexus();
	    assert(nex->t_cookie());

	    obj->u_.part.a = nex->t_cookie();

	      /* If the part select has an additional pin, that pin is
		 a variable select base. */
	    if (net->pin_count() >= 3) {
		  nex = net->pin(2).nexus();
		  assert(nex->t_cookie());
		  obj->u_.part.s = nex->t_cookie();
	    }
	    break;

	  case IVL_LPM_PART_PV:
	      /* NetPartSelect:pin(1) is the output pin. */
	    nex = net->pin(1).nexus();
	    assert(nex->t_cookie());

	    obj->u_.part.q = nex->t_cookie();

	      /* NetPartSelect:pin(0) is the input pin. */
	    nex = net->pin(0).nexus();
	    assert(nex->t_cookie());

	    obj->u_.part.a = nex->t_cookie();
	    break;

	  default:
	    assert(0);
      }

      nexus_lpm_add(obj->u_.part.q, obj, 0, IVL_DR_STRONG, IVL_DR_STRONG);
      nexus_lpm_add(obj->u_.part.a, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

	/* The select input is optional. */
      if (obj->u_.part.s)
	  nexus_lpm_add(obj->u_.part.s, obj, 0, IVL_DR_HiZ, IVL_DR_HiZ);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

bool dll_target::replicate(const NetReplicate*net)
{
      ivl_lpm_t obj = new struct ivl_lpm_s;
      obj->type = IVL_LPM_REPEAT;
      obj->name = net->name();
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      assert(obj->scope);
      FILE_NAME(obj, net);

      obj->width = net->width();
      obj->u_.repeat.count = net->repeat();

      ivl_drive_t dr = IVL_DR_STRONG;
      const Nexus*nex = net->pin(0).nexus();
      assert(nex->t_cookie());

      obj->u_.repeat.q = nex->t_cookie();
      nexus_lpm_add(obj->u_.repeat.q, obj, 0, dr, dr);

      dr = IVL_DR_HiZ;
      nex = net->pin(1).nexus();
      assert(nex->t_cookie());

      obj->u_.repeat.a = nex->t_cookie();
      nexus_lpm_add(obj->u_.repeat.a, obj, 0, dr, dr);

      make_lpm_delays_(obj, net);

      scope_add_lpm(obj->scope, obj);

      return true;
}

/*
 * The assignment l-values are captured by the assignment statements
 * themselves in the process handling.
 */
void dll_target::net_assign(const NetAssign_*)
{
}

bool dll_target::net_const(const NetConst*net)
{
      unsigned idx;
      char*bits;
      static char*bits_tmp = 0;
      static unsigned bits_cnt = 0;

      struct ivl_net_const_s *obj = new struct ivl_net_const_s;
      obj->name = net->name();
      obj->event_synchronous = net->attribute(
            perm_string::literal("_ivl_event_constant")).as_ulong() != 0;

      if (net->is_string()) {
	    obj->type = IVL_VT_STRING;
	    assert((net->width() % 8) == 0);
      } else obj->type = IVL_VT_BOOL;
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      FILE_NAME(obj, net);

	/* constants have a single vector output. */
      assert(net->pin_count() == 1);

      obj->width_ = net->width();
      obj->signed_ = net->value().has_sign();
      if (obj->width_ <= sizeof(obj->b.bit_)) {
	    bits = obj->b.bit_;

      } else {
	    if (obj->width_ >= bits_cnt) {
		  bits_tmp = static_cast<char*>(realloc(bits_tmp, obj->width_+1));
		  bits_cnt = obj->width_+1;
	    }
	    bits = bits_tmp;
      }

      for (idx = 0 ;  idx < obj->width_ ;  idx += 1)
	    switch (net->value(idx)) {
		case verinum::V0:
		  bits[idx] = '0';
		  break;
		case verinum::V1:
		  bits[idx] = '1';
		  break;
		case verinum::Vx:
		  if (obj->type == IVL_VT_BOOL)
			obj->type = IVL_VT_LOGIC;
		  bits[idx] = 'x';
		  assert(! net->is_string());
		  break;
		case verinum::Vz:
		  if (obj->type == IVL_VT_BOOL)
			obj->type = IVL_VT_LOGIC;
		  bits[idx] = 'z';
		  assert(! net->is_string());
		  break;
	    }

      if (obj->width_ > sizeof(obj->b.bit_)) {
	    bits[obj->width_] = 0;
	    obj->b.bits_ = net_const_strings.make(bits);
      }

	/* Connect to all the nexus objects. Note that the one-bit
	   case can be handled more efficiently without allocating
	   array space. */

      ivl_drive_t drv0, drv1;
      drive_from_link(net->pin(0), drv0, drv1);
      const Nexus*nex = net->pin(0).nexus();
      assert(nex->t_cookie());
      obj->pin_ = nex->t_cookie();
      nexus_con_add(obj->pin_, obj, 0, drv0, drv1);

      des_.consts.push_back(obj);

      make_const_delays_(obj, net);

      return true;
}

bool dll_target::net_literal(const NetLiteral*net)
{

      struct ivl_net_const_s *obj = new struct ivl_net_const_s;
      obj->name = net->name();
      obj->event_synchronous = net->attribute(
            perm_string::literal("_ivl_event_constant")).as_ulong() != 0;

      obj->type = IVL_VT_REAL;
      assert(net->scope());
      obj->scope = find_scope(des_, net->scope());
      FILE_NAME(obj, net);
      obj->width_  = 1;
      obj->signed_ = 1;
      obj->b.real_value = net->value_real().as_double();

	/* Connect to all the nexus objects. Note that the one-bit
	   case can be handled more efficiently without allocating
	   array space. */

      ivl_drive_t drv0, drv1;
      drive_from_link(net->pin(0), drv0, drv1);
      const Nexus*nex = net->pin(0).nexus();
      assert(nex->t_cookie());
      obj->pin_ = nex->t_cookie();
      nexus_con_add(obj->pin_, obj, 0, drv0, drv1);

      des_.consts.push_back(obj);

      make_const_delays_(obj, net);

      return true;
}

void dll_target::net_probe(const NetEvProbe*net)
{
      if (!finalize_event_pins_(net->event()))
	    errors += 1;
}

void dll_target::scope(const NetScope*net)
{
      if (net->parent() != 0) {
            if (find_scope(des_, net))
                  return;
            /* An event expression can reference a function or signal before
               the ordinary scope walk reaches its declaring scope. */
            scope(net->parent());
      }

      if (net->parent() == 0) {

	      // Root scopes are already created...

      } else {
	    perm_string sname = make_scope_name(net->fullname());
	    ivl_scope_t scop = new struct ivl_scope_s;
	    scop->net_ = net;
	    scope_prepare_children_(scop, net);
	    scop->sigs_.reserve(net->signals_map().size());
	    scop->name_ = sname;
	    scop->parent = find_scope(des_, net->parent());
	    assert(scop->parent);
	    net->target_scope(scop);
	    scope_add_child_(scop->parent, scop);
	    make_scope_parameters(scop, net);
	    const_cast<NetScope*>(net)->release_parameters();
	    scop->time_precision = net->time_precision();
	    scop->time_units = net->time_unit();
	    if (ivl_attribute_s*attr = fill_in_attributes(net))
		  scop->ensure_aux_()->attr = attr;
	    scope_decl_attrs_(scop, net);
	    scop->is_auto = net->is_auto();
	    scop->is_disable_target = net->is_disable_target();
	    scop->auto_frame = net->auto_frame();
	    scop->is_program = net->program_block();
	    scop->is_interface = net->is_interface();
	    scop->is_cell = net->is_cell();
	    scop->is_virtual_method = net->is_virtual_method();

	    scope_add_typedefs_(scop, net);

	    switch (net->type()) {
		case NetScope::PACKAGE:
		  cerr << "?:?" << ": internal error: "
		       << "Package scopes should not have parents." << endl;
		  // fallthrough
		case NetScope::MODULE:
		  scop->type_ = IVL_SCT_MODULE;
		    // The definition name is the cell name; module_name() may
		    // be qualified by a library (IEEE 1800 33.3).
		  scop->tname_ = libmap_key_cell(net->module_name());
		  if (unsigned ports = net->module_port_nets())
			scop->ensure_proc_()->ports = ports;
		  break;

		case NetScope::TASK: {
		      const NetTaskDef*def = net->task_def();
		      scop->type_ = IVL_SCT_TASK;
		      scop->tname_ = def ? def->scope()->basename() : net->basename();
		      if (const PTask*ptask = net->task_pform()) {
			    if (ptask->is_dpi_import()) {
				  scop->is_dpi_import = true;
				  scop->dpi_pure = ptask->dpi_pure();
				  scop->dpi_context = ptask->dpi_context();
				  scop->dpi_legacy = ptask->dpi_legacy();
				  scop->ensure_proc_()->dpi_c_name =
					ptask->dpi_c_name().c_str();
			    }
			    if (ptask->is_dpi_export()) {
				  scop->is_dpi_export = true;
				  scop->dpi_legacy = ptask->dpi_legacy();
				  scop->ensure_proc_()->dpi_export_c_name =
					ptask->dpi_export_c_name().c_str();
			    }
		      }
		      break;
		}
		case NetScope::FUNC:
		  fill_in_scope_function(scop, net);
		  break;
		case NetScope::BEGIN_END:
		  scop->type_ = IVL_SCT_BEGIN;
		  scop->tname_ = scop->name_;
		  break;
		case NetScope::FORK_JOIN:
		  scop->type_ = IVL_SCT_FORK;
		  scop->tname_ = scop->name_;
		  break;
		case NetScope::GENBLOCK:
		  scop->type_ = IVL_SCT_GENERATE;
		  scop->tname_ = scop->name_;
		  break;
		case NetScope::CLASS:
		  scop->type_ = IVL_SCT_CLASS;
		  scop->tname_ = scop->name_;
		  break;
	    }
      }
}

void dll_target::convert_module_ports(const NetScope*net)
{
      ivl_scope_t scop = find_scope(des_, net);
      ivl_scope_proc_s*proc = scop->proc_();
      if (proc && proc->ports > 0) {
	    proc->u_.nex = new ivl_nexus_t[proc->ports];
	    for (unsigned idx = 0; idx < proc->ports; idx += 1) {
		  ivl_signal_t sig = find_signal(net->module_port_net(idx));
		  proc->u_.nex[idx] = nexus_sig_make(sig, 0);
	    }
      }
}

unsigned dll_target_signal_array_words(const NetNet*net)
{
      assert(net);
	/* A fixed unpacked prefix owns the signal word address space even when
	 * its leaf is a queue or associative array. In particular, a
	 * multidimensional `map[outer0][outer1][key]' must expose the product of
	 * all fixed dimensions here; consulting the queue leaf's maximum size
	 * instead truncates the emitted object array and silently drops every
	 * canonical outer word beyond that unrelated bound. Scalar queues have no
	 * fixed unpacked dimensions and retain the legacy maximum-size path below. */
      if (net->unpacked_dimensions() != 0)
	    return net->unpacked_count();

      if (net->net_type()->base_type() == IVL_VT_QUEUE) {
	    if (const netqueue_t*queue_type = net->queue_type()) {
		  long max_size = queue_type->max_idx() + 1;
		  ivl_assert(*net, max_size >= 0);
		  return static_cast<unsigned>(max_size);
	    }
	    return net->pin_count();
      }

      return net->unpacked_count();
}

int dll_target_signal_array_base(const NetNet*net)
{
      assert(net);
      if (net->unpacked_dimensions() != 1)
	    return 0;
      const netrange_t&dim = net->unpacked_dims()[0];
      return dim.get_msb() < dim.get_lsb()
	   ? dim.get_msb() : dim.get_lsb();
}

bool dll_target_signal_array_addr_swapped(const NetNet*net)
{
      assert(net);
      if (net->unpacked_dimensions() != 1)
	    return false;
      const netrange_t&dim = net->unpacked_dims()[0];
      return dim.get_msb() >= dim.get_lsb();
}

static ivl_signal_aux_s* signal_aux_(ivl_signal_t obj)
{
      if (! obj->aux_)
	    obj->aux_ = new ivl_signal_aux_s();
      return obj->aux_;
}

void dll_target::signal(const NetNet*net)
{
      if (net->target_signal())
	    return;

      ivl_scope_t scope = find_scope(des_, net->scope());
      assert(scope);

      ivl_signal_t obj = new struct ivl_signal_s;

      obj->net_ = net;
      net->target_signal(obj);

	/* IEEE 1800-2017/2023 37.16: keep the declared kind, not the storage
	   category the net was lowered to. */
      switch (net->declared_net_kind()) {
	  case NetNet::WAND:    obj->declared_kind_ = 2; break;
	  case NetNet::WOR:     obj->declared_kind_ = 3; break;
	  case NetNet::TRI:     obj->declared_kind_ = 4; break;
	  case NetNet::TRI0:    obj->declared_kind_ = 5; break;
	  case NetNet::TRI1:    obj->declared_kind_ = 6; break;
	  case NetNet::TRIREG:  obj->declared_kind_ = 7; break;
	  case NetNet::TRIAND:  obj->declared_kind_ = 8; break;
	  case NetNet::TRIOR:   obj->declared_kind_ = 9; break;
	  case NetNet::SUPPLY1: obj->declared_kind_ = 10; break;
	  case NetNet::SUPPLY0: obj->declared_kind_ = 11; break;
	  case NetNet::UNRESOLVED_WIRE: obj->declared_kind_ = 13; break;
	  default:              obj->declared_kind_ = 1; break;  /* vpiWire */
      }

	/* Attach the signal to the exact-sized vector reserved when its scope
	   target record was created. */
      scope->sigs_.push_back(obj);

	/* A static class property has one compiler NetNet in its declaring
	   class scope. Preserve that exact pointer-to-target mapping on the
	   class type so an absolute property index can later be exported to
	   the target without a (hiding-unsafe) name search. */
      if (const netclass_t*class_type = net->scope()->class_def())
	    class_type->bind_static_property_target(net, obj);


	/* Save only target-specific primitive properties. Immutable metadata is
	   read from obj->net_ by the target API. Validate the resolver mapping
	   here while every target scope has already been materialized. */
      if (const NetNetType*user_type = net->user_nettype()) {
	    if (const NetFuncDef*resolver = user_type->resolution_function()) {
		  ivl_assert(*net, find_scope(des_, resolver->scope()));
	    }
      }

      switch (net->port_type()) {

	  case NetNet::PINPUT:
	    obj->port_ = IVL_SIP_INPUT;
	    break;

	  case NetNet::POUTPUT:
	    obj->port_ = IVL_SIP_OUTPUT;
	    break;

	  case NetNet::PINOUT:
	    obj->port_ = IVL_SIP_INOUT;
	    break;

	  case NetNet::PREF:
	      /* A ref formal that is represented as a real reference is
		 its own port kind; one that still uses the copy pair is
		 an inout, which is what every ref formal used to be. */
	    obj->port_ = ref_formal_is_bound(net) ? IVL_SIP_REF : IVL_SIP_INOUT;
	    break;

	  default:
	    obj->port_ = IVL_SIP_NONE;
	    break;
      }

      switch (net->type()) {

	  case NetNet::REG:
	    obj->type_ = IVL_SIT_REG;
	    break;

	      /* The SUPPLY0/1 net types are replaced with pulldown/up
		 by elaborate. They should not make it here. */
	  case NetNet::SUPPLY0:
	    assert(0);
	    break;
	  case NetNet::SUPPLY1:
	    assert(0);
	    break;

	      /* We will convert this to a TRI after we check that there
		 is only one driver. */
	  case NetNet::UNRESOLVED_WIRE:
	    obj->type_ = IVL_SIT_UWIRE;
	    break;

	  case NetNet::TRI:
	  case NetNet::WIRE:
	  case NetNet::IMPLICIT:
	  case NetNet::TRIREG: /* the charge device carries the behaviour */
	    obj->type_ = IVL_SIT_TRI;
	    break;

	  case NetNet::TRI0:
	    obj->type_ = IVL_SIT_TRI0;
	    break;

	  case NetNet::TRI1:
	    obj->type_ = IVL_SIT_TRI1;
	    break;

	  case NetNet::TRIAND:
	  case NetNet::WAND:
	    obj->type_ = IVL_SIT_TRIAND;
	    break;

	  case NetNet::TRIOR:
	  case NetNet::WOR:
	    obj->type_ = IVL_SIT_TRIOR;
	    break;

	  default:
	    obj->type_ = IVL_SIT_NONE;
	    break;
      }

	/* Process release decrements NetNet l-value references before the target
	   callback, so this one semantic snapshot cannot be derived later. */
      obj->forced_net_ = (net->type() != NetNet::REG) &&
                         (net->peek_lref() > 0) ? 1 : 0;

      if (net->attr_cnt())
	    signal_aux_(obj)->attr = fill_in_attributes(net);

      const auto&decl_attrs = net->decl_attributes();
      if (obj->type_ == IVL_SIT_REG && !decl_attrs.empty()) {
	    ivl_signal_aux_s*aux = signal_aux_(obj);
	    aux->decl_attr_count = decl_attrs.size();
	    aux->decl_attrs = dll_procedure_new_array<ivl_decl_attr_s>(decl_attrs.size());
	    for (unsigned idx = 0; idx < decl_attrs.size(); ++idx) {
		  const auto&src = decl_attrs[idx];
		  auto&dst = aux->decl_attrs[idx];
		  dst.name = src.name.str();
		  dst.file = src.get_file().str();
		  dst.lineno = src.get_lineno();
		  dst.integral_kind = src.integral_kind;
		  dst.origin = src.origin;
		  make_scope_param_expr(nullptr, src.value.get(), &dst.value);
	    }
      }

	// A scalar queue can drive an event source through its object. Fixed
	// arrays of queues get each word's driver from the loop below.
      if (net->net_type()->base_type() == IVL_VT_QUEUE
	  && net->unpacked_dimensions() == 0 && net->is_linked()) {
	    const Nexus*nex = net->pin(0).nexus();
	    ivl_nexus_t tmp = nexus_sig_make(obj, 0, nex);
	    nex->t_cookie(tmp);
      }

	/* Get the nexus objects for all the pins of the signal. If
	   the signal has only one pin, then write the single
	   ivl_nexus_t object into n.pin_. Otherwise, make an array of
	   ivl_nexus_t cookies.

	   When I create an ivl_nexus_t object, store it in the
	   t_cookie of the Nexus object so that I find it again when I
	   next encounter the nexus. Array shape stays in the live NetNet; only
	   the target nexus pointers themselves are materialized here. */
      unsigned array_words = dll_target_signal_array_words(net);

      ivl_assert(*net, (array_words == net->pin_count()) ||
                       (net->net_type()->base_type() == IVL_VT_QUEUE));
      if (debug_optimizer && array_words > 1000) cerr << "debug: "
	    "t-dll creating nexus array " << array_words << " long" << endl;
      if (array_words > 1 && net->pins_are_virtual()) {
	    obj->pins = NULL;
	    if (debug_optimizer && array_words > 1000) cerr << "debug: "
		"t-dll used NULL for big nexus array" << endl;
	    return;
      }
      if (array_words > 1)
	    obj->pins = new ivl_nexus_t[array_words];

      for (unsigned idx = 0 ;  idx < array_words ;  idx += 1) {

	    const Nexus*nex = net->pins_are_virtual() ? NULL : net->pin(idx).nexus();
	    if (nex == 0) {
		    // Special case: This pin is connected to
		    // nothing. This can happen, for example, if the
		    // variable is only used in behavioral
		    // code. Create a stub nexus.
		  ivl_nexus_t tmp = nexus_sig_make(obj, idx);
		  if (array_words > 1)
			obj->pins[idx] = tmp;
		  else
			obj->pin = tmp;
	    } else if (nex->t_cookie()) {
		  if (array_words > 1) {
			obj->pins[idx] = nex->t_cookie();
			nexus_sig_add(obj->pins[idx], obj, idx);
		  } else {
			obj->pin = nex->t_cookie();
			nexus_sig_add(obj->pin, obj, idx);
		  }
	    } else {
		  ivl_nexus_t tmp = nexus_sig_make(obj, idx, nex);
		  nex->t_cookie(tmp);
		  if (array_words > 1)
			obj->pins[idx] = tmp;
		  else
			obj->pin = tmp;
	    }
      }
      if (debug_optimizer && array_words > 1000) cerr << "debug: t-dll done with big nexus array" << endl;
}

bool dll_target::signal_paths(const NetNet*net)
{
	/* Nothing to do if there are no paths for this signal. */
      if (net->delay_paths() == 0)
	    return true;

      ivl_signal_t obj = find_signal(net);
      assert(obj);
      ivl_signal_aux_s*aux = signal_aux_(obj);

	/* We cannot have already set up the paths for this signal. */
      assert(aux->npath == 0);
      assert(aux->path == 0);

         /* Figure out how many paths there really are. */
      for (unsigned idx = 0 ;  idx < net->delay_paths() ;  idx += 1) {
	    const NetDelaySrc*src = net->delay_path(idx);
	    aux->npath += src->src_count();
      }

      aux->path = new struct ivl_delaypath_s[aux->npath];

      unsigned ptr = 0;
      for (unsigned idx = 0 ;  idx < net->delay_paths() ;  idx += 1) {
	    const NetDelaySrc*src = net->delay_path(idx);

	      /* If this path has a condition, then hook it up. */
	    ivl_nexus_t path_condit = 0;
	    if (src->has_condit()) {
		  const Nexus*nt = src->condit_pin().nexus();
		  path_condit = nt->t_cookie();
	    }

	    for (unsigned pin = 0; pin < src->src_count(); pin += 1) {
		  const Nexus*nex = src->src_pin(pin).nexus();
		  if (! nex->t_cookie()) {
			cerr << src->get_fileline() << ": internal error: "
			     << "No signal connected to pin " << pin
			     << " of delay path to " << net->name()
			     << "." << endl;
		  }
		  assert(nex->t_cookie());
		  aux->path[ptr].scope = lookup_scope_(src->scope());
		  aux->path[ptr].src = nex->t_cookie();
		  aux->path[ptr].condit = path_condit;
		  aux->path[ptr].condition_text = src->condition_text().empty()
				? 0 : src->condition_text().c_str();
		  aux->path[ptr].conditional = src->is_condit();
		  aux->path[ptr].parallel = src->is_parallel();
		  aux->path[ptr].posedge = src->is_posedge();
		  aux->path[ptr].negedge = src->is_negedge();
		  aux->path[ptr].dst_base = src->dst_base();
		  aux->path[ptr].dst_width = src->dst_width();
		  aux->path[ptr].src_base = src->src_base(pin);
		  aux->path[ptr].src_width = src->src_width(pin);
		  aux->path[ptr].has_pulse_limits = src->pulse_limits(pin,
			      aux->path[ptr].pulse_reject, aux->path[ptr].pulse_error);
		  for (unsigned pe = 0 ;  pe < 12 ;  pe += 1) {
			aux->path[ptr].delay[pe] = src->get_delay(pe);
		  }
		  for (const auto&tokens : src->delay_exprs) {
			aux->path[ptr].exprs.emplace_back();
			for (const NetPathToken&tok : tokens)
			      aux->path[ptr].exprs.back().push_back({tok.kind, tok.value,
				    tok.sig ? find_signal(tok.sig) : 0});
		  }

		  ptr += 1;
	    }

      }

      return true;
}


bool dll_target::scope_tchks(const NetScope*scope)
{
      ivl_scope_t obj = lookup_scope_(scope);
      ivl_scope_aux_s*aux = obj->ensure_aux_();
      if (!aux->tchks) aux->tchks = new vector<ivl_tchk_t>();
      for (const NetTchk*cur : scope->tchks()) {
	    ivl_tchk_t tchk = new struct ivl_tchk_s;
	    tchk->type = cur->type;
	    tchk->file = cur->get_file();
	    tchk->lineno = cur->get_lineno();
	    const NetTchk::term_t*terms[2] = { &cur->ref, &cur->data };
	    for (unsigned idx = 0; idx < 2; idx += 1) {
		  const NetTchk::term_t&term = *terms[idx];
		  tchk->term[idx].sig = term.sig ? find_signal(term.sig) : 0;
		  tchk->term[idx].has_bit = term.has_bit;
		  tchk->term[idx].bit = term.bit;
		  tchk->term[idx].edge = term.edge;
		  tchk->term[idx].condit = term.condit ? find_signal(term.condit) : 0;
		  tchk->term[idx].condition_text = term.condition_text.empty()
			? 0 : term.condition_text.c_str();
	    }
	    for (const NetNet*var : cur->limit_vars)
		  tchk->limit_sigs.push_back(find_signal(var));
	    tchk->limits = cur->limits;
	    tchk->shifts = cur->shifts;
	    tchk->notifier = cur->notifier ? find_signal(cur->notifier) : 0;
	    aux->tchks->push_back(tchk);
      }
      return true;
}

void dll_target::test_version(const char*target_name)
{
      dll_ = ivl_dlopen(target_name);

      if ((dll_ == 0) && (target_name[0] != '/')) {
	    size_t len = strlen(basedir) + 1 + strlen(target_name) + 1;
	    char*tmp = new char[len];
	    snprintf(tmp, len, "%s/%s", basedir, target_name);
	    dll_ = ivl_dlopen(tmp);
	    delete[]tmp;
      }

      if (dll_ == 0) {
	    cout << "\n\nUnable to load " << target_name
		 << " for version details." << endl;
	    return;
      }

      target_query_f targ_query = reinterpret_cast<target_query_f>
                                  (ivl_dlsym(dll_, LU "target_query" TU));
      if (targ_query == 0) {
	    cerr << "Target " << target_name
		 << " has no version hooks." << endl;
	    return;
      }

      const char*version_string = (*targ_query) ("version");
      if (version_string == 0) {
	    cerr << "Target " << target_name
		 << " has no version string" << endl;
	    return;
      }

      cout << target_name << ": " << version_string << endl;
}

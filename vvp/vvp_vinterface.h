#ifndef IVL_vvp_vinterface_H
#define IVL_vvp_vinterface_H
/*
 * Copyright (c) 2026 Stephen Williams (steve@icarus.com)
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

# include  <string>
# include  <map>
# include  <utility>
# include  <vector>
# include  "vpi_user.h"
# include  "vvp_object.h"
# include  "event.h"

class __vpiScope;
class __vpiDarrayVar;
class class_type;
class vvp_vector4_t;
class vvp_net_t;

class vvp_vinterface : public vvp_object {

    public:
      vvp_vinterface(__vpiScope*scope, const class_type*defn);
      ~vvp_vinterface() override;

      void bind_slot(size_t pid, vpiHandle item);

      void set_vec4(size_t pid, const vvp_vector4_t&val, size_t idx = 0);
      void get_vec4(size_t pid, vvp_vector4_t&val, size_t idx = 0) const;
      bool reject_continuous_write(size_t pid, size_t idx = 0) const;

      void set_real(size_t pid, double val, size_t idx = 0);
      double get_real(size_t pid, size_t idx = 0) const;

      void set_string(size_t pid, const std::string&val, size_t idx = 0);
      std::string get_string(size_t pid, size_t idx = 0) const;

      void set_object(size_t pid, const vvp_object_t&val, size_t idx = 0);
      void get_object(size_t pid, vvp_object_t&val, size_t idx = 0) const;

      vvp_fun_edge_sa* get_posedge_functor(size_t M,
                                           size_t word = static_cast<size_t>(-1));
      vvp_fun_edge_sa* get_negedge_functor(size_t M,
                                           size_t word = static_cast<size_t>(-1));
      vvp_fun_anyedge_sa* get_anyedge_functor(size_t M,
                                              size_t word = static_cast<size_t>(-1));
      bool has_array_word(size_t M, size_t word) const;
      bool get_vec4_source(size_t M, size_t word, vvp_net_t*&source,
                           vvp_vector4_t&value) const;
      vvp_net_t* member_signal_net(size_t M, size_t word = 0) const;
      __vpiArray* member_array(size_t M) const;

      void shallow_copy(const vvp_object*that) override;
      vvp_object* duplicate(void) const override;

	// The interface INSTANCE scope this handle is bound to.
	// Dynamic method dispatch (%jmp/vif) compares it against
	// candidate instance scopes.
      __vpiScope* vif_scope(void) const { return scope_; }
      const class_type* get_defn(void) const { return defn_; }

	// True if the pid-th property signal changed during the
	// current time step (its Preponed value differs from its
	// current value; requires an enabled 1-deep history). Used by
	// %vif/tickchg for the clocking-drive "did the clocking event
	// already occur in this step" test (IEEE 1800-2017 14.16).
      bool sig_changed_this_step(size_t pid) const;

    private:
      enum slot_kind_t {
	    SLOT_NONE,
	    SLOT_SIGNAL,
	    SLOT_REAL,
	    SLOT_STRING,
	    SLOT_OBJECT,
	      // An UNPACKED ARRAY member. Its VPI handle is a __vpiArray,
	      // not a __vpiSignal, so the signal slot kinds do not cover
	      // it -- and while they did not, the member resolved to no
	      // slot at all: `vif.arr[i]' read x and writes to it were
	      // discarded, silently. The property index selects the array
	      // and the element index selects the word within it.
	    SLOT_ARRAY,
	    // A dynamic-array or queue member. Its VPI handle is an
	    // __vpiDarrayVar (not __vpiArray), so it needs its own kind.
	    SLOT_DARRAY
      };

      struct slot_t {
	    slot_t() : kind(SLOT_NONE), handle(0) { }
	    slot_kind_t kind;
	    vpiHandle handle;
      };

      slot_t get_slot_(size_t pid) const;
      void resolve_slots_(void);

    private:
      __vpiScope*scope_;
      const class_type*defn_;
      std::vector<slot_t>slots_;
      std::vector<vvp_fun_edge_sa*> posedge_functors_;
      std::vector<vvp_fun_edge_sa*> negedge_functors_;
      std::vector<vvp_fun_anyedge_sa*> anyedge_functors_;
      std::map<std::pair<size_t, size_t>, vvp_fun_edge_sa*>
            array_posedge_functors_;
      std::map<std::pair<size_t, size_t>, vvp_fun_edge_sa*>
            array_negedge_functors_;
      std::map<std::pair<size_t, size_t>, vvp_fun_anyedge_sa*>
            array_anyedge_functors_;
};

#endif /* IVL_vvp_vinterface_H */

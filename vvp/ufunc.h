#ifndef IVL_ufunc_H
#define IVL_ufunc_H
/*
 * Copyright (c) 2002-2025 Stephen Williams (steve@icarus.com)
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
# include  <vector>

class __vpiScope;
class vvp_island;
class vvp_net_t;

/*
 * The .ufunc statement creates functors to represent user defined
 * functions within the netlist (as opposed to within behavioral
 * code.) The function device itself is implemented as a thread with a
 * bunch of functors to receive input and a functor to deliver the
 * output. (Functions have exactly one output.) The input functors
 * detect that a change has occurred, and invoke the thread to process
 * the new values. The thread then uses the output functor to deliver
 * the result. The relationships look like this:
 *
 *  ufunc_input_functor --+--> ufunc_core --> ...
 *                        |
 *  ufunc_input_functor --+
 *                        |
 *  ufunc_input_functor --+
 *
 * There are enough input functors to take all the function inputs, 4
 * per functor. These inputs deliver the changed input value to the
 * ufunc_core, which carries the infrastructure for the thread. The
 * ufunc_core is also a functor whose output is connected to the rest
 * of the netlist. This is where the result is delivered back to the
 * netlist.
 *
 * This class relies to the vvp_wide_fun_* classes in vvp_net.h.
 */

class ufunc_core : public vvp_wide_fun_core {

    public:
      enum resolver_kind_t {
	    RESOLVER_NONE,
	    RESOLVER_VEC4,
	    RESOLVER_VEC2,
	    RESOLVER_REAL
      };

      ufunc_core(unsigned ow, vvp_net_t*ptr,
		 unsigned ninputs, unsigned nports, vvp_net_t**ports,
		 vvp_code_t start_address,
		 __vpiScope*call_scope,
		 char*scope_label,
		 resolver_kind_t resolver_kind = RESOLVER_NONE);
      virtual ~ufunc_core() override =0;

      __vpiScope*call_scope() { return call_scope_; }
      __vpiScope*func_scope() { return func_scope_; }

      void assign_bits_to_ports(vvp_context_t context);
      virtual void finish_thread() =0;
      void activate_resolver_without_drivers();

      /* A union resolver (IEEE 1800 4.9.5 across enabled switches) delivers
         its result to the island endpoints of a tran island instead of
         propagating into a single net. */
      void set_island_result(class vvp_island*island, const char*const*ports,
			     unsigned count);
      bool island_bound() const { return !island_ports_.empty(); }

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

    protected:
      void finish_thread_real_();
      void finish_thread_vec4_();
      bool finish_island_vec4_(void);
      bool finish_island_real_(void);
      void inject_island_vec4_(const vvp_vector4_t&val);
      void inject_island_real_(double val);

    private:
      void assign_resolver_to_port_(vvp_context_t context);
      void report_resolver_runtime_error_(const char*message);
      void recv_vec4_from_inputs(unsigned port) override;
      void recv_real_from_inputs(unsigned port) override;

      void invoke_thread_(void);


    private:
	// output width of the function node.
      unsigned owid_;
	// The vvp_net_t* objects for the function input ports. We use
      // these to write the input values to the reg input variable
      // functors for the thread.
      vvp_net_t**ports_;
      unsigned ports_count_;

	// A user-defined nettype resolver has one dynamic-array formal but
	// one input functor per current net driver. Ordinary .ufunc records
	// leave this disabled and retain their one-input-to-one-formal map.
      resolver_kind_t resolver_kind_;
      bool*input_valid_;
      bool resolver_error_reported_;

	// The island endpoints (if any) that receive the resolved value of
	// the nets joined by the switches of a tran island.
      class vvp_island*island_ = 0;
      std::vector<class vvp_net_t*>island_ports_;

	// This is a thread to execute the behavioral portion of the
	// function.
      vthread_t thread_;
      __vpiScope*call_scope_;
      __vpiScope*func_scope_;
      vvp_code_t code_;
};

#endif /* IVL_ufunc_H */

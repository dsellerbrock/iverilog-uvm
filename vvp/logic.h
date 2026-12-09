#ifndef IVL_logic_H
#define IVL_logic_H
/*
 * Copyright (c) 2000-2025 Stephen Williams (steve@icarus.com)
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

# include  "vvp_net.h"
# include  "schedule.h"
# include  <cstddef>
# include  <memory>

/*
 * vvp_fun_boolean_ is just a common hook for holding operands.
 */
class scalar_event_history;
struct vvp_boolean_state;

class vvp_fun_boolean_ : public vvp_net_fun_t, protected vvp_gen_event_s,
                         public automatic_hooks_s {

    public:
      explicit vvp_fun_boolean_(unsigned wid);
      ~vvp_fun_boolean_() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t p, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t) override;
      void recv_real(vvp_net_ptr_t p, double real,
                     vvp_context_t) override;

      void bind_net(vvp_net_t*net) { output_ = net; }
      void event_synchronous(bool flag) { event_synchronous_ = flag; }
      void signed_xz_mask(unsigned mask) { signed_xz_mask_ = mask; }
      void alloc_instance(vvp_context_t) override;
      void reset_instance(vvp_context_t) override;
      void initialize_instance(vvp_context_t) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t) override;
#endif

    protected:
      virtual vvp_vector4_t calculate(const vvp_vector4_t input[4]) const = 0;

    private:
      void run_run() override;
      vvp_vector4_t evaluate(const vvp_vector4_t input[4]) const;
      bool update_input(vvp_vector4_t&, unsigned&received, unsigned port,
                        const vvp_vector4_t&, unsigned base, bool partial);
      vvp_boolean_state* state(vvp_context_t);
      void update(vvp_context_t, unsigned, const vvp_vector4_t&, uint64_t,
                  unsigned base, bool partial);
      void receive(vvp_net_ptr_t, const vvp_vector4_t&, vvp_context_t,
                   unsigned base, bool partial);
      vvp_vector4_t input_[4];
      vvp_net_t*net_;
      vvp_net_t*output_ = nullptr;
      __vpiScope*scope_ = nullptr;
      unsigned context_idx_ = 0;
      scalar_event_history*history_ = nullptr;
      bool event_synchronous_ = false;
      unsigned signed_xz_mask_ = 0;
      unsigned received_ = 0;
};

class vvp_fun_and  : public vvp_fun_boolean_ {

    public:
      explicit vvp_fun_and(unsigned wid, bool invert);
      ~vvp_fun_and() override;

    private:
      vvp_vector4_t calculate(const vvp_vector4_t input[4]) const override;
      bool invert_;
};

class vvp_fun_equiv : public vvp_fun_boolean_ {

    public:
      explicit vvp_fun_equiv();
      ~vvp_fun_equiv() override;

    private:
      vvp_vector4_t calculate(const vvp_vector4_t input[4]) const override;
};

class vvp_fun_impl : public vvp_fun_boolean_ {

    public:
      explicit vvp_fun_impl();
      ~vvp_fun_impl() override;

    private:
      vvp_vector4_t calculate(const vvp_vector4_t input[4]) const override;
};

/*
 * vvp_fun_buf_not_ is just a common hook for holding operands.
 */
class vvp_fun_buf_not_ : public vvp_net_fun_t, protected vvp_gen_event_s {

    public:
      explicit vvp_fun_buf_not_(unsigned wid);
      ~vvp_fun_buf_not_() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t p, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t) override;
      void recv_real(vvp_net_ptr_t p, double real,
                     vvp_context_t ctx) override;

    protected:
      vvp_vector4_t input_;
      vvp_net_t*net_;
};

/*
 * The buffer functor is a very primitive functor that takes the input
 * from port-0 (and only port-0) and retransmits it as a vvp_vector4_t.
 * The retransmitted vector has all Z values changed to X, just like
 * the buf(Q,D) gate in Verilog.
 */
class vvp_fun_buf: public vvp_fun_buf_not_ {

    public:
      explicit vvp_fun_buf(unsigned wid);
      virtual ~vvp_fun_buf() override;

    private:
      void run_run() override;
};

/*
 * The vvp_fun_bufz is like the vvp_fun_buf, but it does not change
 * Z values to X -- it passes Z values unchanged.
 */
class vvp_fun_bufz: public vvp_net_fun_t {

    public:
      explicit vvp_fun_bufz();
      virtual ~vvp_fun_bufz() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t p, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t) override;
	//void recv_vec8(vvp_net_ptr_t port, const vvp_vector8_t&bit);
      void recv_real(vvp_net_ptr_t p, double bit,
                     vvp_context_t) override;

      // Enabled for input port boundaries that can be rewired by SDF.
      void track_input() { input_.reset(new vvp_vector4_t); }
      const vvp_vector4_t* input_value() const { return input_.get(); }

    protected:
      std::unique_ptr<vvp_vector4_t> input_;

};

/*
 * The vp_fun_buft is like the vvp_fun_bufz, but is completely
 * transparent to strengths.
 */
class vvp_fun_buft: public vvp_fun_bufz {

    public:
      void recv_vec8(vvp_net_ptr_t port, const vvp_vector8_t&bit) override;
    private:
};

/*
 * The driver of an undelayed explicit continuous assignment from a
 * whole packed two-state variable (IEEE 1800-2017/2023 4.9.1, 6.8
 * Table 6-7, 9.4.2). A value received before the simulation starts
 * (the variable's preload, including the default 0 of an
 * uninitialized variable) is staged and delivered with exactly one
 * Active event at time zero, so time-zero waiters observe the edge.
 * A real input change that arrives in Active before the queued
 * delivery forwards immediately through the ordinary path and
 * retires the pending delivery, so stale data cannot overwrite the
 * live value. Widths, partial offsets and drive strengths pass
 * through unchanged.
 */
class vvp_fun_bufz_t0 : public vvp_net_fun_t, protected vvp_gen_event_s {

    public:
      explicit vvp_fun_bufz_t0(unsigned str0 = 6, unsigned str1 = 6);
      virtual ~vvp_fun_bufz_t0() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t p, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid,
			vvp_context_t) override;
      void recv_real(vvp_net_ptr_t p, double bit,
                     vvp_context_t ctx) override;
      void recv_vec8(vvp_net_ptr_t p, const vvp_vector8_t&bit) override;

	/* The value the driver last delivered to its output, or 0 when
	   it has delivered nothing yet (its output reads as Z). */
      bool delivered_value(vvp_vector4_t&val) const;

    private:
      void run_run() override;
      void queue_preload_delivery_();
      void emit_(vvp_net_t*net, const vvp_vector4_t&val);

      vvp_net_t*net_;
      std::unique_ptr<vvp_vector4_t> staged_;
      std::unique_ptr<vvp_vector4_t> delivered_;
      bool have_pending_ = false;
	/* The output drive strength. When not the default strong drive,
	   deliveries are emitted as vvp_vector8_t so that resolved nets
	   see the weak drive (the strength wrapper this functor replaces). */
      unsigned char drive0_ = 6;
      unsigned char drive1_ = 6;
};

enum sel_type {SEL_PORT0, SEL_PORT1, SEL_BOTH};

/*
 * The muxz functor is an A-B mux device, with the data inputs on
 * ports 0 and 1. port 2 is the select input.
 *
 * The select input must be 1 bit wide. If it is 0, then the port-0
 * vector is passed out. If select is 1, then port-1 is passed
 * out. Otherwise, a vector is passed out that reflects x?: behavior
 * in Verilog. The width of the blended output is the width of the largest
 * input (port-0 or port-1) to enter the device. The narrow vector is
 * padded with X values.
 */
class vvp_fun_muxz : public vvp_net_fun_t, private vvp_gen_event_s {

    public:
      explicit vvp_fun_muxz(unsigned width);
      virtual ~vvp_fun_muxz() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t p, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t) override;
      void event_synchronous(bool flag) { event_synchronous_ = flag; }

    private:
      void run_run() override;
      void send_output(vvp_net_t*, vvp_context_t);

    private:
      vvp_vector4_t a_;
      vvp_vector4_t b_;
      vvp_net_t*net_;
      sel_type select_;
      bool has_run_;
      bool event_synchronous_ = false;
};

class vvp_fun_muxr : public vvp_net_fun_t, private vvp_gen_event_s {

    public:
      explicit vvp_fun_muxr();
      virtual ~vvp_fun_muxr() override;

      void recv_vec4(vvp_net_ptr_t p, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_real(vvp_net_ptr_t p, double bit,
                     vvp_context_t) override;

    private:
      void run_run() override;

    private:
      double a_;
      double b_;
      vvp_net_t*net_;
      sel_type select_;
};

class vvp_fun_not: public vvp_fun_buf_not_ {

    public:
      explicit vvp_fun_not(unsigned wid);
      virtual ~vvp_fun_not() override;

    private:
      void run_run() override;
};

class vvp_fun_or  : public vvp_fun_boolean_ {

    public:
      explicit vvp_fun_or(unsigned wid, bool invert);
      ~vvp_fun_or() override;

    private:
      vvp_vector4_t calculate(const vvp_vector4_t input[4]) const override;
      bool invert_;
};

class vvp_fun_xor  : public vvp_fun_boolean_ {

    public:
      explicit vvp_fun_xor(unsigned wid, bool invert);
      ~vvp_fun_xor() override;

    private:
      vvp_vector4_t calculate(const vvp_vector4_t input[4]) const override;
      bool invert_;
};

#endif /* IVL_logic_H */

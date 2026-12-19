#ifndef IVL_delay_H
#define IVL_delay_H
/*
 * Copyright 2005-2026 Stephen Williams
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

# include  <stddef.h>
# include  <list>
# include  <map>
# include  <memory>
# include  <set>
# include  <vector>
# include  "vvp_net.h"
# include  "schedule.h"

class vvp_fun_signal_object_sa;
struct __vpiInterModPathDelay;

enum delay_edge_t {
      DELAY_EDGE_01 = 0, DELAY_EDGE_10, DELAY_EDGE_0z,
      DELAY_EDGE_z1,     DELAY_EDGE_1z, DELAY_EDGE_z0,
      DELAY_EDGE_0x,     DELAY_EDGE_x1, DELAY_EDGE_1x,
      DELAY_EDGE_x0,     DELAY_EDGE_xz, DELAY_EDGE_zx,
      DELAY_EDGE_COUNT
};

/*
 * Instances of this object are functions that calculate the delay for
 * the transition from the source vvp_bit4_t value to the destination
 * value.
 */
class vvp_delay_t {

    public:
      vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall);
      vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall, vvp_time64_t decay);
      ~vvp_delay_t();

      vvp_time64_t get_delay(vvp_bit4_t from, vvp_bit4_t to) const;
      vvp_time64_t get_min_delay() const;

      void set_rise(vvp_time64_t val);
      void set_fall(vvp_time64_t val);
      void set_decay(vvp_time64_t val);
      void set_ignore_decay();

    private:
      vvp_time64_t rise_, fall_, decay_;
      vvp_time64_t min_delay_;
      bool ignore_decay_;

      void calculate_min_delay_();
};

struct vvp_delay_expr_t {
      vvp_code_t code;
      vvp_time64_t ticks;
      bool real;
};

/* vvp_fun_delay
 * This is a lighter weight version of vvp_fun_drive, that only
 * carries delays. The output that it propagates is vvp_vector4_t so
 * drive strengths are lost, but then again it doesn't go through the
 * effort of calculating strength values either.
 *
 * The node needs a pointer to the vvp_net_t input so that it knows
 * how to find its output when propagating delayed output.
 *
 * NOTE: This node supports vec4 and real by repeating whatever was
 * input. This is a bit of a hack, as it may be more efficient to
 * create the right type of vvp_fun_delay_real.
 */
class vvp_fun_delay  : public vvp_net_fun_t, private vvp_gen_event_s {

      enum delay_type_t {UNKNOWN_DELAY, VEC4_DELAY, VEC8_DELAY, REAL_DELAY};
      struct event_ {
	    explicit event_(vvp_time64_t s) : sim_time(s) {
		  ptr_real = 0.0;
		  next = NULL;
	    }
	    void (vvp_fun_delay::*run_run_ptr)(const struct vvp_fun_delay::event_*cur);
	    const vvp_time64_t sim_time;
	    vvp_vector4_t ptr_vec4;
	    vvp_vector8_t ptr_vec8;
	    double ptr_real;
	    struct event_*next;
      };

      struct bit_event_;
      typedef std::list<struct bit_event_*> bit_event_list_t;
      typedef std::map<vvp_time64_t, bit_event_list_t> bit_event_map_t;
      struct bit_event_ {
	    bit_event_(vvp_time64_t time, unsigned index)
	    : sim_time(time), bit_index(index), bit4_value(BIT4_X) { }

	    vvp_time64_t sim_time;
	    unsigned bit_index;
	    vvp_bit4_t bit4_value;
	    vvp_scalar_t scalar_value;
	    bit_event_map_t::iterator bucket;
	    bit_event_list_t::iterator position;
      };

    public:
      vvp_fun_delay(vvp_net_t*net, unsigned width, const vvp_delay_t&d,
		    bool per_bit = false, bool whole_vector = false,
		    bool member_delay = false);
      ~vvp_fun_delay() override;

      bool bind_member_delay(unsigned slot, const vvp_fun_signal_object_sa*root,
			     const std::vector<uint64_t>&path, uint64_t type);
      void set_member_delay_signal_signed(unsigned slot, bool is_signed);

      void initialize_udp_output(const vvp_vector4_t&bit);
      void set_delay_exprs(__vpiScope*scope, const vvp_delay_expr_t*exprs,
			   unsigned count);

	// The rise, fall or decay delay this functor applies (37.47
	// vpi_get_delays() on a continuous assignment).
      vvp_time64_t get_delay(vvp_bit4_t from, vvp_bit4_t to) const;
      bool get_delays(vvp_time64_t (&values)[3]) const;

	// Values at the input and output terminals of a delay device.
      const vvp_vector4_t& vpi_input_value() const { return vpi_input_vec4_; }
      const vvp_vector4_t& vpi_output_value() const { return vpi_output_vec4_; }

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec8(vvp_net_ptr_t port, const vvp_vector8_t&bit) override;
      void recv_real(vvp_net_ptr_t port, double bit,
                     vvp_context_t) override;

      void recv_vec4_pv(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t ctx) override;
      void recv_vec8_pv(vvp_net_ptr_t ptr, const vvp_vector8_t&bit,
			unsigned base, unsigned vwid) override;

    private:
      virtual void run_run() override;


      void run_run_vec4_(const struct vvp_fun_delay::event_*cur);
      void run_run_vec8_(const struct vvp_fun_delay::event_*cur);
      void run_run_real_(const struct vvp_fun_delay::event_*cur);
      void recv_vec4_per_bit_(const vvp_vector4_t&bit);
      void recv_vec8_per_bit_(const vvp_vector8_t&bit);
      vvp_time64_t whole_vector_delay_(const vvp_vector4_t&bit) const;
      vvp_time64_t whole_vector_delay_(const vvp_vector8_t&bit) const;
      void sample_member_delays_(vvp_delay_t&delay) const;
      template <class T>
      bool defer_member_startup_(delay_type_t type, T event_::*field,
				 const T&value);
      vvp_time64_t delay_ticks_(const vvp_vector4_t&value) const;
      vvp_time64_t delay_ticks_(double value) const;
      bool sample_delays_(vvp_delay_t&delays) const;
      bool preload_(delay_type_t type);
      struct eval_state_;
      template<class T>
      bool buffer_sampled_input_(vvp_net_ptr_t port, delay_type_t type,
				 const T&value, T eval_state_::*preload_value);

    private:
      vvp_net_t*net_;
      vvp_delay_t delay_;
      delay_type_t type_;
      bool initial_; // Indicates if the value is still the initial value.
      bool delay_initialized_; // Whether the (possibly variable) delay is known.
      bool var_delay_known_; // Whether a variable (member) delay value has arrived.
      bool seen_first_recv_; // Whether a data receive has been seen.
      bool pending_data_valid_;
      int pending_type_;
      vvp_vector4_t pending_vec4_;
      vvp_vector8_t pending_vec8_;
      double pending_real_;
      bool pending_scheduled_;
      bool per_bit_;
      bool whole_vector_;
      struct member_delays;
      std::unique_ptr<member_delays> member_delays_;
      eval_state_*eval_ = 0;

      vvp_vector4_t cur_vec4_;
      vvp_vector8_t cur_vec8_;
      double cur_real_;
      vvp_vector4_t vpi_input_vec4_;
      vvp_vector4_t vpi_output_vec4_;
      vvp_time64_t round_, scale_; // Needed to scale variable time values.
      bit_event_map_t bit_events_;
      std::vector<struct bit_event_*> pending_bits_;
      std::set<vvp_time64_t> wake_times_;

      struct event_ *list_;
      void enqueue_(struct event_*cur)
      {
	    if (list_) {
		  cur->next = list_->next;
		  list_->next = cur;
		  list_ = cur;
	    } else {
		  cur->next = cur;
		  list_ = cur;
	    }
      }
      struct bit_event_* enqueue_bit_(vvp_time64_t time, unsigned index);
      void cancel_bit_(struct bit_event_*cur);
      void arm_wakeup_();
      struct event_* dequeue_(void)
      {
	    if (list_ == 0)
		  return 0;
	    struct event_*cur = list_->next;
	    if (list_ == cur)
		  list_ = 0;
	    else
		  list_->next = cur->next;
	    return cur;
      }
      void cancel_all_events_(void);
      bool clean_pulse_events_(vvp_time64_t use_delay, const vvp_vector4_t&bit);
      bool clean_pulse_events_(vvp_time64_t use_delay, const vvp_vector8_t&bit);
      bool clean_pulse_events_(vvp_time64_t use_delay, double bit);
// Delete this when done!
      void clean_pulse_events_(vvp_time64_t use_delay);
};

/*
* These objects implement module delay paths. The fun_modpath functor
* is the output of the modpath, and the vvp_fun_modpath_src is the
* source of the modpath. The modpath source tracks events on the
* inputs to enable delays, and the vvp_fun_modpath, when it's time to
* schedule, looks at the associated modpath_src objects for which
* paths are active.
*/
class vvp_fun_modpath;
class vvp_fun_modpath_src;

class vvp_fun_modpath  : public vvp_net_fun_t, private vvp_gen_event_s {

      struct pulse_event_;
      typedef std::list<pulse_event_*> pulse_event_list_t;
      typedef std::map<vvp_time64_t, pulse_event_list_t> pulse_event_map_t;
      struct pulse_event_ {
	    pulse_event_(vvp_time64_t time, const vvp_vector4_t& from,
			 const vvp_vector4_t& to)
	    : sim_time(time), from(from), to(to) { }
	    vvp_time64_t sim_time;
	    vvp_vector4_t from;
	    vvp_vector4_t to;
	    pulse_event_map_t::iterator bucket;
	    pulse_event_list_t::iterator position;
      };

      struct pulse_wakeup_ : vvp_gen_event_s {
	    explicit pulse_wakeup_(vvp_fun_modpath*owner) : owner_(owner) { }
	    void run_run() override;
	    vvp_fun_modpath* owner_;
      };

      struct resolve_wakeup_ : vvp_gen_event_s {
	    explicit resolve_wakeup_(vvp_fun_modpath*owner) : owner_(owner) { }
	    void run_run() override;
	    vvp_fun_modpath* owner_;
      };

      struct bit_wakeup_ : vvp_gen_event_s {
	    bit_wakeup_(vvp_fun_modpath*owner, unsigned index, vvp_bit4_t value)
	    : owner_(owner), index_(index), value_(value) { }
	    void run_run() override;
	    vvp_fun_modpath* owner_;
	    unsigned index_;
	    vvp_bit4_t value_;
      };

    public:
      vvp_fun_modpath(vvp_net_t*net, unsigned width, bool showcancelled,
		      bool ondetect);
      ~vvp_fun_modpath() override;

      void add_modpath_src(vvp_fun_modpath_src*that, bool ifnone);
      void set_has_conditional_paths() { has_conditional_paths_ = true; }
      void set_has_dst_parts() { has_dst_parts_ = true; }

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;

      const vvp_vector4_t& delay_input() const { return input_vec4_; }
      const vvp_vector4_t& delay_output() const { return *last_sent_; }

    private:
      virtual void run_run() override;
      void send_full_(const vvp_vector4_t&bit);
      pulse_event_* enqueue_pulse_event_(vvp_time64_t time,
					 const vvp_vector4_t& from,
					 const vvp_vector4_t& to);
      void cancel_pulse_event_(pulse_event_*event);
      void reschedule_pulse_event_(pulse_event_*event, vvp_time64_t time,
				   const vvp_vector4_t&from,
				   const vvp_vector4_t&to);
      void schedule_pulse_transition_(vvp_time64_t delay,
				      vvp_time64_t reject,
				      vvp_time64_t error,
				      const vvp_vector4_t&bit);
      void run_pulse_events_();
      void run_bit_event_(unsigned index, vvp_bit4_t value);
      bool select_delays_(int index, bool from_now, vvp_time64_t out_at[12],
			  vvp_time64_t reject_at[12],
			  vvp_time64_t error_at[12]);
      bool path_input_changed_() const;
      void schedule_transition_(const vvp_vector4_t&bit);
      void resolve_pending_();

    private:
      vvp_net_t*net_;

      vvp_vector4_t input_vec4_;
      vvp_vector4_t cur_vec4_;
      vvp_vector4_t out_vec4_;
      vvp_vector4_t full_vec4_;
	/* Points to the per-bit output or the most recent whole-vector send. */
      const vvp_vector4_t*last_sent_;

      vvp_fun_modpath_src*src_list_;
      vvp_fun_modpath_src*ifnone_list_;
      pulse_event_map_t pulse_events_;
      pulse_event_*pending_pulse_;
      bool has_conditional_paths_;
      bool has_dst_parts_;
	// When the last output change arrived (see path_input_changed_).
      bool seen_change_;
      vvp_time64_t last_change_time_;
      bool showcancelled_;
	// pulsestyle_ondetect: a pulse filtered to X goes to X at once.
      bool ondetect_;
      std::list<vvp_vector4_t> pending_bits_;

    private: // not implemented
      vvp_fun_modpath(const vvp_fun_modpath&);
      vvp_fun_modpath& operator= (const vvp_fun_modpath&);
};

class vvp_fun_modpath_src  : public vvp_net_fun_t {

      friend class vvp_fun_modpath;

    public:
      explicit vvp_fun_modpath_src(vvp_time64_t const del[12], bool active = true);
    protected:
      ~vvp_fun_modpath_src() override;

    public:
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      virtual bool test_vec4(const vvp_vector4_t&bit);

      void get_delay12(vvp_time64_t out[12]) const;
      void put_delay12(const vvp_time64_t in[12]);
      void get_pulse_limits12(vvp_time64_t reject[12],
                              vvp_time64_t error[12]) const;
      void put_pulse_limits12(const vvp_time64_t reject[12],
                              const vvp_time64_t error[12]);
      bool has_pulse_limits() const { return pulse_limits_set_; }
	// The path drives the output bits [base, base+wid); wid 0 is all.
      void set_dst_part(unsigned base, unsigned wid)
      { dst_base_ = base; dst_width_ = wid; }
	// Only the source bits [base, base+wid) trigger the path.
      void set_src_part(unsigned base, unsigned wid)
      { src_base_ = base; src_width_ = wid; }

    private:
      bool covers_(int index) const
      { return index < 0 || dst_width_ == 0
	    || ((unsigned)index >= dst_base_
		&& (unsigned)index < dst_base_ + dst_width_); }
      unsigned dst_base_ = 0;
      unsigned dst_width_ = 0;
      unsigned src_base_ = 0;
      unsigned src_width_ = 0;
      vvp_vector4_t src_sel_;
	// FIXME: Needs to be a 12-value array
      vvp_time64_t delay_[12];
      vvp_time64_t pulse_reject_[12];
      vvp_time64_t pulse_error_[12];
      bool pulse_limits_set_;
	// Used by vvp_fun_modpath to keep a list of modpath_src objects.
      vvp_fun_modpath_src*next_;

      vvp_time64_t wake_time_;
      bool condition_flag_;
	// An edge-sensitive path is active only after its latest input change
	// matches the specified edge.
      bool edge_active_;

    private:
      vvp_fun_modpath_src(const vvp_fun_modpath_src&);
      vvp_fun_modpath_src& operator = (const vvp_fun_modpath_src&);
};

class vvp_fun_modpath_edge  : public vvp_fun_modpath_src {

    public:
      vvp_fun_modpath_edge(vvp_time64_t del[12], bool pos, bool neg);

      bool test_vec4(const vvp_vector4_t&bit) override;

    private:
      vvp_bit4_t old_value_;
      bool posedge_;
      bool negedge_;
};

/*
* The intermodpath is used to implement the SDF INTERCONNECT feature
* Upon a (INTERCONNECT ...) statement an intermodpath will be inserted
* between port1 and port2 and its delay can be annotated
*/
class vvp_fun_intermodpath  : public vvp_net_fun_t, private vvp_gen_event_s {

      struct pulse_event_;
      typedef std::list<pulse_event_*> pulse_event_list_t;
      typedef std::map<vvp_time64_t, pulse_event_list_t> pulse_event_map_t;
      struct pulse_event_ {
	    pulse_event_(vvp_time64_t time, const vvp_vector4_t& from,
			 const vvp_vector4_t& to)
	    : sim_time(time), from(from), to(to) { }
	    vvp_time64_t sim_time;
	    vvp_vector4_t from;
	    vvp_vector4_t to;
	    pulse_event_map_t::iterator bucket;
	    pulse_event_list_t::iterator position;
      };

      struct pulse_wakeup_ : vvp_gen_event_s {
	    explicit pulse_wakeup_(vvp_fun_intermodpath*owner) : owner_(owner) { }
	    void run_run() override;
	    vvp_fun_intermodpath* owner_;
      };

    public:
	// An island's charge channel uses the same edge delays as the
	// annotated path, with its own history and pending transitions.
      vvp_fun_intermodpath(vvp_net_t*net, unsigned width,
			   const vvp_fun_intermodpath*timing = nullptr);
      vvp_fun_intermodpath(vvp_net_t*net, const vvp_vector4_t&live);
      ~vvp_fun_intermodpath() override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t) override;

      void get_delay12(vvp_time64_t out[12]) const;
      void put_delay12(const vvp_time64_t in[12]);
      const vvp_vector4_t& delay_input() const { return input_; }
      const vvp_vector4_t& delay_output() const { return output_; }
      std::unique_ptr<__vpiInterModPathDelay> delay_device;

    private:
      void run_run() override;
      pulse_event_* enqueue_pulse_event_(vvp_time64_t time,
						 const vvp_vector4_t& from,
						 const vvp_vector4_t& to);
      void cancel_pulse_event_(pulse_event_*event);
      void schedule_pulse_transition_(vvp_time64_t delay, vvp_vector4_t from);
      void run_pulse_events_();

    private:
      vvp_net_t*net_;
      const vvp_fun_intermodpath* timing_;

      vvp_vector4_t input_;
      vvp_vector4_t output_;

      vvp_time64_t delay_[12];
      pulse_event_map_t pulse_events_;
      pulse_event_*pending_pulse_;

    private: // not implemented
      vvp_fun_intermodpath(const vvp_fun_intermodpath&);
      vvp_fun_intermodpath& operator= (const vvp_fun_intermodpath&);
};

/*
 * A continuous assignment from a procedural variable -- a variable port
 * connection or `assign net = var' -- is a process of its own (IEEE
 * 1800-2017/2023 10.3, 23.3.3). It runs after the writing process
 * suspends, so it observes only the variable's value at that point, not
 * the intermediate values of a default-then-override sequence of blocking
 * assignments. Deliver at most one value per Active event, and only when it
 * differs from the value last delivered. Without this, two always_comb
 * blocks coupled through ports can trigger each other forever on those
 * intermediate values (IEEE 4.7 permits either order; this is the one other
 * simulators use).
 */
class vvp_fun_sample  : public vvp_net_fun_t, private vvp_gen_event_s {

    public:
      explicit vvp_fun_sample(vvp_net_t*net, bool reactive = false);
      ~vvp_fun_sample() override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                        unsigned base, unsigned vwid, vvp_context_t) override;
      const vvp_vector4_t& input_value() const { return value_; }

    private:
      void run_run() override;

      vvp_net_t*net_;
      vvp_vector4_t value_;
      vvp_vector4_t sent_;
      bool scheduled_;
      bool sent_valid_;
      bool reactive_;
};

#endif /* IVL_delay_H */

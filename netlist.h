#ifndef IVL_netlist_H
#define IVL_netlist_H
/*
 * Copyright (c) 1998-2026 Stephen Williams (steve@icarus.com)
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

/*
 * The netlist types, as described in this header file, are intended
 * to be the output from elaboration of the source design. The design
 * can be passed around in this form to the various stages and design
 * processors.
 */
# include  <string>
# include  <cstdint>
# include  <map>
# include  <list>
# include  <memory>
# include  <vector>
# include  <set>
# include  <utility>
# include  "ivl_target.h"
# include  "ivl_target_priv.h"
# include  "pform_types.h"
# include  "config.h"
# include  "nettypes.h"
# include  "verinum.h"
# include  "verireal.h"
# include  "StringHeap.h"
# include  "HName.h"
# include  "LineInfo.h"
# include  "Attrib.h"
# include  "PScope.h"
# include  "PUdp.h"

#ifdef HAVE_IOSFWD
# include  <iosfwd>
#else
# include  <iostream>
#endif

class Design;
class Link;
class Module;
class Nexus;
class NetEvent;
class NetEEvent;
class NetNet;
class NetNode;
class NetObj;
class NetPins;
class NetProc;
class NetProcTop;
class NetRelease;
class NetScope;
class NetEvProbe;
class NetExpr;
class PEEvent;
struct clocking_event_term_t {
      int edge;
      bool named;
      NetExpr*expr;
      NetExpr*guard;
};
class NetEAccess;
class NetEConstEnum;
class NetESignal;
class NetESelect;
class NetFuncDef;
class NetNetType;
class NetInterconnectType;
class NetRamDq;
class NetTaskDef;
class NetEvTrig;
class NetEvNBTrig;
class PEIdent;

/* Resolve a class event reference for expression-level .triggered access. */
NetExpr* elaborate_class_event_target(Design*, NetScope*, const PEIdent*,
					     const pform_name_t&,
					     unsigned&slot_out);

/* Return the current blocking-visible procedural carrier for a signal while
 * synth2 lowers an ordered process, or nullptr outside that context. */
NetNet* synth_blocking_read_signal(Design*, NetScope*, NetNet*);

/* During target emission, converted procedure trees are consumed and
 * released while their shared NetEvent objects remain available to later
 * procedures. The compiler is single-threaded and emits one design at a
 * time, so this phase switch is process-global. */
void net_event_target_release_mode(bool flag);
class NetEvWait;
class PClass;
class PExpr;
class PLet;
class PGModule;
class PTask;
class PFunction;
class PGenerate;
class PPackage;
class PTaskFunc;
class PWire;
class data_type_t;
struct enum_type_t;
class netclass_t;
class netdarray_t;
class netparray_t;
class netuarray_t;
class netqueue_t;
class netenum_t;
class netstruct_t;
class netvector_t;

struct target;
struct functor_t;

#if defined(__cplusplus) && defined(_MSC_VER)
# define ENUM_UNSIGNED_INT : unsigned int
#else
# define ENUM_UNSIGNED_INT
#endif

std::ostream& operator << (std::ostream&o, ivl_variable_type_t val);

extern void join_island(NetPins*obj);

class Link {

      friend void connect(Link&, Link&);
      friend class NetPins;
      friend class Nexus;
      friend class NexusSet;

    public:
      enum DIR ENUM_UNSIGNED_INT { PASSIVE, INPUT, OUTPUT };
    private: // Only NetPins can create/delete Link objects
      Link();
      ~Link();

    public:
	// Manipulate the link direction.
      void set_dir(DIR d);
      DIR get_dir() const;

	// Set the delay for all the drivers to this nexus.
      void drivers_delays(const NetExpr*rise, const NetExpr*fall, const NetExpr*decay);

	// A link has a drive strength for 0 and 1 values. The drive0
	// strength is for when the link has the value 0, and drive1
	// strength is for when the link has a value 1.
      void drive0(ivl_drive_t);
      void drive1(ivl_drive_t);

	// This sets the drives for all drivers of this link, and not
	// just the current link.
      void drivers_drive(ivl_drive_t d0, ivl_drive_t d1);

      ivl_drive_t drive0() const;
      ivl_drive_t drive1() const;

      void cur_link(NetPins*&net, unsigned &pin);
      void cur_link(const NetPins*&net, unsigned &pin) const;

	// Get a pointer to the nexus that represents all the links
	// connected to me.
      Nexus* nexus();
      const Nexus* nexus()const;

	// Return a pointer to the next link in the nexus.
      Link* next_nlink();
      const Link* next_nlink() const;

	// Remove this link from the set of connected pins. The
	// destructor will automatically do this if needed.
      void unlink();

	// Return true if this link is connected to anything else.
      bool is_linked() const;

	// Return true if these pins are connected.
      bool is_linked(const Link&that) const;

	// Return true if this is the same pin of the same object of
	// that link.
      bool is_equal(const Link&that) const;

	// Return information about the object that this link is
	// a part of. Note that the get_obj() method can return NIL if
	// this Link is part of a NexusSet. That should be OK, because
	// they are collection variables, and not functional parts of
	// a design.
      const NetPins*get_obj() const;
      NetPins*get_obj();
      unsigned get_pin() const;

      void dump_link(std::ostream&fd, unsigned ind) const;

    private:
	// The NetNode manages these. They point back to the
	// NetNode so that following the links can get me here.
      union {
	    NetPins *node_;
	    unsigned pin_;
      };

      bool pin_zero_     : 1;
      DIR dir_           : 2;
      ivl_drive_t drive0_ : 3;
      ivl_drive_t drive1_ : 3;

    private:
      Nexus* find_nexus_() const;

    private:
	// The Nexus uses these to maintain its list of Link
	// objects. If this link is not connected to anything,
	// then these pointers are both nil.
      Link *next_;
      Nexus*nexus_;

    private: // not implemented
      Link(const Link&);
      Link& operator= (const Link&);
};


class NetPins : public LineInfo {

    public:
      explicit NetPins(unsigned npins);
      virtual ~NetPins() override;

      unsigned pin_count() const { return npins_; }

      Link&pin(unsigned idx);
      const Link&pin(unsigned idx) const;

      void dump_node_pins(std::ostream&, unsigned, const char**pin_names =0) const;
      void set_default_dir(Link::DIR d);

      bool is_linked() const;
      bool pins_are_virtual(void) const;
      void devirtualize_pins(void);

	/* The DLL target has copied every structural nexus by end_nodes().
	 * Release the source-only Link arrays and Nexus rings without changing
	 * the lifetime of the NetPins-derived object. This is a terminal
	 * operation: later target conversion may inspect signals and branches,
	 * but must not inspect their source connectivity. */
      size_t release_terminal_connectivity();

	// This is for showing a brief description of the object to
	// the stream. It is used for debug and diagnostics.
      virtual void show_type(std::ostream&fd) const;

    private:
      enum { TERMINAL_DIR_ = 3 };
      bool connectivity_released_() const
      {
            return static_cast<unsigned>(default_dir_) == TERMINAL_DIR_;
      }
      Link*pins_;
      const unsigned npins_;
      Link::DIR default_dir_;
};

/* =========
 * A NetObj is anything that has any kind of behavior in the
 * netlist. Nodes can be gates, registers, etc. and are linked
 * together to form a design web.
 *
 * The web of nodes that makes up a circuit is held together by the
 * Link class. There is a link for each pin. All mutually connected
 * pins form a ring of links.
 *
 * A link can be INPUT, OUTPUT or PASSIVE. An input never drives the
 * signal, and PASSIVE never receives the value of the signal. Wires
 * are PASSIVE, for example.
 *
 * A NetObj also has delays specified as rise_time, fall_time and
 * decay_time. The rise and fall time are the times to transition to 1
 * or 0 values. The decay_time is the time needed to decay to a 'bz
 * value, or to decay of the net is a trireg. The exact and precise
 * interpretation of the rise/fall/decay times is typically left to
 * the target to properly interpret.
 */
class NetObj  : public NetPins, public Attrib {

    public:
	// The name of the object must be a permallocated string. A
	// lex_strings string, for example.
      explicit NetObj(NetScope*s, perm_string n, unsigned npins);
      virtual ~NetObj() override;

      NetScope* scope();
      const NetScope* scope() const;

      perm_string name() const { return name_; }
      void rename(perm_string n) { name_ = n; }

      const NetExpr* rise_time() const { return delay1_; }
      const NetExpr* fall_time() const { return delay2_; }
      const NetExpr* decay_time() const { return delay3_; }

      void rise_time(const NetExpr* d) { delay1_ = d; }
      void fall_time(const NetExpr* d) { delay2_ = d; }
      void decay_time(const NetExpr* d) { delay3_ = d; }

      void dump_obj_attr(std::ostream&, unsigned) const;

      virtual void show_type(std::ostream&fd) const override;

    private:
      NetScope*scope_;
      perm_string name_;
      const NetExpr* delay1_;
      const NetExpr* delay2_;
      const NetExpr* delay3_;
};

/*
* Objects that can be island branches are derived from this. (It is
* possible for an object to be a NetObj and an IslandBranch.) This is
* used to collect island information about the node.
*/

class IslandBranch {
    public:
      explicit IslandBranch(ivl_discipline_t dis =0) : island_(0), discipline_(dis) { }

      ivl_island_t get_island() const { return island_; }

      friend void join_island(NetPins*);

    private:
      ivl_island_t island_;
      ivl_discipline_t discipline_;
};

/*
 * A NetBranch is a construct of Verilog-A that is a branch between
 * two nodes. The branch has exactly 2 pins and a discipline.
 *
 * pin(0) is the source of flow through a branch and the plus side of
 * potential. Pin(1) is the sink of flow and the minus (or ground) of
 * potential.
 */
class NetBranch  : public NetPins, public IslandBranch {

    public:
      explicit NetBranch(ivl_discipline_t dis);
      explicit NetBranch(ivl_discipline_t dis, perm_string name);
      ~NetBranch() override;

	// If the branch is named, this returns the name.
      perm_string name() const { return name_; }

      ivl_branch_s* target_obj() const { return &target_obj_; }

      void dump(std::ostream&, unsigned) const;

    private:
      perm_string name_;

      mutable ivl_branch_s target_obj_;

	// The design class uses this member to list the branches.
      friend class Design;
      NetBranch*next_;
};

/*
 * The Nexus represents a collection of links that are joined
 * together. Each link has its own properties, this class holds the
 * properties of the group.
 *
 * The links in a nexus are grouped into a circularly linked list,
 * with the nexus pointing to the last Link. Each link in turn points
 * to the next link in the nexus, with the last link pointing back to
 * the first. The last link also has a non-nil nexus_ pointer back to
 * this nexus.
 *
 * The t_cookie() is an ivl_nexus_t that the code generator uses to
 * store data in the nexus. When a Nexus is created, this cookie is
 * set to nil. The code generator may set the cookie once. This locks
 * the nexus, and rewrites the Link list to be optimal for the code
 * generator. In the process, *all* of the other methods are no longer
 * functional.
 */
class Nexus {

      friend void connect(Link&, Link&);
      friend class Link;
      friend class NetPins;

    private:
	// Only Link objects can create (or delete) Nexus objects
      explicit Nexus(Link&r);
      ~Nexus();

    public:
	// Nexus objects are deleted when their link rings are merged. Users that
	// cache a Nexus pointer across connect operations can compare this epoch
	// before dereferencing the cached identity.
	static std::uint64_t identity_generation();

	  void connect(Link&r);

      const char* name() const;

      void drivers_delays(const NetExpr*rise, const NetExpr*fall, const NetExpr*decay);
      void drivers_drive(ivl_drive_t d0, ivl_drive_t d1);

      Link*first_nlink();
      const Link* first_nlink()const;

	/* Get the width of the Nexus, or 0 if there are no vectors
	   (in the form of NetNet objects) linked. */
      unsigned vector_width() const;

      NetNet* pick_any_net();

      NetNode* pick_any_node();

      /* This method counts the number of input and output links for
         this nexus, and assigns the results to the output arguments. */
      void count_io(unsigned&inp, unsigned&out) const;

	/* This method returns true if there are any assignments that
	   use this nexus as an l-value. This can be true if the nexus
	   is a variable, but also if this is a net with a force. */
      bool assign_lval() const;

	/* This method returns true if there are any inputs
	   attached to this nexus but no drivers. */
      bool has_floating_input() const;

	/* This method returns true if there are any drivers
	   (including variables) attached to this nexus. */
      bool drivers_present() const;

	/* This method returns true if all the possible drivers of
	   this nexus are constant. It will also return true if there
	   are no drivers at all. */
      bool drivers_constant() const;

	/* Given the nexus has constant drivers, this method returns
	   the value that has been driven. */
      verinum::V driven_value() const;
      verinum driven_vector() const;

	/* Return a mask of the bits of this vector that are
	   driven. This is usually all false or all true, but in
	   special cases it may be a blend. */
      std::vector<bool> driven_mask(void)const;

	/* Claim bits written by a synthesized procedural process. Return true
	   if any claimed bit already belongs to another synthesized process. */
      bool claim_synthesized_process_driver(unsigned base, unsigned wid);
      bool has_synthesized_process_driver() const;
      bool has_synthesized_process_driver(unsigned bit) const;
      void synthesized_process_variable_type(ivl_variable_type_t type);
      ivl_variable_type_t synthesized_process_variable_type() const;

	/* Snapshot structural drivers that existed before process synthesis.
	   Final process-output initialization uses this to avoid placing an
	   X/zero filler on bits already owned by a continuous driver. */
      void capture_pre_synthesis_driver_mask();
      bool has_pre_synthesis_driver(unsigned bit) const;

	/* The code generator sets an ivl_nexus_t to attach code
	   generation details to the nexus. */
      ivl_nexus_t t_cookie() const { return t_cookie_; }
      void t_cookie(ivl_nexus_t) const;

    private:
      Link*list_;
      void unlink(Link*);
      void detach_all_links_();

      mutable char* name_; /* Cache the calculated name for the Nexus. */
      mutable ivl_nexus_t t_cookie_;

      enum VALUE { NO_GUESS, V0, V1, Vx, Vz, VAR };
      mutable VALUE driven_;

      std::vector<bool> synthesized_process_driver_mask_;
      std::vector<bool> pre_synthesis_driver_mask_;
      ivl_variable_type_t synthesized_process_variable_type_;

    private: // not implemented
      Nexus(const Nexus&);
      Nexus& operator= (const Nexus&);
};

inline void connect(Nexus*l, Link&r) { l->connect(r); }

class NexusSet {

    public:
      struct elem_t {
	    inline elem_t(Nexus*n, unsigned b, unsigned w)
	    : base(b), wid(w)
	    {
		  lnk.set_dir(Link::PASSIVE);
		  n->connect(lnk);
	    }
	    inline elem_t() : base(0), wid(0)
	    {
	    }
	    inline bool operator == (const struct elem_t&that) const
	    { return lnk.is_linked(that.lnk) && base==that.base && wid==that.wid; }

	    bool contains(const struct elem_t&that) const;

	    Link lnk;
	    unsigned base;
	    unsigned wid;
	  private:
	    elem_t(const elem_t&);
	    elem_t& operator= (elem_t&);
      };

    public:
      ~NexusSet();
      NexusSet();

      size_t size() const;

	// Add the nexus/part to the set, if it is not already present.
      void add(Nexus*that, unsigned base, unsigned wid);
      void add(const NexusSet&that);

	// Remove the nexus from the set, if it is present.
      void rem(const NexusSet&that);

      // Remove overlapping nexus intervals, retaining any uncovered bits.
      void rem_intersect(const NexusSet&that);

      unsigned find_nexus(const elem_t&that) const;

      elem_t& at(unsigned idx);
      inline elem_t& operator[] (unsigned idx) { return at(idx); }

	// Return true if this set contains every nexus/part in that
	// set. That means that every bit of that set is accounted for
	// this set.
      bool contains(const NexusSet&that) const;

	// Return true if this set contains any nexus in that set.
      bool intersect(const NexusSet&that) const;

    private:
	// NexSet items are canonical part selects of vectors.
      std::vector<struct elem_t*> items_;

	// Large sets use a lazily allocated exact-match index. Keep the
	// implementation out of this widely included header so that the common
	// small NexusSet remains cheap.
      struct index_t;
      mutable index_t* index_;

      size_t bsearch_(const struct elem_t&that) const;
      size_t bsearch_(const Nexus*that, unsigned base, unsigned wid) const;
      void invalidate_index_() const;
      void rem_(const struct elem_t*that);
      bool contains_(const elem_t&that) const;

    private: // not implemented
      NexusSet(const NexusSet&);
      NexusSet& operator= (const NexusSet&);
};

/*
 * A NetBus is a transparent device that is merely a bunch of pins
 * used to tie some pins to. It is a convenient way to collect a
 * bundle of pins and pass that bundle around.
 */
class NetBus  : public NetObj {

    public:
      NetBus(NetScope*scope, unsigned pin_count);
      ~NetBus() override;

      unsigned find_link(const Link&that) const;

    private: // not implemented
      NetBus(const NetBus&);
      NetBus& operator= (const NetBus&);
};

/*
 * A NetNode is a device of some sort, where each pin has a different
 * meaning. (i.e., pin(0) is the output to an and gate.) NetNode
 * objects are listed in the nodes_ of the Design object.
 */
class NetNode  : public NetObj {

    public:
	// The name parameter must be a permallocated string.
      explicit NetNode(NetScope*s, perm_string n, unsigned npins);

      virtual ~NetNode() override;

      virtual bool emit_node(struct target_t*) const;
      virtual void dump_node(std::ostream&, unsigned) const;

	// This is used to scan a modifiable netlist, one node at a time.
      virtual void functor_node(Design*, functor_t*);

    private:
      friend class Design;
      NetNode*node_next_, *node_prev_;
      Design*design_;
};

/*
 * A NetDelaySrc is an input-only device that calculates a path delay
 * based on the time that the inputs change. This class is used by the
 * NetNet class, and NetDelaySrc objects cannot exist outside of its
 * association with NetNet objects.
 */
/*
 * A NetTchk is the identity of one timing-check directive in an instance
 * scope (IEEE 1800-2017 37.38, 1800-2023 37.40). The checker itself is a
 * set of synthesized processes; this object names its terms and the
 * hidden variables those processes read the limits from, so VPI and SDF
 * annotation (32.4.2) can reach it. The referenced signals have their
 * expression reference counts raised so the netlist keeps them.
 */
struct NetTchk : public LineInfo {
      struct term_t {
	    NetNet*sig = nullptr;	// nullptr: no data term
	    bool has_bit = false;	// a constant bit select of sig
	    long bit = 0;		// its declared index
	    unsigned edge = 0;		// Annex K vpiEdge mask
	    NetNet*condit = nullptr;	// synthesized &&& condition, if any
	    std::string condition_text;
      };
      int type = 0;			// Annex K vpiTchkType
      term_t ref, data;
      std::vector<NetNet*> limit_vars;
      std::vector<double> limits;	// declared values, scope time units
	// With -gneg-tchk, the checker uses limit + shift (clamped at 0).
      std::vector<double> shifts;
      NetNet*notifier = nullptr;
};

/* One token of a path delay expression in reverse Polish order: 'c' a
   constant, 's' a specparam storage variable, or an operator '+', '-',
   '*', '/', or 'n' (negation). */
struct NetPathToken {
      char kind;
      double value;
      const NetNet*sig;
};

class NetDelaySrc  : public NetObj {

    public:
      explicit NetDelaySrc(NetScope*s, perm_string n, unsigned nsrc,
                           bool condit_src, bool conditional, bool parallel,
                           const std::string& condition_text);
      ~NetDelaySrc() override;

	// These functions set the delays from the values in the
	// source. These set_delays functions implement the various
	// rules wrt collections of transitions.

	// One transition specified.
      void set_delays(uint64_t del);
	// Two transitions: rise and fall
      void set_delays(uint64_t rise, uint64_t fall);
	// Three transitions
      void set_delays(uint64_t rise, uint64_t fall, uint64_t tz);
      void set_delays(uint64_t t01, uint64_t t10, uint64_t t0z,
		      uint64_t tz1, uint64_t t1z, uint64_t tz0);
      void set_delays(uint64_t t01, uint64_t t10, uint64_t t0z,
		      uint64_t tz1, uint64_t t1z, uint64_t tz0,
		      uint64_t t0x, uint64_t tx1, uint64_t t1x,
		      uint64_t tx0, uint64_t txz, uint64_t tzx);

      uint64_t get_delay(unsigned pe) const;

      void set_posedge();
      void set_negedge();
      bool is_posedge() const;
      bool is_negedge() const;

      unsigned src_count() const;
      Link&src_pin(unsigned);
      const Link&src_pin(unsigned) const;

      bool is_condit() const;
      bool has_condit() const;
      const std::string& condition_text() const;
      Link&condit_pin();
      const Link&condit_pin() const;

      bool is_parallel() const;

	// A destination bit/part select (30.4.2): the canonical bits
	// [dst_base, dst_base+dst_width) of the output. dst_width 0 means
	// the whole vector.
      void set_dst_part(unsigned base, unsigned wid)
      { dst_base_ = base; dst_width_ = wid; }
      unsigned dst_base() const { return dst_base_; }
      unsigned dst_width() const { return dst_width_; }
	// A source select: only the bits [base, base+wid) of source pin
	// idx trigger the path. A width of 0 means the whole vector.
      void set_src_part(unsigned idx, unsigned base, unsigned wid)
      { src_parts_.resize(src_count());
	src_parts_[idx] = std::make_pair(base, wid); }
      unsigned src_base(unsigned idx) const
      { return idx < src_parts_.size() ? src_parts_[idx].first : 0; }
      unsigned src_width(unsigned idx) const
      { return idx < src_parts_.size() ? src_parts_[idx].second : 0; }
	// PATHPULSE$ limits (30.7.1) for the path from source pin idx.
      void set_pulse_limits(unsigned idx, uint64_t reject, uint64_t error)
      { pulse_limits_.resize(src_count());
	pulse_limits_[idx].set = true;
	pulse_limits_[idx].reject = reject;
	pulse_limits_[idx].error = error; }
      bool pulse_limits(unsigned idx, uint64_t&reject, uint64_t&error) const
      { if (idx >= pulse_limits_.size() || !pulse_limits_[idx].set)
		  return false;
	reject = pulse_limits_[idx].reject;
	error = pulse_limits_[idx].error;
	return true; }
	// The delay expressions that use annotatable specparams, one per
	// declared delay, so SDF LABEL can re-evaluate them (IEEE 1800
	// 32.4.3). Empty when the delays are plain constants.
      std::vector<std::vector<NetPathToken>> delay_exprs;

      void dump(std::ostream&, unsigned ind) const;

    private:
      unsigned dst_base_ = 0;
      unsigned dst_width_ = 0;
      std::vector<std::pair<unsigned,unsigned> > src_parts_;
      struct pulse_limit_t { bool set = false; uint64_t reject = 0, error = 0; };
      std::vector<pulse_limit_t> pulse_limits_;
      uint64_t transition_delays_[12];
      bool condit_flag_;
      bool conditional_;
      std::string condition_text_;
      bool parallel_;
      bool posedge_;
      bool negedge_;

    private: // Not implemented
      NetDelaySrc(const NetDelaySrc&);
      NetDelaySrc& operator= (const NetDelaySrc&);
};

/*
 * NetNet is a special kind of NetObj that doesn't really do anything,
 * but carries the properties of the wire/reg/trireg, including its
 * name. Scalars and vectors are all the same thing here, a NetNet
 * with a single pin. The difference between a scalar and vector is
 * the width of the atomic vector datum it carries.
 *
 * NetNet objects can also appear as side effects of synthesis or
 * other abstractions.
 *
 * Note that INTEGER types are an alias for a ``reg signed [31:0]''.
 *
 * NetNet objects have a name and exist within a scope, so the
 * constructor takes a pointer to the containing scope. The object
 * automatically adds itself to the scope.
 *
 * NetNet objects are located by searching NetScope objects.
 *
 * The pins of a NetNet object are usually PASSIVE: they do not drive
 * anything and they are not a data sink, per se. The pins follow the
 * values on the nexus. The exceptions are reg, trireg, tri0, tri1,
 * supply0, and supply1 objects, whose pins are classed as OUTPUT.
 */

class PortType
{
public:
	enum Enum ENUM_UNSIGNED_INT { NOT_A_PORT, PIMPLICIT, PINPUT, POUTPUT, PINOUT, PREF };

    /*
     * Merge Port types (used to construct a sane combined port-type
     * for module ports with complex defining expressions).
     *
     */
    static Enum merged( Enum lhs, Enum rhs );
};

extern std::ostream& operator << (std::ostream&, PortType::Enum);

  /*
   * Information on actual ports (rather than port-connected signals) of
   * module.
   * N.b. must be POD as passed through a "C" interface in the t-dll-api.
   */
struct PortInfo
{
    enum ModulePortVpiType {
          VPI_PORT = 44,
          VPI_INTERFACE_PORT = 1,
          VPI_MODPORT_PORT = 2
    };

    PortType::Enum  type;
    unsigned long   width;
    perm_string     name;
    ivl_net_logic_t buffer;
    ModulePortVpiType vpi_type;
};

/*
 * Elaboration-time description of a user-defined nettype. The parse-tree
 * declaration is used while elaborating; the declaration name, alias name,
 * and resolver-presence flag are copied here for target callbacks after the
 * parse tree is released. NetScope owns these objects and NetNet only keeps
 * non-owning pointers to them.
 */
class NetNetType {
    public:
      enum state_t { NOT_ELABORATED, ELABORATING, VALID, INVALID };

      explicit NetNetType(const nettype_t*decl, NetScope*scope);

      const nettype_t* pform_type() const { return pform_type_; }
      NetScope* declaration_scope() const { return declaration_scope_; }
      ivl_type_t data_type() const { return data_type_; }
      const NetNetType* canonical_type() const { return canonical_type_; }
      const NetFuncDef* resolution_function() const;
      bool has_resolution_function() const;
      bool valid() const { return state_ == VALID; }
      perm_string name() const { return name_; }
      perm_string alias_name() const { return alias_name_; }
      bool has_declared_resolution_function() const
        { return has_declared_resolution_function_; }

    private:
      friend class NetScope;

      const nettype_t*pform_type_;
      NetScope*declaration_scope_;
      perm_string name_;
      perm_string alias_name_;
      bool has_declared_resolution_function_;
      ivl_type_t data_type_ = 0;
      NetNetType*canonical_type_ = 0;
      NetFuncDef*resolution_function_ = 0;
      state_t state_ = NOT_ELABORATED;
      bool resolver_checked_ = false;
};

/*
 * A generic interconnect may span several hierarchy edges before any edge
 * supplies a concrete net type.  All declarations in that connected generic
 * component share this object.  NetNet holds it through shared_ptr; the raw
 * member list is only an elaboration-time union/update index and owns nothing.
 */
struct NetInterconnectLeafType {
      ivl_type_t type = 0;
      std::vector<perm_string> typedef_aliases;
};

class NetInterconnectType {
    public:
      typedef std::pair<unsigned long,unsigned long> leaf_key_t;
      bool resolved() const { return resolved_type_ != 0; }
      bool invalid() const { return invalid_; }
      ivl_type_t resolved_type() const { return resolved_type_; }
      const NetNetType* user_nettype() const { return user_nettype_; }

    private:
      friend class NetNet;
      std::vector<NetNet*>members_;
      ivl_type_t resolved_type_ = 0;
      const NetNetType*user_nettype_ = 0;
      NetNet*source_ = 0;
      NetNet*declared_shape_source_ = 0;
      std::vector<perm_string> typedef_aliases_;
      std::map<leaf_key_t,NetInterconnectLeafType> leaf_types_;
      unsigned source_wire_type_ = 0;
      bool selected_element_type_ = false;
      bool invalid_ = false;
};


class NetNet  : public NetObj, public PortType {

    public:
      enum Type ENUM_UNSIGNED_INT { NONE, IMPLICIT, IMPLICIT_REG, WIRE, TRI, TRI1,
		  SUPPLY0, SUPPLY1, WAND, TRIAND, TRI0, WOR, TRIOR, REG,
		  UNRESOLVED_WIRE, TRIREG };

      typedef PortType::Enum PortType;

    public:
	// This form is the more generic form of the constructor. For
	// now, the unpacked type is not buried into an ivl_type_s object.
      explicit NetNet(NetScope*s, perm_string n, Type t,
		      const netranges_t &unpacked,
		      ivl_type_t type);

      explicit NetNet(NetScope*s, perm_string n, Type t, ivl_type_t type);

      virtual ~NetNet() override;

      Type type() const;
      void type(Type t);

        // This method returns true if we have changed the net type from being
        // a variable to being an unresolved wire. This happens in SystemVerilog
        // when we find a continuous assignment to a variable.
      bool coerced_to_uwire() const { return coerced_to_uwire_; }

      PortType port_type() const;
      void port_type(PortType t);

      unsigned lexical_pos() const { return lexical_pos_; }
      void lexical_pos(unsigned lp) { lexical_pos_ = lp; }

      // If this net net is a port (i.e. a *sub*port net of a module port)
      // its port index is number of the module it connects through
      int get_module_port_index() const;                // -1 Not connected to port...
      void set_module_port_index(unsigned idx);

      ivl_variable_type_t data_type() const;

	/* If a NetNet is signed, then its value is to be treated as
	   signed. Otherwise, it is unsigned. */
      bool get_signed() const;

      void set_const(bool is_const) { is_const_ = is_const; }
      bool get_const() const { return is_const_; }
      void set_ref_static(bool value) { is_ref_static_ = value; }
      bool get_ref_static() const { return is_ref_static_; }
      bool is_event_formal() const { return is_event_formal_; }
      void set_event_formal(bool value) { is_event_formal_ = value; }
	/* The typedef aliases this variable was declared with, outermost
	   first (`typedef a b; b v;` gives b), for VPI (37.25 detail 1). */
      void set_typedef_aliases(const std::vector<perm_string>&names)
      { typedef_aliases_ = names; }
      const std::vector<perm_string>& typedef_aliases() const
      { return typedef_aliases_; }
      void set_virtual_interface(bool value) { is_virtual_interface_ = value; }
      bool is_virtual_interface() const { return is_virtual_interface_; }

      bool get_scalar() const;

      inline const ivl_type_s* net_type(void) const { return net_type_; }
      void set_net_type(ivl_type_t type);
	/* Resolved fixed-array declaration type, retained separately from the
	 * flattened storage type for VPI typespec metadata. */
      ivl_type_t declared_array_type() const { return declared_array_type_; }
      void set_declared_array_type(ivl_type_t type)
      { declared_array_type_ = type; }

      /* Interface ports are represented as class-typed handle variables for
       * simulation.  Elaboration nevertheless knows the concrete interface
       * instance (or an enclosing interface port) to which every handle word
       * is bound.  Preserve that static binding separately so synthesis can
       * resolve port.member to the real member NetNet without changing the
       * virtual-interface runtime model. */
      void bind_interface_scope(unsigned word, NetScope*scope);
      void bind_interface_signal(unsigned word, NetNet*signal,
                                 unsigned signal_word);
      NetScope* resolve_interface_scope(unsigned word) const;
      void bind_interface_member(unsigned word, size_t property_idx,
                                 NetNet*member);
      NetNet* resolve_interface_member(unsigned word,
                                       size_t property_idx,
                                       const NetNet**unbound_root = 0,
                                       unsigned*unbound_word = 0) const;
      void bind_builtin_net_struct_member(size_t member_idx, NetNet*member);
      NetNet* resolve_builtin_net_struct_member(size_t member_idx) const;

      /* User-defined nettype identity is distinct from the lowered data type.
       * Keep both the spelling selected at the declaration and its canonical
       * alias target so diagnostics and interconnect propagation do not infer
       * identity merely from structurally equivalent data types. */
      void set_user_nettype(const NetNetType*declared);
      const NetNetType* declared_user_nettype() const
        { return declared_user_nettype_; }
      const NetNetType* user_nettype() const { return user_nettype_; }

      enum interconnect_bind_result_t {
        INTERCONNECT_BIND_OK,
        INTERCONNECT_BIND_TYPE_CONFLICT,
        INTERCONNECT_BIND_SHAPE_CONFLICT
      };
      void mark_interconnect(const netranges_t&packed_dims);
      bool is_interconnect() const { return interconnect_type_.get() != 0; }
      bool interconnect_declared_shape() const
        { return interconnect_declared_shape_; }
      unsigned interconnect_packed_rank() const
        { return interconnect_packed_rank_; }
      const netrange_t& interconnect_packed_dim(unsigned index) const;
      bool interconnect_type_resolved() const;
      bool interconnect_type_invalid() const;
      const NetInterconnectType* interconnect_component() const
        { return interconnect_type_.get(); }
      interconnect_bind_result_t bind_interconnect_type(NetNet*source,
                                                        bool selected_element);
      interconnect_bind_result_t merge_interconnect_type(NetNet*other);
      void add_interconnect_leaf_type(unsigned long word, unsigned long bit,
				      ivl_type_t type,
				      const std::vector<perm_string>&typedef_aliases);
      unsigned interconnect_leaf_type_count() const;
      bool interconnect_leaf_type_at(unsigned idx, unsigned long&word,
				     unsigned long&bit, ivl_type_t&type,
				     const std::vector<perm_string>*&typedef_aliases) const;
      void invalidate_interconnect_type();
      void begin_interconnect_port_use();
      void end_interconnect_port_use();
      bool interconnect_value_referenced() const
        { return interconnect_value_referenced_; }
      void note_interconnect_reference_diagnostic()
        {
          interconnect_value_referenced_ = true;
          interconnect_reference_diagnosed_ = true;
        }
      bool interconnect_reference_diagnosed() const
        { return interconnect_reference_diagnosed_; }
      const netenum_t*enumeration(void) const;
      const netstruct_t*struct_type(void) const;
      const netdarray_t*darray_type(void) const;
      const netqueue_t*queue_type(void) const;
      const netclass_t*class_type(void) const;
      const netarray_t*array_type(void) const;

	/* Attach a discipline to the net. */
      ivl_discipline_t get_discipline() const;
      void set_discipline(ivl_discipline_t dis);

	/* This method returns a reference to the packed dimensions
	   for the vector. These are arranged as a list where the
	   first range in the list (front) is the left-most range in
	   the Verilog declaration. These packed dims are compressed
	   to represent the dimensions of all the subtypes. */
      const netranges_t& packed_dims() const { return slice_dims_; }

      const netranges_t& unpacked_dims() const;

	/* The target graph is materialized synchronously while this net is
	   alive. Cache the opaque target signal directly to avoid a second
	   pointer-keyed map with one allocation per signal. */
      ivl_signal_t target_signal() const { return target_signal_; }
      void target_signal(ivl_signal_t signal) const { target_signal_ = signal; }

	/* The vector_width returns the bit width of the packed array,
	   vector or scalar that is this NetNet object.  */
      inline unsigned long vector_width() const { return slice_width(0); }

	/* Given a prefix of indices, figure out how wide the
	   resulting slice would be. This is a generalization of the
	   vector_width(), where the depth would be 0. */
      unsigned long slice_width(size_t depth) const;

	/* This method converts a signed index (the type that might be
	   found in the Verilog source) to canonical. It accounts
	   for variation in the definition of the
	   reg/wire/whatever. Note that a canonical index of a
	   multi-dimensioned packed array is a single dimension. For
	   example, "reg [4:1][3:0]..." has the canonical dimension
	   [15:0] and the sb_to_idx() method will convert [2][2] to
	   the canonical index [6]. */
      long sb_to_idx(const std::list<long>&prefix, long sb) const;

	/* This method converts a partial packed indices list and a
	   tail index, and generates a canonical slice offset and
	   width. */
      bool sb_to_slice(const std::list<long>&prefix, long sb, long&off, unsigned long&wid) const;

	/* This method checks that the signed index is valid for this
	   signal. If it is, the above sb_to_idx can be used to get
	   the pin# from the index. */
      bool sb_is_valid(const std::list<long>&prefix, long sb) const;

	/* This method returns 0 for scalars and vectors, and greater
	   for arrays. The value is the number of array
	   indices. (Currently only one array index is supported.) */
      unsigned unpacked_dimensions() const;

	/* This method returns 0 for scalars, but vectors and other
	   PACKED arrays have packed dimensions. */
      inline size_t packed_dimensions() const { return slice_dims_.size(); }

	// This is the number of array elements.
      unsigned unpacked_count() const;

      bool local_flag() const { return local_flag_; }
      void local_flag(bool f) { local_flag_ = f; }
	// True when an always_comb or always_latch process assigns this
	// variable; continuous assignments from it deliver settled values.
      bool comb_written() const { return comb_written_; }
      void comb_written(bool f) { comb_written_ = f; }
      ivl_lifetime_t lifetime_override() const
      {
            return static_cast<ivl_lifetime_t>(lifetime_override_);
      }
      void lifetime_override(ivl_lifetime_t val) { lifetime_override_ = val; }

	// NetESignal objects may reference this object. Keep a
	// reference count so that I keep track of them.
      void incr_eref();
      void decr_eref();
      unsigned peek_eref() const;

	// Assignment statements count their lrefs here. And by
	// assignment statements, we mean BEHAVIORAL assignments.
      void incr_lref();
      void decr_lref();
      unsigned peek_lref() const { return lref_count_; }

	// Track WHICH behavioural l-values target this signal, so a
	// continuous assign can ask whether its own bits collide with
	// any of them. Registration happens at NetAssign_ construction;
	// the ranges are read back at query time, since set_part() runs
	// after the constructor.
      void register_lref(class NetAssign_*obj);
      void unregister_lref(class NetAssign_*obj);

	// True if any behavioural l-value on this signal may cover a bit
	// in the canonical range [lsb..msb] of word widx. Conservative:
	// an l-value with no part select covers everything, and one with
	// a run-time base could land anywhere, so both answer true.
      bool test_part_procedurally_driven(unsigned msb, unsigned lsb,
					 int widx = 0) const;

      /* An assignment expression exports its side effect as NetEAssignExpr,
	 so its temporary NetAssign_ validation l-value is destroyed before
	 continuous-driver checks. Retain that whole-signal writer here. */
      void note_assignment_expression_write()
	{ assignment_expression_write_ = true; }

      /* A writable ref actual aliases this interface member in both modes.
	 Its validation l-value is temporary, but the write survives the call. */
      void note_unsafe_ref_actual_write()
	{ unsafe_ref_actual_write_ = true; }
      bool has_unsafe_ref_actual_write() const
	{ return unsafe_ref_actual_write_; }

      /* Opt-in compatibility check for one complete packed member: every
	 behavioral write must belong to an unreachable task of this instance. */
      bool only_unreachable_interface_task_drivers(
	    const std::set<const NetScope*>&reachable_tasks,
	    const std::set<const NetScope*>&tasks_with_processes) const;

	// Treating this node as a uwire, this function tests whether
	// any bits in the canonical part are already driven. This is
	// only useful for UNRESOLVED_WIRE objects. The msb and lsb
	// are the part select of the signal, and the widx is the word
	// index if this is an unpacked array.
      bool test_part_driven(unsigned msb, unsigned lsb, int widx =0) const;
      bool test_part_driven_range(unsigned msb, unsigned lsb,
				  long wfirst, unsigned long wcount) const;

	// True when this unresolved wire was a variable that became one
	// because continuous assignments drive it (6.5). Its undriven bits
	// still hold the variable's initial value, not z.
      void set_variable_uwire() { variable_uwire_ = true; }
      bool is_variable_uwire() const { return variable_uwire_; }

	/* True when this variable's declaration has an initializer. The
	   target uses this flag to keep the time-zero delivery of an
	   initialized variable in the initialization-event region, while an
	   uninitialized variable delivers in the Active region. */
      void decl_init(bool f) { decl_init_ = f; }
      bool decl_init() const { return decl_init_; }

	// Treating this node as a uwire, this function tests whether
	// any bits in the canonical part are already driven and sets
	// them if not. This is only useful for UNRESOLVED_WIRE objects.
	// The msb and lsb are the part select of the signal, and the
	// widx is the word index if this is an unpacked array.
      bool test_and_set_part_driver(unsigned msb, unsigned lsb, int widx =0);

      unsigned get_refs() const;

	/* Manage path delays */
      void add_delay_path(class NetDelaySrc*path);
      unsigned delay_paths(void) const;
      const class NetDelaySrc*delay_path(unsigned idx) const;

      /* A declaration delay is applied after this hidden net resolves all
       * of the declared net's drivers. Reads remain on the public NetNet;
       * structural l-values are redirected to the driver net. Port collapse
       * may make an outer net the dominating simulated net (1800-2023
       * 23.3.3.7), in which case a dominated inner signal points outward to
       * that net's public/driver pair. An outer signal must never point at a
       * module-local driver net. */
      void net_delay_driver(NetNet*net) { net_delay_driver_ = net; }
      NetNet* net_delay_driver() const { return net_delay_driver_; }
      void net_delay_public(NetNet*net) { net_delay_public_ = net; }
      NetNet* net_delay_public() const { return net_delay_public_; }
      void add_net_delay_boundary(class NetBUFZ*net);
      const std::vector<class NetBUFZ*>& net_delay_boundaries() const;
      std::vector<class NetBUFZ*>& mutable_net_delay_boundaries();
      void net_delay_declared_type(Type type)
	    { net_delay_declared_type_ = type; }
	/* IEEE 1800-2017/2023 37.16, Annex K.2: the built-in net kind as it
	   was declared, before the target collapses supply/tri kinds into a
	   resolver or storage category. NONE for synthetic signals. */
      void declared_net_kind(Type t) { declared_net_kind_ = t; }
      Type declared_net_kind() const { return declared_net_kind_; }
      Type net_delay_declared_type() const
	    { return net_delay_declared_type_ == NONE
		   ? type_ : net_delay_declared_type_; }
      void net_delay_pull(class NetLogic*net) { net_delay_pull_ = net; }
      class NetLogic* net_delay_pull() const { return net_delay_pull_; }
      void declared_charge_strength(ivl_drive_t strength)
      { declared_charge_strength_ = strength; }
      ivl_drive_t declared_charge_strength() const
      { return declared_charge_strength_; }

      struct decl_attribute_t : LineInfo {
	    perm_string name;
	    std::unique_ptr<NetExpr> value;
	    ivl_decl_attr_kind_t integral_kind = IVL_DECL_ATTR_VECTOR;
	    // 1 for a definition-site attribute, 0 for an instance-site one.
	    unsigned origin = 1;
      };
      void set_decl_attributes(std::vector<decl_attribute_t>&&attrs);
      const std::vector<decl_attribute_t>& decl_attributes() const;

	/* Delay-path and declaration-delay indexes are consumed by the signal
	 * callbacks. Release their storage after that second signal pass while
	 * retaining interface bindings needed by later procedural lowering. */
      void release_emitted_signal_aux();

      void dump_net(std::ostream&, unsigned) const;

    private:
      std::vector<perm_string> typedef_aliases_;
      void initialize_dir_();
      void calculate_slice_dims_from_net_type_();
      static void apply_interconnect_type_(
            const std::shared_ptr<NetInterconnectType>&group);

    private:
      Type   type_    : 5;
      PortType port_type_ : 3;
      bool coerced_to_uwire_: 1;
      bool local_flag_: 1;
      bool comb_written_: 1 = false;
      unsigned lifetime_override_ : 2;
      unsigned lexical_pos_;
      ivl_type_t net_type_;
      mutable ivl_signal_t target_signal_ = 0;
      const NetNetType*declared_user_nettype_ = 0;
      const NetNetType*user_nettype_ = 0;
      std::shared_ptr<NetInterconnectType>interconnect_type_;
      bool interconnect_declared_shape_ = false;
      unsigned interconnect_packed_rank_ = 0;
      unsigned interconnect_port_use_depth_ = 0;
      bool interconnect_value_referenced_ = false;
      bool interconnect_reference_diagnosed_ = false;
      netuarray_t *array_type_ = nullptr;
      ivl_type_t declared_array_type_ = nullptr;
      ivl_discipline_t discipline_;

        // Whether the net is variable declared with the const keyword.
      bool is_const_ = false;
      bool is_ref_static_ = false;
      bool is_event_formal_ = false;
      bool is_virtual_interface_ = false;

	/* Packed slice dimensions are retained for index conversion. Slice
	 * widths are inexpensive products of these dimensions and are derived
	 * on demand instead of duplicated in a heap-backed vector. */
      netranges_t slice_dims_;

      unsigned eref_count_;
      unsigned lref_count_;

	// When the signal is an unresolved wire, we need more detail
	// which bits are assigned. This mask is true for each bit
	// that is known to be driven.
      std::vector<bool> lref_mask_;
      bool variable_uwire_ = false;
      bool decl_init_ = false;

	// The behavioural l-values that target this signal. lref_count_
	// only says HOW MANY there are; these say WHICH BITS, which is
	// what a continuous assign needs in order to tell a genuine
	// conflict from two drivers on disjoint elements. They are
	// consulted lazily, at query time, because an l-value's part
	// select is not known when it is constructed.
      std::vector<class NetAssign_*> lref_objs_;
      bool assignment_expression_write_ = false;
      bool unsafe_ref_actual_write_ = false;

      NetNet*net_delay_driver_ = 0;
      NetNet*net_delay_public_ = 0;
      Type net_delay_declared_type_ = NONE;
      Type declared_net_kind_ = NONE;
      ivl_drive_t declared_charge_strength_ = IVL_DR_HiZ;
      class NetLogic*net_delay_pull_ = 0;
      int       port_index_ = -1;

      struct interface_binding_t {
            NetScope*scope = 0;
            NetNet*signal = 0;
            unsigned signal_word = 0;
      };

	/* Most nets need none of these containers. Keep their common record to
	 * one pointer, and retain interface metadata through task/function and
	 * process conversion because property lowering resolves it lazily. */
      struct target_emit_aux_t {
            std::vector<class NetDelaySrc*> delay_paths;
            std::vector<class NetBUFZ*> net_delay_boundaries;
	    std::vector<decl_attribute_t> decl_attributes;
            netranges_t interconnect_packed_dims;
            std::vector<interface_binding_t> interface_bindings;
            std::map<std::pair<unsigned,size_t>,NetNet*>
                  interface_synthesis_members;
            std::map<size_t,NetNet*> builtin_net_struct_members;
      };
      target_emit_aux_t*target_emit_aux_ = 0;
      target_emit_aux_t*ensure_target_emit_aux_();
};

/* Build the typed VPI payload of one declaration attribute. The value is
   already evaluated in the concrete scope. Used by signal declarations
   and by module definition attributes. */
extern NetNet::decl_attribute_t evaluate_typed_decl_attribute(
      const named<PExpr*>&spec, class Design*des, class NetScope*scope,
      std::unique_ptr<NetExpr>&value);


/*
 * This object type is used for holding local variable values when
 * evaluating constant user functions.
 */
struct LocalVar {
      int nwords;  // zero for a simple variable, -1 for reference
      union {
	    NetExpr*  value;  // a simple variable
	    NetExpr** array;  // an array variable
	    LocalVar* ref;    // A reference to a previous scope
      };
};

class NetBaseDef {
    public:
      NetBaseDef(NetScope*n, const std::vector<NetNet*>&po,
		 const std::vector<NetExpr*>&pd);
      virtual ~NetBaseDef();

      const NetScope*scope() const;
      NetScope*scope();

      unsigned port_count() const;
      NetNet*port(unsigned idx) const;
      NetExpr*port_defe(unsigned idx) const;

	/* A function signature may need to be published before its default
	 * expressions are elaborated: a default is allowed to call the same
	 * function recursively. Replace the provisional null defaults once that
	 * declaration-context elaboration completes. */
      void replace_port_defaults(const std::vector<NetExpr*>&pd);

	/* Default argument expressions are only consulted during elaboration.
	 * Release their owned trees before target materialization. */
      void release_port_defaults();

      void set_proc(NetProc*p);

	// Replace an already-set body. Qualified class-method block events
	// (IEEE 1800-2017/2023 19.3) bind their sample calls after the body
	// has been elaborated; the new tree owns the old body.
      void replace_proc(NetProc*p);

	// Target emission has copied the complete procedural definition. Release
	// the elaborated body while keeping the signature and scope metadata.
      void release_proc();

	//const string& name() const;
      const NetProc*proc() const;

      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const;

    private:
      NetScope*scope_;
      std::vector<NetNet*>ports_;
      std::vector<NetExpr*>pdefaults_;

    protected:
      NetProc*proc_;
};

/*
 * Some definitions (and methods to manipulate them) are common to a
 * couple of types. Keep them here.
 */
class Definitions {

    public:
      Definitions();
      ~Definitions();

	// Add the enumeration to the set of enumerations in this
	// scope. Include a key that the elaboration can use to look
	// up this enumeration based on the pform type.
      void add_enumeration_set(const enum_type_t*key, netenum_t*enum_set);

      bool add_enumeration_name(const netenum_t*enum_set, perm_string enum_name);

	// Look up the enumeration set that was added with the given
	// key. This is used by enum_type_t::elaborate_type to locate
	// a previously elaborated enumeration.
      netenum_t* enumeration_for_key(const enum_type_t*key) const;
      size_t enumeration_count() const { return enum_sets_.size(); }

	// Look up an enumeration literal in this scope. If the
	// literal is present, return the expression that defines its
	// value.
      const NetExpr* enumeration_expr(perm_string key);

	// Definitions scopes can also hold classes, by name.
      void add_class(netclass_t*class_type);

    protected:
      virtual void class_definitions_changed_();

    protected:
	// Enumerations. The enum_sets_ map looks up enumerations by
	// their pform type, while enum_sets_order_ preserves the order
	// in which they were added. The enum_names_ map looks up enum
	// names and their values.
      std::map<const enum_type_t*,netenum_t*> enum_sets_;
      std::vector<netenum_t*> enum_sets_order_;
      std::map<perm_string,NetEConstEnum*> enum_names_;

	// This is a map of all the classes (by name) in this scope.
      std::map<perm_string,netclass_t*> classes_;

};

/*
 * This object type is used to contain a logical scope within a
 * design. The scope doesn't represent any executable hardware, but is
 * just a handle that netlist processors can use to grab at the design.
 */
/* A source-level net alias operand for VPI (IEEE 1800-2017 37.74 / 2023
   37.76): the elaborated value expression and its declared constant selects. */
struct net_alias_operand_t {
      NetNet*net = nullptr;
      std::unique_ptr<NetExpr> value;
      std::vector<net_alias_operand_t> children;
      std::vector<ivl_alias_select_t> selects;
      std::string unpacked_parent;
      bool is_pattern = false;
};

class NetScope : public Definitions, public Attrib {

    public:
      enum TYPE { MODULE, CLASS, TASK, FUNC, BEGIN_END, FORK_JOIN, GENBLOCK, PACKAGE };

	/* Create a new scope associated with a given compilation unit,
	   and attach it to the given parent. If no compilation unit is
	   specified, the parent's compilation unit is used. The name
	   is expected to have been permallocated. */
      NetScope(NetScope*up, const hname_t&name, TYPE t, NetScope*in_unit=0,
	       bool nest=false, bool program=false, bool interface=false,
               bool compilation_unit=false);
      ~NetScope() override;

	/* Rename the scope using the name generated by inserting as
	   many pad characters as required between prefix and suffix
	   to make the name unique in the parent scope. Return false
	   if a unique name couldn't be generated. */
      bool auto_name(const char* prefix, char pad, const char* suffix);

      void add_imports(const std::map<perm_string,PPackage*>*imports);
	/* Concurrent property declarations belong to the scope for VPI
	   (vpiPropertyDecl; IEEE 1800-2017 37.49, 1800-2023 37.51). */
      void add_property_decls(
	    const std::vector<perm_string>*names,
	    const std::vector<std::vector<perm_string> >*formals = nullptr,
	    const std::vector<std::vector<sva_property_formal_type_t> >*types = nullptr);
      void set_property_decl_formal_types(unsigned idx,
					  const std::vector<int>&kinds,
					  const std::vector<ivl_type_t>&types)
      {
    if (idx >= property_decl_formals_.size()) return;
    property_decl_formal_kinds_[idx] = kinds;
    property_decl_formal_types_[idx] = types;
      }
      void set_property_decl_formal_defaults(unsigned idx,
					     const std::vector<PExpr*>&defaults)
      {
    if (idx >= property_decl_formals_.size()) return;
    property_decl_formal_defaults_[idx] = defaults;
    property_decl_formal_default_nets_[idx].assign(defaults.size(), 0);
      }
      NetExpr* take_property_decl_formal_default_net(unsigned idx,
						     unsigned formal_idx)
      {
    if (idx >= property_decl_formal_default_nets_.size()
	|| formal_idx >= property_decl_formal_default_nets_[idx].size())
	  return 0;
    NetExpr*tmp = property_decl_formal_default_nets_[idx][formal_idx];
    property_decl_formal_default_nets_[idx][formal_idx] = 0;
    return tmp;
      }
      int property_decl_formal_kind(unsigned idx,
				    unsigned formal_idx) const
      { return idx < property_decl_formal_kinds_.size()
		  && formal_idx < property_decl_formal_kinds_[idx].size()
		  ? property_decl_formal_kinds_[idx][formal_idx] : 0; }
      ivl_type_t property_decl_formal_type(unsigned idx,
					   unsigned formal_idx) const
      { return idx < property_decl_formal_types_.size()
		  && formal_idx < property_decl_formal_types_[idx].size()
		  ? property_decl_formal_types_[idx][formal_idx] : 0; }
      unsigned property_decl_count() const
	{ return property_decl_direct_count_; }
      unsigned property_decl_total_count() const
	{ return property_decls_.size(); }
      const char*property_decl_name(unsigned idx) const
	{ return idx < property_decls_.size() ? property_decls_[idx].str() : 0; }
            void set_property_decl_formal_event_terms(unsigned idx,
						unsigned formal_idx,
						const std::vector<clocking_event_term_t>&terms)
      {
    if (idx >= property_decl_formal_event_terms_.size()
	|| formal_idx >= property_decl_formal_event_terms_[idx].size()) return;
    property_decl_formal_event_terms_[idx][formal_idx] = terms;
      }
      unsigned property_decl_formal_event_term_count(unsigned idx,
						     unsigned formal_idx) const
      { return idx < property_decl_formal_event_terms_.size()
		  && formal_idx < property_decl_formal_event_terms_[idx].size()
		  ? property_decl_formal_event_terms_[idx][formal_idx].size() : 0; }
      const clocking_event_term_t*property_decl_formal_event_term(
							 unsigned idx,
							 unsigned formal_idx,
							 unsigned term_idx) const
      { return idx < property_decl_formal_event_terms_.size()
		  && formal_idx < property_decl_formal_event_terms_[idx].size()
		  && term_idx < property_decl_formal_event_terms_[idx][formal_idx].size()
		  ? &property_decl_formal_event_terms_[idx][formal_idx][term_idx] : 0; }
      unsigned property_decl_formal_count(unsigned idx) const
      { return idx < property_decl_formals_.size()
		  ? property_decl_formals_[idx].size() : 0; }
      const char*property_decl_formal_name(unsigned idx,
						 unsigned formal_idx) const
	{ return idx < property_decl_formals_.size()
			&& formal_idx < property_decl_formals_[idx].size()
		  ? property_decl_formals_[idx][formal_idx].str() : 0; }
      int property_decl_formal_direction(unsigned idx,
						 unsigned formal_idx) const
	{ return idx < property_decl_formals_.size()
			&& formal_idx < property_decl_formals_[idx].size() ? 1 : 0; }
	/* Clocking block declarations belong to the scope for VPI
	   (vpiClockingBlock; IEEE 1800-2017 37.46, 2023 37.48). An unnamed
	   declaration has no public name but is still counted and iterable. */
      void add_clocking_decls(
	    const std::vector<clocking_decl_t>*decls);
      unsigned clocking_decl_count() const
	{ return clocking_decls_.size(); }
      const char*clocking_decl_name(unsigned idx) const
	{ return idx < clocking_decls_.size() && clocking_decls_[idx].named
		? clocking_decls_[idx].name.str() : 0; }
      bool clocking_decl_named(unsigned idx) const
	{ return idx < clocking_decls_.size() && clocking_decls_[idx].named; }
      int clocking_decl_input_edge(unsigned idx) const
	{ return idx < clocking_decls_.size()
		  ? clocking_decls_[idx].input_edge : 0; }
      int clocking_decl_output_edge(unsigned idx) const
	{ return idx < clocking_decls_.size()
		  ? clocking_decls_[idx].output_edge : 0; }
      unsigned clocking_decl_property_count(unsigned cb_idx) const
	{ return cb_idx < clocking_decls_.size()
		  ? clocking_decls_[cb_idx].property_decls.size() : 0; }
      const char*clocking_decl_property_name(unsigned cb_idx,
						    unsigned prop_idx) const
	{ return cb_idx < clocking_decls_.size()
			&& prop_idx < clocking_decls_[cb_idx].property_decls.size()
		  ? clocking_decls_[cb_idx].property_decls[prop_idx].str() : 0; }
      unsigned clocking_decl_property_decl_index(unsigned cb_idx,
							 unsigned prop_idx) const
	{ return cb_idx < clocking_property_decl_indices_.size()
			&& prop_idx < clocking_property_decl_indices_[cb_idx].size()
		  ? clocking_property_decl_indices_[cb_idx][prop_idx] : 0; }
      int property_decl_clocking_owner(unsigned idx) const
	{ return idx < property_decl_clocking_owner_.size()
		  ? property_decl_clocking_owner_[idx] : -1; }
      unsigned clocking_decl_sequence_count(unsigned cb_idx) const
	{ return cb_idx < clocking_decls_.size()
		  ? clocking_decls_[cb_idx].sequence_decls.size() : 0; }
      const char*clocking_decl_sequence_name(unsigned cb_idx,
						     unsigned seq_idx) const
	{ return cb_idx < clocking_decls_.size()
			&& seq_idx < clocking_decls_[cb_idx].sequence_decls.size()
		  ? clocking_decls_[cb_idx].sequence_decls[seq_idx].str() : 0; }
      unsigned clocking_decl_io_count(unsigned cb_idx) const
	{ return cb_idx < clocking_decls_.size()
		  ? clocking_decls_[cb_idx].io_decls.size() : 0; }
      const clocking_io_decl_t*clocking_decl_io(unsigned cb_idx,
						unsigned io_idx) const
	{ return cb_idx < clocking_decls_.size()
			&& io_idx < clocking_decls_[cb_idx].io_decls.size()
			  ? &clocking_decls_[cb_idx].io_decls[io_idx] : 0; }
      NetExpr*clocking_decl_io_expr_node(unsigned cb_idx,
					 unsigned io_idx) const
	{ return cb_idx < clocking_decls_.size()
			&& io_idx < clocking_decls_[cb_idx].io_decls.size()
			  ? clocking_decls_[cb_idx].io_decls[io_idx].alias_net : 0; }
      const char*clocking_decl_key(unsigned cb_idx) const
	{ return cb_idx < clocking_decls_.size()
		  ? clocking_decls_[cb_idx].name.str() : 0; }
      const std::vector<PEEvent*>*clocking_decl_event_pform_terms(
			unsigned cb_idx) const
	{ return cb_idx < clocking_decls_.size()
		  ? &clocking_decls_[cb_idx].event_terms : 0; }
      void set_clocking_event_terms(unsigned cb_idx,
				    std::vector<clocking_event_term_t>*terms);
      unsigned clocking_event_term_count(unsigned cb_idx) const
	{ return cb_idx < clocking_event_terms_.size()
		  ? clocking_event_terms_[cb_idx].size() : 0; }
      const clocking_event_term_t*clocking_event_term(unsigned cb_idx,
						      unsigned term_idx) const
	{ return cb_idx < clocking_event_terms_.size()
			&& term_idx < clocking_event_terms_[cb_idx].size()
		  ? &clocking_event_terms_[cb_idx][term_idx] : 0; }
      NetScope*find_import(const Design*des, perm_string name);
      unsigned import_count() const { return used_imports_.size(); }
      const char* import_name(unsigned idx) const;
      const char* import_package(unsigned idx) const;

      void add_typedefs(const std::map<perm_string,typedef_t*>*typedefs);
      void elaborate_typedef_types(Design*des);
      const std::map<perm_string,typedef_t*>& local_typedefs() const
	{ return typedefs_; }
      const std::map<perm_string,ivl_type_t>& local_typedef_types() const
        { return typedef_types_; }

      void add_nettypes(Design*des,
                        const LexicalScope::nettype_map_t*nettypes);
      NetNetType* find_local_nettype(const nettype_t*type);
      const NetNetType* find_local_nettype(const nettype_t*type) const;
      NetNetType* elaborate_nettype(Design*des, const nettype_t*type);
      void elaborate_nettypes(Design*des);
      const std::map<perm_string,NetNetType*>& local_nettypes() const
        { return nettypes_by_name_; }

	/* Definition attributes of a module scope, evaluated once in the
	   concrete scope after defparams (37.81/37.83). */
      void set_def_attribute_source(const std::map<perm_string,named_pexpr_t>*src)
	    { def_attribute_source_ = src; }
      const std::map<perm_string,named_pexpr_t>* def_attribute_source() const
	    { return def_attribute_source_; }
      void set_def_attributes(std::vector<NetNet::decl_attribute_t>&&attrs)
	    { def_attributes_ = std::move(attrs); }
      const std::vector<NetNet::decl_attribute_t>& def_attributes() const
	    { return def_attributes_; }

	/* Instantiation-site attributes, evaluated once in the enclosing
	   scope after parameter and defparam resolution (37.81/37.83). */
      void set_inst_attributes(std::vector<NetNet::decl_attribute_t>&&attrs)
	    { inst_attributes_ = std::move(attrs); }
      const std::vector<NetNet::decl_attribute_t>& inst_attributes() const
	    { return inst_attributes_; }

        /* Search the scope hierarchy for the scope where 'type' was defined. */
      NetScope*find_typedef_scope(const Design*des, const typedef_t*type,
				 bool allow_name_fallback = true);
      typedef_t*find_typedef(const Design*des, perm_string name);

	/* Parameters exist within a scope, and these methods allow
	   one to manipulate the set. In these cases, the name is the
	   *simple* name of the parameter, the hierarchy is implicit in
	   the scope. */

      struct range_t;
      void set_parameter(perm_string name, bool is_annotatable,
			 const LexicalScope::param_expr_t &param,
			 NetScope::range_t *range_list);
      void set_parameter(perm_string name, NetExpr*val,
			 const LineInfo&file_line);

      const NetExpr*get_parameter(Design*des, const char* name,
				  ivl_type_t&ivl_type);
      const NetExpr*get_parameter(Design*des, perm_string name,
				  ivl_type_t&ivl_type);

	/* These are used by defparam elaboration to replace the
	   expression with a new expression, without affecting the
	   range or signed_flag. Return false if the name does not
	   exist. */
      void replace_parameter(Design *des, perm_string name, PExpr*val,
			     NetScope*scope, bool defparam = false);

	/* This is used to ensure the value of a parameter cannot be
	   changed at run-time. This is required if a specparam is used
	   in an expression that must be evaluated at compile-time.
	   Returns true if the named parameter is a specparam and has
	   not already been set to be unannotatable. */
      bool make_parameter_unannotatable(perm_string name);

	/* True if the named parameter is a specparam whose value remains
	   eligible for run-time annotation. This query does not change that
	   status. */
      bool parameter_is_specparam(perm_string name) const;

	/* These methods set or access events that live in this
	   scope. */

      void add_event(NetEvent*);

      void add_tchk(NetTchk*tchk) { tchks_.push_back(tchk); }

	/* The run-time value of an annotatable specparam (IEEE 1800
	   32.4.3), present when the design calls $sdf_annotate. */
      void specparam_storage(perm_string name, NetNet*net)
	    { specparam_storage_[name] = net; }
      NetNet* specparam_storage(perm_string name) const
	    { auto cur = specparam_storage_.find(name);
	      return cur == specparam_storage_.end() ? nullptr : cur->second; }
      const std::vector<NetTchk*>& tchks() const { return tchks_; }
      void rem_event(NetEvent*);
      NetEvent*find_event(perm_string name);

	/* These methods add or find a genvar that lives in this scope. */
      void add_genvar(perm_string name, LineInfo *li);
      LineInfo* find_genvar(perm_string name);

	/* These methods manage unelaborated signals. These are added to
	   the scope as placeholders during the scope elaboration phase,
	   to allow signal declarations to refer to other signals (e.g.
	   when using $bits in a range definition), regardless of the
	   order in which the signals are elaborated. */
      void add_signal_placeholder(PWire*);
      void rem_signal_placeholder(const PWire*);
      PWire* find_signal_placeholder(perm_string name);

	/* These methods manage signals. The add_ and rem_signal
	   methods are used by the NetNet objects to make themselves
	   available to the scope, and the find_signal method can be
	   used to locate signals within a scope. */

      void add_signal(NetNet*);
      void rem_signal(NetNet*);
      NetNet* find_signal(perm_string name);

	// Temporarily bind `name' to a differently-named signal, so
	// that find_signal (and thus symbol_search) resolves the name
	// to it.  Used for the iterator binding of array-method with
	// expressions (IEEE 1800-2017 7.12: "The scope for the
	// iterator_argument is the with expression").  Returns the
	// previously bound signal (or nil) for restore_signal_alias.
      NetNet* set_signal_alias(perm_string name, NetNet*net);
      void restore_signal_alias(perm_string name, NetNet*prev);

      // Alias statements in one scope may not connect the same nets more
      // than once. Keep the pairs seen while elaborating this scope.
      bool record_alias_pair(const NetNet*left, const NetNet*right);

      // I2 (Phase 62m): post-elab fix-up pass.  Iterates signals_map_
      // and replaces the net_type of NetNets that were emitted with a
      // logic-vector fallback (because their typeref'd class had not
      // yet been registered when PWire::elaborate_sig fired).  Called
      // after finalize_pending_specialized_class_elaboration so all
      // classes are visible.
      void repair_typed_class_signals(class Design*des);

	/* Name-resolution caches are phase-local. Release their map nodes after
	 * every elaboration/functor pass and before target materialization. */
      void release_elaboration_caches();

	/* Release source-only signal connectivity after the target has copied
	 * and finalized all structural nodes. Returns the number of Link records
	 * discarded. */
      size_t release_signal_connectivity();

    private:
	/* Definition attributes, evaluated after defparams (37.81/37.83). */
      const std::map<perm_string,named_pexpr_t>* def_attribute_source_ = nullptr;
      std::vector<NetNet::decl_attribute_t> def_attributes_;
      std::vector<NetNet::decl_attribute_t> inst_attributes_;

      std::vector<std::pair<const NetNet*, const NetNet*>> alias_pairs_;

    public:

      netclass_t* find_class(const Design*des, perm_string name);

	/* The unit(), parent(), and child() methods allow users of
	   NetScope objects to locate nearby scopes. */
      NetScope* unit() { return unit_; }
      NetScope* parent() { return up_; }
      NetScope* child(const hname_t&name);
      const std::map<hname_t,NetScope*>& children() const { return children_; }
      const NetScope* unit() const { return unit_; }
      const NetScope* parent() const { return up_; }
      const NetScope* child(const hname_t&name) const;

	/* A helper function to find the enclosing class scope. */
      const NetScope* get_class_scope() const;

	// Look for a child scope by name. This ignores the number
	// part of the child scope name, so there may be multiple
	// matches. Only return one. This function is only really
	// useful for some elaboration error checking.
      const NetScope* child_byname(perm_string name) const;

	// Nested modules have slightly different scope search rules.
      inline bool nested_module() const { return nested_module_; }
	// Program blocks and interfaces have elaboration constraints.
      inline bool program_block() const { return program_block_; }
      inline bool is_interface() const { return is_interface_; }
      inline bool is_unit() const { return is_unit_; }
	// M12-6: per-modport port lists — (port name, VPI direction
	// code: vpiInput/vpiOutput/vpiInout/vpiNoDirection) in
	// declaration order, parallel to modport_names_.
      typedef std::vector<std::pair<perm_string,int> > modport_port_list_t;
      void add_modport_ports(const modport_port_list_t&ports)
      { modport_ports_.push_back(ports); }
      const modport_port_list_t& modport_ports(size_t idx) const
      { static const modport_port_list_t empty;
	return idx < modport_ports_.size() ? modport_ports_[idx] : empty; }

	// M12: modport names declared by an interface, for VPI
	// introspection (directions stay pform-side).
      void add_modport_name(perm_string nm) { modport_names_.push_back(nm); }
	// Sequence declarations owned by this scope, in declaration order.
      void add_sequence_decl(perm_string nm,
			     const std::vector<perm_string>&formals =
				   std::vector<perm_string>())
      {
	    sequence_decls_.push_back(nm);
	    sequence_decl_formals_.push_back(formals);
	        sequence_decl_formal_types_.push_back(
		  std::vector<ivl_type_t>(formals.size(), 0));
    sequence_decl_formal_kinds_.push_back(
		  std::vector<int>(formals.size(), 0));
    sequence_decl_formal_local_inputs_.push_back(
		  std::vector<int>(formals.size(), 0));
    sequence_decl_formal_defaults_.push_back(
		  std::vector<PExpr*>(formals.size(), 0));
    sequence_decl_formal_default_nets_.push_back(
		  std::vector<NetExpr*>(formals.size(), 0));
    sequence_decl_formal_event_terms_.push_back(
		  std::vector<std::vector<clocking_event_term_t> >(formals.size()));
      }
      void set_sequence_decl_formal_event_terms(unsigned idx,
						unsigned formal_idx,
						const std::vector<clocking_event_term_t>&terms)
      {
    if (idx >= sequence_decl_formal_event_terms_.size()
	|| formal_idx >= sequence_decl_formal_event_terms_[idx].size()) return;
    sequence_decl_formal_event_terms_[idx][formal_idx] = terms;
      }
      unsigned sequence_decl_formal_event_term_count(unsigned idx,
						     unsigned formal_idx) const
      { return idx < sequence_decl_formal_event_terms_.size()
		  && formal_idx < sequence_decl_formal_event_terms_[idx].size()
		  ? sequence_decl_formal_event_terms_[idx][formal_idx].size() : 0; }
      const clocking_event_term_t*sequence_decl_formal_event_term(
							 unsigned idx,
							 unsigned formal_idx,
							 unsigned term_idx) const
      { return idx < sequence_decl_formal_event_terms_.size()
		  && formal_idx < sequence_decl_formal_event_terms_[idx].size()
		  && term_idx < sequence_decl_formal_event_terms_[idx][formal_idx].size()
		  ? &sequence_decl_formal_event_terms_[idx][formal_idx][term_idx] : 0; }
      void set_sequence_decl_formal_types(unsigned idx,
					  const std::vector<int>&kinds,
					  const std::vector<ivl_type_t>&types,
					  const std::vector<int>&local_inputs,
					  const std::vector<PExpr*>&defaults)
      {
    if (idx >= sequence_decl_formals_.size()) return;
    sequence_decl_formal_kinds_[idx] = kinds;
    sequence_decl_formal_types_[idx] = types;
    sequence_decl_formal_local_inputs_[idx] = local_inputs;
    sequence_decl_formal_defaults_[idx] = defaults;
      }
      NetExpr* take_sequence_decl_formal_default_net(unsigned idx,
						     unsigned formal_idx)
      {
    if (idx >= sequence_decl_formal_default_nets_.size()
	|| formal_idx >= sequence_decl_formal_default_nets_[idx].size())
	  return 0;
    NetExpr*tmp = sequence_decl_formal_default_nets_[idx][formal_idx];
    sequence_decl_formal_default_nets_[idx][formal_idx] = 0;
    return tmp;
      }
      unsigned sequence_decl_formal_local_input(unsigned idx,
						unsigned formal_idx) const
      { return idx < sequence_decl_formal_local_inputs_.size()
		  && formal_idx < sequence_decl_formal_local_inputs_[idx].size()
		  ? sequence_decl_formal_local_inputs_[idx][formal_idx] : 0; }
      ivl_type_t sequence_decl_formal_type(unsigned idx,
					   unsigned formal_idx) const
      { return idx < sequence_decl_formal_types_.size()
		  && formal_idx < sequence_decl_formal_types_[idx].size()
		  ? sequence_decl_formal_types_[idx][formal_idx] : 0; }
      int sequence_decl_formal_kind(unsigned idx,
				    unsigned formal_idx) const
      { return idx < sequence_decl_formal_kinds_.size()
		  && formal_idx < sequence_decl_formal_kinds_[idx].size()
		  ? sequence_decl_formal_kinds_[idx][formal_idx] : 0; }
      const std::vector<perm_string>& sequence_decls() const
      { return sequence_decls_; }
      unsigned sequence_decl_formal_count(unsigned idx) const
      { return idx < sequence_decl_formals_.size()
		  ? sequence_decl_formals_[idx].size() : 0; }
      const char*sequence_decl_formal_name(unsigned idx,
					   unsigned formal_idx) const
      { return idx < sequence_decl_formals_.size()
		  && formal_idx < sequence_decl_formals_[idx].size()
		  ? sequence_decl_formals_[idx][formal_idx].str() : 0; }
      const std::vector<perm_string>& modport_names() const
      { return modport_names_; }
	// M13: let declarations (IEEE 1800-2017 11.13) visible in this
	// scope, copied from the pform Module at scope elaboration.
	// find_let walks up lexically through the compilation-unit boundary.
      void add_let(perm_string nm, PLet*let) { lets_[nm] = let; }
      const std::map<perm_string,PLet*>& lets() const { return lets_; }
      PLet* find_let(const Design*des, perm_string nm,
		     unsigned lexical_pos, const NetScope**owner) const;
      inline TYPE type() const { return type_; }

      bool statement_coverage_unavailable = false;
      void print_type(std::ostream&) const;

	// This provides a link to the variable initialization process
	// for use when evaluating a constant function. Note this is
	// only used for static functions - the variable initialization
	// for automatic functions is included in the function definition.
      void set_var_init(const NetProc*proc) { var_init_ = proc; }
      const NetProc* var_init() const { return var_init_; }

      void set_task_def(NetTaskDef*);
      void set_func_def(NetFuncDef*);
      void set_class_def(netclass_t*);
      void set_module_name(perm_string);
      void set_module_definition(const Module*def);
      const Module* module_definition() const { return module_definition_; }
      perm_string module_definition_key() const { return module_definition_key_; }
      perm_string module_library() const { return module_library_; }
	/* Stable semantic owner for nominal types elaborated in detached,
	 * parameter-specialized declaration scopes. Ordinary hierarchy scopes
	 * leave this empty and use their parsed declaration identity. */
      void type_owner_identity(const std::string&key)
      { type_owner_identity_ = key; }
      const std::string& type_owner_identity() const
      { return type_owner_identity_; }
      void set_generate_definition(const PGenerate*def)
            { generate_definition_ = def; }
      const PGenerate* generate_definition() const
            { return generate_definition_; }
      void add_checker_temporal_formal(perm_string name)
      {
	    if (!checker_temporal_formals_)
		  checker_temporal_formals_.reset(new std::set<perm_string>);
	    checker_temporal_formals_->insert(name);
      }
      bool claim_checker_temporal_use(perm_string name)
      {
	    return checker_temporal_formals_ && checker_temporal_formals_->erase(name);
      }
      void add_checker_unbounded_formal(perm_string name)
      {
	    if (!checker_unbounded_formals_)
		  checker_unbounded_formals_.reset(new std::set<perm_string>);
	    checker_unbounded_formals_->insert(name);
      }
      bool claim_checker_unbounded_use(perm_string name)
      {
	    return checker_unbounded_formals_ && checker_unbounded_formals_->erase(name);
      }
      void add_checker_live_formal(perm_string name)
      {
	    checker_live_formals_.insert(name);
      }
      bool checker_live_formal(perm_string name) const
      {
	    for (const NetScope*scope = this; scope; scope = scope->parent())
	          if (scope->checker_live_formals_.count(name)) return true;
	    return false;
      }
	/* IEEE 1800-2023 17.5 checker input port binding recorded before
	   the checker body is elaborated. The actual expression keeps the
	   scope where it was written so variable identities can be matched
	   through event-formal forwarding. */
      struct checker_port_binding_t {
	    PExpr*actual;
	    NetScope*caller;
	    bool event;
	    bool input;
      };
      void set_checker_port_binding(perm_string name, PExpr*actual,
				    NetScope*caller, bool event, bool input)
      {
	    checker_port_bindings_[name] = checker_port_binding_t{
		  actual, caller, event, input};
      }
      const checker_port_binding_t*checker_port_binding(
	    perm_string name) const
      {
	    auto it = checker_port_bindings_.find(name);
	    return it == checker_port_bindings_.end() ? nullptr : &it->second;
      }
      bool has_checker_port_bindings() const
      { return !checker_port_bindings_.empty(); }
      void set_checker_ff_live_nets(const std::set<const NetNet*>&nets)
      {
	    checker_ff_live_nets_ = nets;
	    checker_ff_live_active_ = true;
      }
      void clear_checker_ff_live_nets()
      {
	    checker_ff_live_nets_.clear();
	    checker_ff_live_active_ = false;
      }
      bool checker_ff_live_active() const
      { return checker_ff_live_active_; }
      const std::set<const NetNet*>&checker_ff_live_nets() const
      { return checker_ff_live_nets_; }
      void add_checker_ff_history_net(const NetNet*net)
      {
	    if (net) checker_ff_history_nets_.insert(net);
      }
      const std::set<const NetNet*>&checker_ff_history_nets() const
      { return checker_ff_history_nets_; }
      void add_active_generate(const PGenerate*def)
            { active_generate_definitions_.insert(def); }
      bool has_active_generate(const PGenerate*def) const
            { return active_generate_definitions_.count(def) != 0; }
      const std::set<const PGenerate*>& active_generate_definitions() const
            { return active_generate_definitions_; }
      void is_bind_instance(bool flag) { is_bind_instance_ = flag; }
      bool is_bind_instance() const { return is_bind_instance_; }
      const PGModule* reserve_bind_instance_name(perm_string name,
                                                  const PGModule*gate);

      NetTaskDef* task_def();
      NetFuncDef* func_def();

	// This is used by the evaluate_function setup to collect
	// local variables from the scope.
      void evaluate_function_find_locals(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const;

      void set_line(perm_string file, perm_string def_file,
                    unsigned lineno, unsigned def_lineno);
      void set_line(perm_string file, unsigned lineno);
      void set_line(const LineInfo *info);
      perm_string get_file() const { return file_; };
      perm_string get_def_file() const { return def_file_; };
      unsigned get_lineno() const { return lineno_; };
      unsigned get_def_lineno() const { return def_lineno_; };

      std::string get_fileline() const;
      std::string get_def_fileline() const;

      bool in_func() const;

	/* Provide a link back to the pform to allow early elaboration of
           constant functions. */
      void set_func_pform(const PFunction*pfunc) { func_pform_ = pfunc; };
      const PFunction*func_pform() const { return func_pform_; };
      void set_task_pform(const PTask*ptask) { task_pform_ = ptask; };
      const PTask*task_pform() const { return task_pform_; };
      void set_class_pform(const PClass*pclass) { class_pform_ = pclass; };
      const PClass*class_pform() const { return class_pform_; };
	// M11-2: read-only view of the scope's signals, for passes
	// that scan variables (e.g. the standalone-covergroup
	// auto-sampler synthesis).
      const std::map<perm_string,NetNet*>& signals_map() const { return signals_map_; };

	/* True when the runtime gives this scope its own automatic call
	   frame: an automatic subroutine/block with its own frame, or a static
	   subroutine/block that holds explicitly automatic declarations. */
      bool owns_call_frame() const;

        /* Allow tracking of elaboration stages. The three stages are:
             1 - scope elaboration
             2 - signal elaboration
             3 - statement elaboration
           This is only used for functions, to support early elaboration.
        */
      void set_elab_stage(unsigned stage) { elab_stage_ = stage; };
      unsigned elab_stage() const { return elab_stage_; };

	/* Is this a function called in a constant expression. */
      void need_const_func(bool need_const) { need_const_func_ = need_const; };
      bool need_const_func() const { return need_const_func_; };

	/* Is this a constant function. */
      void is_const_func(bool is_const) { is_const_func_ = is_const; };
      bool is_const_func() const { return is_const_func_; };

	/* Is the task or function automatic. */
      void is_auto(bool is_auto__) { is_auto_ = is_auto__; };
      bool is_auto() const { return is_auto_; };

	/* Is this the scope of an unnamed generate block? Such a scope gets
	   an implicit genblk<n> name for external (VPI) use only; IEEE
	   1800-2017/2023 27.6 forbids source hierarchical names through it. */
      void set_unnamed_generate() { unnamed_generate_ = true; }
      bool unnamed_generate() const { return unnamed_generate_; }

	/* Does any disable statement (including the break, continue and
	   return flow controls lowered to disables) target this scope?
	   A target needs its own threads so the disable can find them. */
      void set_disable_target() { is_disable_target_ = true; }
      bool is_disable_target() const { return is_disable_target_; }

	/* Does this automatic scope own an activation frame? True for
	   automatic task/function scopes (frame per call) and for
	   automatic block scopes that cannot ride an enclosing frame:
	   blocks with a static parent scope, and fork scopes whose
	   join_any/join_none branches may outlive the fork statement.
	   False for begin/fork scopes collapsed into the enclosing
	   frame (the upstream single-task-frame model). Only
	   meaningful when is_auto() is true. */
      void auto_frame(bool auto_frame__) { auto_frame_ = auto_frame__; };
      bool auto_frame() const { return auto_frame_; };

	/* Is the module a cell (is in a `celldefine) */
      void is_cell(bool is_cell__) { is_cell_ = is_cell__; };
      bool is_cell() const { return is_cell_; };

	/* Is there a call to a system task in this scope. */
      void calls_sys_task(bool calls_stask__) { calls_stask_ = calls_stask__; };
      bool calls_sys_task() const { return calls_stask_; };

	/* True if this task/function scope was declared with the virtual
	   keyword in a class body, enabling dynamic dispatch. */
      void is_virtual_method(bool v) { is_virtual_method_ = v; };
      bool is_virtual_method() const { return is_virtual_method_; };

	/* Declared class methods (IEEE 1800-2017 8.2, 37.29). The list keeps
	   the source declaration, including prototypes that never get an
	   executable scope, and each name appears once. */
      struct class_method_t {
	    perm_string name;
	    bool is_task;
	    bool is_static;
      };
      void add_class_method(perm_string name, bool is_task, bool is_static);
      unsigned class_method_count() const { return class_methods_.size(); }
      const class_method_t&class_method(unsigned idx) const
      { return class_methods_[idx]; }

        /* Is this scope elaborating a final procedure? */
      void in_final(bool in_final__) { in_final_ = in_final__; };
      bool in_final() const { return in_final_; };
      bool is_randsequence_production() const
      { return attribute(perm_string::literal("_ivl_randsequence_production")).len() != 0; }

      const NetTaskDef* task_def() const;
      const NetFuncDef* func_def() const;
      const netclass_t* class_def() const;

	/* If the scope represents a module instance, the module_name
	   is the name of the module itself. */
      perm_string module_name() const;
	/* If the scope is a module then it may have ports that we need
	 * to keep track of. */

      void set_num_ports(unsigned int num_ports);
      void add_module_port_net(NetNet*port);
      unsigned module_port_nets() const;
      NetNet*module_port_net(unsigned idx) const;

      void add_module_port_info( unsigned idx,
                            perm_string name,  // May be "" for undeclared port
                            PortType::Enum type,
                            unsigned long width,
                            PortInfo::ModulePortVpiType vpi_type = PortInfo::VPI_PORT );

      PortInfo* get_module_port_info(unsigned idx);

      const std::vector<PortInfo> &module_port_info() const;

	/* Scopes have their own time units and time precision. The
	   unit and precision are given as power of 10, i.e., -3 is
	   units of milliseconds.

	   If a NetScope is created with a parent scope, the new scope
	   will initially inherit the unit and precision of the
	   parent scope. */

      void time_unit(int);
      void time_precision(int);
      void time_from_timescale(bool);

      int time_unit() const;
      int time_precision() const;
      bool time_from_timescale() const;

	/* The fullname of the scope is the hierarchical name
	   component (which includes the name and array index) whereas
	   the basename is just my name. */
      perm_string basename() const;
      const hname_t& fullname() const { return name_; }

      void run_defparams(class Design*);
      void run_defparams_later(class Design*);

      void evaluate_parameters(class Design*);

	// Look for defparams that never matched, and print warnings.
      void residual_defparams(class Design*);

      bool symbol_exists(perm_string sym);

	/* This method generates a non-hierarchical name that is
	   guaranteed to be unique within this scope. */
      perm_string local_symbol();

      void dump(std::ostream&) const;
	// Check to see if the scope has items that are not allowed
	// in an always_comb/ff/latch process.
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const;
      void emit_scope(struct target_t*tgt) const;
      bool emit_defs(struct target_t*tgt) const;

	/* The DLL target is built synchronously while this scope remains live.
	   Cache its opaque counterpart directly instead of duplicating the
	   target hierarchy in a per-scope lookup map. */
      ivl_scope_t target_scope() const { return target_scope_; }
      void target_scope(ivl_scope_t scope) const { target_scope_ = scope; }

	/* This method runs the functor on me. Recurse through the
	   children of this node as well. */
      void run_functor(Design*des, functor_t*fun);

	/* These are used in synthesis. They provide shared pullup and
	   pulldown nodes for this scope. */
      void add_tie_hi(Design*des);
      void add_tie_lo(Design*des);
      Link&tie_hi() const { return tie_hi_->pin(0); };
      Link&tie_lo() const { return tie_lo_->pin(0); };

	/* This member is used during elaboration to pass defparam
	   assignments from the scope pass to the parameter evaluation
	   step. After that, it is not used. */

      std::list<std::pair<pform_name_t,PExpr*> > defparams;
      std::list<std::pair<std::list<hname_t>,PExpr*> > defparams_later;

    public:
      struct range_t {
	    bool exclude_flag;
	      // Lower bound
	    bool low_open_flag;
	    NetExpr*low_expr;
	      // Upper bound
	    bool high_open_flag;
	    NetExpr*high_expr;
	      // Link to the next range specification
	    struct range_t*next;
      };

	/* After everything is all set up, the code generators like
	   access to these things to make up the parameter lists. */
      struct param_expr_t : public LineInfo {
	    param_expr_t() : val_expr(0), source_expr(0), val_type(0),
			     val_scope(0), source_scope(0),
			     solving(false), is_annotatable(false),
			     local_flag(false), is_overridden(false), range(0), val(0),
			     assign_rhs(0), ivl_type(0) { }
	    // Source expression and data type (before elaboration)
	    PExpr*val_expr;
	    // Preserve the supplied source after val_expr is cleared on evaluation.
	    // Class-specialization identity may need to follow an evaluated
	    // forwarding parameter back to the expression that supplied it.
	    PExpr*source_expr;
	    data_type_t*val_type;
	    // Scope information
            NetScope*val_scope;
	    NetScope*source_scope;
	    // Evaluation status
	    bool solving;
	    // specparam status
	    bool is_annotatable;
	    // Is this a localparam?
	    bool local_flag;
	    // Can it be overridden?
	    bool overridable = false;
	    // The parameter has an explicit instance/defparam assignment.
	    bool is_overridden;
	    // Preserve every defparam declaration scope after value evaluation.
	    // IEEE 1800-2017/2023 25.9 needs this provenance to distinguish a
	    // declaration inside an interface from one outside it, including a
	    // defparam that targets a parameter deeper in the interface hierarchy.
	    std::set<const NetScope*> defparam_source_scopes;
	    // The declaration's own default, never replaced by an override,
	    // and its tree elaborated for VPI (IEEE 1800-2023 37.28 detail 3).
	    PExpr*default_expr = nullptr;
	    NetExpr*default_net = nullptr;
	    // Is it a type parameter
	    bool type_flag = false;
	    // Is it an unpacked array parameter (elements stored as "name[i]")
	    bool is_array_param = false;
	    // Is it an associative-array value parameter represented by one
	    // constant associative-pattern expression instead of finite elements.
	    bool is_assoc_param = false;
	    // Complete declared type for an associative-array value parameter;
	    // ivl_type remains the element type for indexed parameter reads.
	    ivl_type_t array_type = nullptr;
	    // Unpacked dimensions from the declaration (pform data, not
	    // owned). Needed to expand and index the elements under their
	    // REAL declared indices ([3:0] stores "name[3]" first), not
	    // their pattern positions.
	    const std::list<pform_range_t>*udims = nullptr;
	    // The declared bounds of EVERY unpacked dimension, evaluated
	    // during array expansion, outermost first. Each entry keeps
	    // the declaration's own direction: get_msb() is the
	    // first-listed bound, so '{e0, e1, ...} assigns e0 to
	    // [array_dims[0].get_msb()]. Empty unless
	    // array_bounds_known.
	    netranges_t array_dims;
	    bool array_bounds_known = false;
	    // The lexical position of the declaration
	    unsigned lexical_pos = 0;
	    // range constraints
	    struct range_t*range;

	    // Expression value. Elaborated version of val_expr.
	    // For type parameters this will always be 0.
	    NetExpr*val;
	    // Separately retain the elaborated RHS of an explicit value override.
	    // This is captured from the assignment expression before it becomes the
	    // parameter's value, for VPI parameter-assignment introspection.
	    NetExpr*assign_rhs;

	    // For non-type parameter this contains the elaborate type of the
	    // parameter itself. For type parameters this contains the
	    // elaborated assigned type value.
	    ivl_type_t ivl_type;
	    // Typedef alias chain of the declaration type, outermost first.
	    // Preserved before val_type is released for VPI typespec reporting.
	    std::vector<perm_string> typedef_aliases;
      };
      std::map<perm_string,param_expr_t>parameters;

	/* Whole-net alias statements of this scope, kept for VPI (IEEE
	   1800-2017 37.74, 2023 37.76). The final operand is the common RHS
	   and each preceding operand is an LHS. */
      struct alias_stmt_t : public LineInfo {
	    alias_stmt_t() = default;
	    alias_stmt_t(alias_stmt_t&&) = default;
	    alias_stmt_t& operator=(alias_stmt_t&&) = default;
	    alias_stmt_t(const alias_stmt_t&) = delete;
	    std::vector<net_alias_operand_t> operands;
      };
      std::vector<alias_stmt_t> alias_stmts;

	/* Continuous assignments of this scope, kept for VPI (IEEE 1800-2023
	   37.47). The structural driver is identified by its device name,
	   which survives optimization replacing the device (cprop keeps
	   the name), and matched in the target. */
      struct contassign_t : public LineInfo {
	    NetExpr*lval;	// The l-value read as an expression, or nil
	    NetExpr*rval;	// The r-value at the l-value width
	    perm_string driver;	// Name of the driving device, or nil
	    ivl_drive_t drive0, drive1;
	    bool net_decl;
	      /* The delays as written, for vpiDelay; empty when there are
		 none or one of them cannot be described. */
	    std::vector<NetExpr*> delays;
      };
      std::vector<contassign_t> contassigns;

	/* Explicit FSM state coverage. Encodings are MSB first and resolved
	   using this instance's final parameters. */
      struct fsm_state_t {
	    std::unique_ptr<NetESignal> signal;
	    std::set<std::string> states;
	    bool has_initializer;
      };
      std::unique_ptr<std::vector<fsm_state_t>> fsm_states;

	/* Defparam statements of this scope once resolved, kept for VPI
	   (37.28): the target parameter and the r-value elaborated here. */
      struct defparam_t : public LineInfo {
	    NetScope*target;
	    perm_string name;
	    PExpr*rhs;
	    NetExpr*rhs_net;
      };
      std::vector<defparam_t> defparams_kept;

	/* The actual of each port of this instance, in port order (nil when
	   unconnected), and its tree elaborated in the parent for VPI's
	   vpiHighConn (37.14). */
      std::vector<PExpr*> port_actuals;
      std::vector<NetExpr*> port_highconns;
	/* For an interface port, the interface instance it is bound to and
	   the modport it selects (nil for none), for its vpiRefObj
	   connections (37.14 detail 5, 37.15). */
      std::vector<std::pair<NetScope*, perm_string> > port_ifaces;
	/* The formal of a port that is a port expression rather than a
	   plain name (23.2.2.1), elaborated in this scope for vpiLowConn. */
      std::vector<NetExpr*> port_lowconns;
	/* For the first element of an instance array of more than one
	   element: the array's actuals, unsplit (37.11 detail 1). */
      std::vector<PExpr*> array_actuals;
	/* The instance arrays declared in this scope, for VPI (37.11): the
	   declared bounds, the elements in left-to-right order, and the
	   array-level actuals elaborated here (empty unless all of them
	   could be). */
      struct vpi_inst_array_t {
	    perm_string name;
	    long left, right;
	    std::vector<std::pair<long,long> > ranges;
	    std::vector<NetScope*> elements;
	    std::vector<NetExpr*> conns;
      };
      std::vector<vpi_inst_array_t> vpi_inst_arrays;

	/* Elaborate the expressions VPI keeps for parameters, defparams and
	   port connections in this scope and its children, once parameters
	   are final. */
      void elaborate_vpi_parameter_exprs(Design*des);

	/* The DLL target copies every parameter value while materializing its
	 * corresponding scope. Release the elaborated, owned value/range trees
	 * after that copy while leaving borrowed pform source expressions and
	 * shared type pointers alone. This is idempotent so multiply visited
	 * scopes are harmless. */
      void release_parameters();

      typedef std::map<perm_string,param_expr_t>::iterator param_ref_t;

      LineInfo get_parameter_line_info(perm_string name) const;
      bool is_array_parameter(perm_string name) const;

      unsigned get_parameter_lexical_pos(perm_string name) const;

	// Early physical-interface-port binding context.  A concrete module
	// instance scope remembers its instantiation gate and parent scope so
	// member type queries during scope elaboration can find the actual
	// interface before late port binding retags the formal.  Only successful
	// bindings are cached, per concrete scope and formal.
      void set_instantiation_context(const PGModule*gate, NetScope*parent)
      { instantiation_gate_ = gate; instantiation_parent_ = parent; }
      const PGModule*instantiation_gate() const { return instantiation_gate_; }
      NetScope*instantiation_parent() const { return instantiation_parent_; }
      bool early_interface_binding(perm_string formal, NetScope*&scope,
				   perm_string&modport) const;
      void cache_early_interface_binding(perm_string formal, NetScope*scope,
					 perm_string modport) const;

	/* Module instance arrays are collected here for access during
	   the multiple elaboration passes. */
      typedef std::vector<NetScope*> scope_vec_t;
      std::map<perm_string, scope_vec_t>instance_arrays;

      // Evaluated bounds in declaration order for arrayed instances.
      struct instance_range_t {
	    int left, right;
	    uint64_t width() const
	    {
		  int64_t distance = static_cast<int64_t>(left) - right;
		  return (distance < 0 ? -distance : distance) + 1;
	    }
      };
      typedef std::vector<instance_range_t> instance_dims_t;
      std::map<perm_string, instance_dims_t> instance_array_dims;

	/* Loop generate uses this as scratch space during
	   elaboration. Expression evaluation can use this to match
	   names. */
      perm_string genvar_tmp;
      long genvar_tmp_val;

      std::map<perm_string,LocalVar> loop_index_tmp;
      NetNet*loop_index_net_tmp;
      std::map<NetNet*,perm_string> loop_index_nets_tmp;
      std::map<NetNet*,LocalVar> loop_index_values_tmp;

    private:
      void class_definitions_changed_() override;
      void clear_lookup_caches_(bool clear_typedefs, bool clear_classes);

      void evaluate_type_parameter_(Design*des, param_ref_t cur);
      static void evaluate_parameter_logic_(Design*des, param_ref_t cur);
      static void evaluate_parameter_real_(Design*des, param_ref_t cur);
      static void evaluate_parameter_string_(Design*des, param_ref_t cur);
      void evaluate_parameter_array_(Design*des, param_ref_t cur);
      void evaluate_parameter_(Design*des, param_ref_t cur);

    private:
      TYPE type_;
      hname_t name_;

	// True if the scope is a nested module/program block
      bool nested_module_;
	// True if the scope is a program block
      bool program_block_;
	// True if the scope is an interface
      bool is_interface_;
      std::vector<perm_string> modport_names_;
      std::vector<perm_string> sequence_decls_;
      std::vector<std::vector<perm_string> > sequence_decl_formals_;
      std::vector<std::vector<ivl_type_t> > sequence_decl_formal_types_;
      std::vector<std::vector<int> > sequence_decl_formal_kinds_;
      std::vector<std::vector<int> > sequence_decl_formal_local_inputs_;
      std::vector<std::vector<PExpr*> > sequence_decl_formal_defaults_;
      std::vector<std::vector<NetExpr*> > sequence_decl_formal_default_nets_;
      std::vector<modport_port_list_t> modport_ports_;
      std::map<perm_string,PLet*> lets_;
	// True if the scope is a compilation unit
      bool is_unit_;

      perm_string file_;
      perm_string def_file_;
      unsigned lineno_;
      unsigned def_lineno_;

      signed char time_unit_, time_prec_;
      bool time_from_timescale_;

      const std::map<perm_string,PPackage*>*imports_;
      std::map<perm_string,PPackage*> used_imports_;
      std::vector<perm_string> property_decls_;
      unsigned property_decl_direct_count_ = 0;
      std::vector<int> property_decl_clocking_owner_;
      std::vector<std::vector<unsigned> > clocking_property_decl_indices_;
      std::vector<std::vector<perm_string> > property_decl_formals_;
      std::vector<std::vector<ivl_type_t> > property_decl_formal_types_;
      std::vector<std::vector<int> > property_decl_formal_kinds_;
      std::vector<std::vector<PExpr*> > property_decl_formal_defaults_;
      std::vector<std::vector<NetExpr*> > property_decl_formal_default_nets_;
      std::vector<std::vector<std::vector<clocking_event_term_t> > >
	property_decl_formal_event_terms_;
      std::vector<std::vector<std::vector<clocking_event_term_t> > >
	sequence_decl_formal_event_terms_;
      std::vector<clocking_decl_t> clocking_decls_;
      std::vector<std::vector<clocking_event_term_t> > clocking_event_terms_;

      std::map<perm_string,typedef_t*>typedefs_;
      std::map<perm_string,ivl_type_t>typedef_types_;
      std::map<const nettype_t*,std::unique_ptr<NetNetType> >nettypes_;
      std::map<perm_string,NetNetType*>nettypes_by_name_;
      std::map<perm_string,typedef_t*>typedef_search_cache_;
      std::map<perm_string,netclass_t*>class_search_cache_;
      std::set<perm_string>typedef_search_active_;
      std::set<perm_string>class_search_active_;

      NetEvent *events_;
      std::vector<NetTchk*> tchks_;
      std::map<perm_string,NetNet*> specparam_storage_;

      std::map<perm_string,LineInfo*> genvars_;

      std::map<perm_string,PWire*> signal_placeholders_;

      typedef std::map<perm_string,NetNet*>::const_iterator signals_map_iter_t;
      std::map <perm_string,NetNet*> signals_map_;
      perm_string module_name_;
      perm_string module_library_;
      const Module*module_definition_;
      perm_string module_definition_key_;
      std::string type_owner_identity_;
      const PGenerate*generate_definition_;
      std::unique_ptr<std::set<perm_string>> checker_temporal_formals_;
      std::unique_ptr<std::set<perm_string>> checker_unbounded_formals_;
      std::set<perm_string> checker_live_formals_;
      std::map<perm_string,checker_port_binding_t> checker_port_bindings_;
      std::set<const NetNet*> checker_ff_live_nets_;
      bool checker_ff_live_active_ = false;
      std::set<const NetNet*> checker_ff_history_nets_;
      std::set<const PGenerate*>active_generate_definitions_;
      bool is_bind_instance_;
      std::map<perm_string,const PGModule*>bind_instance_names_;
      const PGModule*instantiation_gate_ = nullptr;
      NetScope*instantiation_parent_ = nullptr;
      mutable std::map<perm_string,std::pair<NetScope*,perm_string> >
	    early_interface_bindings_;
      std::vector<NetNet*> port_nets;

      std::vector<PortInfo> ports_;

      const NetProc*var_init_;

      union {
	    NetTaskDef*task_;
	    NetFuncDef*func_;
	    netclass_t*class_def_;
      };
      const PFunction*func_pform_;
      const PTask*task_pform_;
      const PClass*class_pform_;
      unsigned elab_stage_;

      NetScope*unit_;
      NetScope*up_;
      mutable ivl_scope_t target_scope_;
      std::map<hname_t,NetScope*> children_;

      unsigned lcounter_;
      bool need_const_func_, is_const_func_, is_auto_, auto_frame_, is_cell_, calls_stask_;
      bool is_disable_target_;
      bool unnamed_generate_ = false;
      bool is_virtual_method_ = false;
      std::vector<class_method_t> class_methods_;

      /* Final procedures sets this to notify statements that
	 they are part of a final procedure. */
      bool in_final_;

      NetNode*tie_hi_;
      NetNode*tie_lo_;
};

/*
 * This class implements the LPM_ABS component. The node has a single
 * input, a signed expression, that it converts to the absolute
 * value. The gate is simple: pin(0) is the output and pin(1) is the input.
 */
class NetAbs  : public NetNode {

    public:
      NetAbs(NetScope*s, perm_string n, unsigned width);
      ~NetAbs() override;

      unsigned width() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_;
};

/*
 * This class implements the LPM_ADD_SUB component as described in the
 * EDIF LPM Version 2 1 0 standard. It is used as a structural
 * implementation of the + and - operators.
 */
class NetAddSub  : public NetNode {

    public:
      NetAddSub(NetScope*s, perm_string n, unsigned width);
      ~NetAddSub() override;

	// Get the width of the device (that is, the width of the
	// operands and results).
      unsigned width() const;

      Link& pin_Cout();
      Link& pin_DataA();
      Link& pin_DataB();
      Link& pin_Result();

      const Link& pin_Cout() const;
      const Link& pin_DataA() const;
      const Link& pin_DataB() const;
      const Link& pin_Result() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_;
};

/*
 * The NetArrayDq node represents an array dereference. The NetNet
 * that this object refers to is an array, and the Address pin selects
 * which word of the array to place on the Result.
*/
class NetArrayDq  : public NetNode {

    public:
      NetArrayDq(NetScope*s, perm_string name, NetNet*mem, unsigned awid,
		 bool write_port = false, bool negedge = false);
      ~NetArrayDq() override;

      unsigned width() const;
      unsigned awidth() const;
      unsigned size() const;
      const NetNet*mem() const;

      bool is_write_port() const;
      bool is_negedge() const;
      void is_negedge(bool flag);

      Link& pin_Address();
      Link& pin_Result();
      Link& pin_Data();
      Link& pin_Clock();
      Link& pin_Enable();

      const Link& pin_Address() const;
      const Link& pin_Result() const;
      const Link& pin_Data() const;
      const Link& pin_Clock() const;
      const Link& pin_Enable() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      NetNet*mem_;
      unsigned awidth_;
      bool write_port_;
      bool negedge_;

};

/*
 * Convert an IVL_VT_REAL input to a logical value with the
 * given width. The input is pin(1) and the output is pin(0).
 */
class NetCastInt4  : public NetNode {

    public:
      NetCastInt4(NetScope*s, perm_string n, unsigned width);

      unsigned width() const { return width_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
};

class NetCastInt2  : public NetNode {

    public:
      NetCastInt2(NetScope*s, perm_string n, unsigned width);

      unsigned width() const { return width_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
};

/*
 * Convert an input to IVL_VT_REAL. The input is pin(1), which can be
 * any vector type (VT_BOOL or VT_LOGIC) and the output is pin(0),
 * which is IVL_VT_REAL. The conversion interprets the input as an
 * unsigned value unless the signed_flag is true.
 */
class NetCastReal  : public NetNode {

    public:
      NetCastReal(NetScope*s, perm_string n, bool signed_flag,
		  bool binary32 = false);

      bool signed_flag() const { return signed_flag_; }
      bool binary32() const { return binary32_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      bool signed_flag_;
      bool binary32_;
};

/*
 * This type represents the LPM_CLSHIFT device.
 */
class NetCLShift  : public NetNode {

    public:
      NetCLShift(NetScope*s, perm_string n, unsigned width,
		 unsigned width_dist, bool right_flag, bool signed_flag,
		 bool signed_xz, bool coalesce);
      ~NetCLShift() override;

      unsigned width() const;
      unsigned width_dist() const;

      bool right_flag() const;
      bool signed_flag() const;
      bool signed_xz() const { return signed_xz_; }
      bool coalesce() const { return coalesce_; }

      Link& pin_Data();
      Link& pin_Result();
      Link& pin_Distance();

      const Link& pin_Data() const;
      const Link& pin_Result() const;
      const Link& pin_Distance() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      unsigned width_dist_;
      bool right_flag_;
      bool signed_flag_;
      bool signed_xz_;
      bool coalesce_;
};

/*
 * This class supports the LPM_COMPARE device.
 *
 * The width of the device is the width of the inputs. If one of the
 * inputs is narrower than the other, it is up to the generator to
 * make sure all the data pins are properly driven.
 *
 * The signed() property is true if the comparison is to be done to
 * signed arguments. The result is always UNsigned.
 *
 * NOTE: This is not the same as the device used to support case
 * compare. Case comparisons handle Vx and Vz values, whereas this
 * device need not.
 */
class NetCompare  : public NetNode {

    public:
      NetCompare(NetScope*scope, perm_string n, unsigned width);
      ~NetCompare() override;

      unsigned width() const;

      bool get_signed() const;
      void set_signed(bool);

      Link& pin_AGB();
      Link& pin_AGEB();
      Link& pin_AEB();
      Link& pin_ANEB();
      Link& pin_ALB();
      Link& pin_ALEB();

      Link& pin_DataA();
      Link& pin_DataB();

      const Link& pin_AGB() const;
      const Link& pin_AGEB() const;
      const Link& pin_AEB() const;
      const Link& pin_ANEB() const;
      const Link& pin_ALB() const;
      const Link& pin_ALEB() const;

      const Link& pin_DataA() const;
      const Link& pin_DataB() const;

      virtual void functor_node(Design*, functor_t*) override;
      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      bool signed_flag_;
};


/*
 * This node is a means to connect net inputs together to form a wider
 * vector. The output (pin 0) is a concatenation of the input vectors,
 * with pin-1 at the LSB, pin-2 next, and so on. This node is most
 * like the NetLogic node, as it has one output at pin 0 and the
 * remaining pins are the input that are combined to make the
 * output. It is separated out because it it generally a special case
 * for the code generators.
 *
 * When constructing the node, the width is the vector_width of the
 * output, and the cnt is the number of pins. (the number of input
 * vectors.)
 */
class NetConcat  : public NetNode {

    public:
      NetConcat(NetScope*scope, perm_string n, unsigned wid, unsigned cnt,
		bool transparent_flag = false);
      ~NetConcat() override;

      unsigned width() const;
	// This is true if the concatenation is a transparent
	// concatenation, meaning strengths are passed through as
	// is. In this case, the output strengths of this node will be
	// ignored.
      bool transparent() const { return transparent_; }

      void dump_node(std::ostream&, unsigned ind) const override;
      bool emit_node(struct target_t*) const override;
      void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_;
      bool transparent_;
};


/*
 * This class represents a theoretical (though not necessarily
 * practical) integer divider gate. This is not to represent any real
 * hardware, but to support the / operator in Verilog, when it shows
 * up in structural contexts.
 *
 * The operands of the operation are the DataA<i> and DataB<i> inputs,
 * and the Result<i> output reflects the value DataA/DataB.
 */

class NetDivide  : public NetNode {

    public:
      NetDivide(NetScope*scope, perm_string n,
		unsigned width, unsigned wa, unsigned wb);
      ~NetDivide() override;

      unsigned width_r() const;
      unsigned width_a() const;
      unsigned width_b() const;

      void set_signed(bool);
      bool get_signed() const;

      Link& pin_DataA();
      Link& pin_DataB();
      Link& pin_Result();

      const Link& pin_DataA() const;
      const Link& pin_DataB() const;
      const Link& pin_Result() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_r_;
      unsigned width_a_;
      unsigned width_b_;

      bool signed_flag_;
};

/*
 * This class represents a theoretical (though not necessarily
 * practical) integer modulo gate. This is not to represent any real
 * hardware, but to support the % operator in Verilog, when it shows
 * up in structural contexts.
 *
 * The operands of the operation are the DataA<i> and DataB<i> inputs,
 * and the Result<i> output reflects the value DataA%DataB.
 */

class NetModulo  : public NetNode {

    public:
      NetModulo(NetScope*s, perm_string n,
		unsigned width, unsigned wa, unsigned wb);
      ~NetModulo() override;

      unsigned width_r() const;
      unsigned width_a() const;
      unsigned width_b() const;

      void set_signed(bool);
      bool get_signed() const;

      Link& pin_DataA();
      Link& pin_DataB();
      Link& pin_Result();

      const Link& pin_DataA() const;
      const Link& pin_DataB() const;
      const Link& pin_Result() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_r_;
      unsigned width_a_;
      unsigned width_b_;

      bool signed_flag_;
};

/*
 * This class represents an LPM_FF device. There is no literal gate
 * type in Verilog that maps, but gates of this type can be inferred.
 */
class NetFF  : public NetNode {

    public:
      NetFF(NetScope*s, perm_string n, bool negedge, unsigned vector_width);
      ~NetFF() override;

      bool is_negedge() const;
      unsigned width() const;

      Link& pin_Clock();
      Link& pin_Enable();
      Link& pin_Aset();
      Link& pin_Aclr();
      Link& pin_Sset();
      Link& pin_Sclr();
      Link& pin_Data();
      Link& pin_Q();

      const Link& pin_Clock() const;
      const Link& pin_Enable() const;
      const Link& pin_Aset() const;
      const Link& pin_Aclr() const;
      const Link& pin_Sset() const;
      const Link& pin_Sclr() const;
      const Link& pin_Data() const;
      const Link& pin_Q() const;

      void aset_value(const verinum&val);
      const verinum& aset_value() const;

      void async_set_priority(bool flag);
      bool async_set_priority() const;

      void sset_value(const verinum&val);
      const verinum& sset_value() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      bool negedge_;
      unsigned width_;
      verinum aset_value_;
      verinum sset_value_;
      bool async_set_priority_;
};


/*
 * This class represents an LPM_LATCH device. There is no literal gate
 * type in Verilog that maps, but gates of this type can be inferred.
 */
class NetLatch  : public NetNode {

    public:
      NetLatch(NetScope*s, perm_string n, unsigned vector_width);
      ~NetLatch() override;

      unsigned width() const;

      Link& pin_Enable();
      Link& pin_Data();
      Link& pin_Q();

      const Link& pin_Enable() const;
      const Link& pin_Data() const;
      const Link& pin_Q() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_;
};

/*
 * This class implements a basic LPM_MULT combinational multiplier. It
 * is used as a structural representation of the * operator. The
 * device has inputs A and B and output Result all with independent
 * widths.
 *
 * NOTE: Check this width thing. I think that the independence of the
 * widths is not necessary or even useful.
 */
class NetMult  : public NetNode {

    public:
      NetMult(NetScope*sc, perm_string n, unsigned width,
	      unsigned wa, unsigned wb);
      ~NetMult() override;

      bool get_signed() const;
      void set_signed(bool);

	// Get the width of the device bussed inputs. There are these
	// parameterized widths:
      unsigned width_r() const; // Result
      unsigned width_a() const; // DataA
      unsigned width_b() const; // DataB

      Link& pin_DataA();
      Link& pin_DataB();
      Link& pin_Result();

      const Link& pin_DataA() const;
      const Link& pin_DataB() const;
      const Link& pin_Result() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      bool signed_;
      unsigned width_r_;
      unsigned width_a_;
      unsigned width_b_;
};


/*
 * This class represents an LPM_MUX device. This device has some
 * number of Result points (the width of the device) and some number
 * of input choices. There is also a selector of some width. The
 * parameters are:
 *
 *      width  -- Width of the result and each possible Data input
 *      size   -- Number of Data input (each of width)
 *      selw   -- Width in bits of the select input
 *
 * All the data inputs must have the same type, and are the type of
 * the result. The actual type does not matter, as the mux does not
 * process data, just selects alternatives.
 *
 * The select input must be an integral type of some sort. Not real.
 */
class NetMux  : public NetNode {

    public:
      NetMux(NetScope*scope, perm_string n,
	     unsigned width, unsigned size, unsigned selw);
      ~NetMux() override;

      unsigned width() const;
      unsigned size() const;
      unsigned sel_width() const;
      bool event_synchronous() const;

      Link& pin_Result();
      Link& pin_Data(unsigned si);
      Link& pin_Sel();

      const Link& pin_Result() const;
      const Link& pin_Data(unsigned) const;
      const Link& pin_Sel() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned width_;
      unsigned size_;
      unsigned swidth_;
      bool event_synchronous_;
};


/*
 * This class implements a basic LPM_POW combinational power. It
 * is used as a structural representation of the ** operator. The
 * device has inputs A and B and output Result all with independent
 * widths.
 *
 * NOTE: Check this width thing. I think that the independence of the
 * widths is not necessary or even useful.
 */
class NetPow  : public NetNode {

    public:
      NetPow(NetScope*sc, perm_string n, unsigned width,
	      unsigned wa, unsigned wb);
      ~NetPow() override;

      bool get_signed() const;
      void set_signed(bool);

	// Get the width of the device bussed inputs. There are these
	// parameterized widths:
      unsigned width_r() const; // Result
      unsigned width_a() const; // DataA
      unsigned width_b() const; // DataB

      Link& pin_DataA();
      Link& pin_DataB();
      Link& pin_Result();

      const Link& pin_DataA() const;
      const Link& pin_DataB() const;
      const Link& pin_Result() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      bool signed_;
      unsigned width_r_;
      unsigned width_a_;
      unsigned width_b_;
};


/*
 * The NetReplicate node takes a vector input and makes it into a larger
 * vector by repeating the input vector some number of times. The
 * repeat count is a fixed value. This is just like the repeat
 * concatenation of Verilog: {<repeat>{<vector>}}.
 *
 * When constructing this node, the wid is the vector width of the
 * output, and the rpt is the repeat count. The wid must be an even
 * multiple of the cnt, and wid/cnt is the expected input width.
 *
 * The device has exactly 2 pins: pin(0) is the output and pin(1) the
 * input.
 */
class NetReplicate  : public NetNode {

    public:
      NetReplicate(NetScope*scope, perm_string n, unsigned wid, unsigned rpt);
      ~NetReplicate() override;

      unsigned width() const;
      unsigned repeat() const;

      void dump_node(std::ostream&, unsigned ind) const override;
      bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      unsigned repeat_;
};

/*
 * This node represents the call of a user defined function in a
 * structural context. The pin count is the same as the port count,
 * with pin0 the return value.
 */
class NetUserFunc  : public NetNode {

    public:
      NetUserFunc(NetScope*s, perm_string n, NetScope*def, NetEvWait*trigger__);
      ~NetUserFunc() override;

      unsigned port_width(unsigned port) const;

      const NetScope* def() const;

      const NetEvWait* trigger() const { return trigger_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      NetScope*def_;
      NetEvWait*trigger_;
};

/*
 * The number of ports includes the return value, so will always be at
 * least 1.
 */
class NetSysFunc  : public NetNode {

    public:
      NetSysFunc(NetScope*s, perm_string n,
		 const struct sfunc_return_type*def,
		 unsigned ports, NetEvWait*trigger__);
      ~NetSysFunc() override;

      ivl_variable_type_t data_type() const;
      unsigned vector_width() const;
      const char* func_name() const;

      const NetEvWait* trigger() const { return trigger_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      const struct sfunc_return_type*def_;
      NetEvWait*trigger_;
};

class NetTran  : public NetNode, public IslandBranch {

    public:
      // Tran devices other than TRAN_VP
      NetTran(NetScope*scope, perm_string n, ivl_switch_type_t type,
              unsigned wid, int port_info_index = -1,
              int port_component_index = -1);
	// Create a TRAN_VP
      NetTran(NetScope*scope, perm_string n, unsigned wid,
	      unsigned part, unsigned off, int port_info_index = -1,
	      int port_component_index = -1);
      ~NetTran() override;

      ivl_switch_type_t type() const { return type_; }
      void set_primitive() { is_primitive_ = true; }
      bool is_primitive() const { return is_primitive_; }

	// These are only used for IVL_SW_TRAN_PV
      unsigned vector_width() const;
      unsigned part_width() const;
      unsigned part_offset() const;
      int port_info_index() const { return port_info_index_; }
      int port_component_index() const { return port_component_index_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      ivl_switch_type_t type_;
      unsigned wid_;
      unsigned part_;
      unsigned off_;
      int port_info_index_;
      int port_component_index_;
      bool is_primitive_ = false;
};

/* =========
 * There are cases where expressions need to be represented. The
 * NetExpr class is the root of a hierarchy that serves that purpose.
 *
 * The expr_width() is the width of the expression, which is calculated
 * before the expression is elaborated.
 */
class NetExpr  : public LineInfo {
    public:
      explicit NetExpr(unsigned w =0);
      explicit NetExpr(ivl_type_t t);
      virtual ~NetExpr() override =0;

      virtual void expr_scan(struct expr_scan_t*) const =0;
      virtual void dump(std::ostream&) const;

	// This is the advanced description of the type. I think I
	// want to replace the other type description members with
	// this single method. The default for this method returns
	// nil.
      ivl_type_t net_type() const;
      void set_result_net_type(ivl_type_t type) { set_net_type(type); }

	// Expressions have type.
      virtual ivl_variable_type_t expr_type() const;

	// How wide am I?
      unsigned expr_width() const { return width_; }

	// This method returns true if the expression is
	// signed. Unsigned expressions return false.
      bool has_sign() const { return signed_flag_; }
      virtual void cast_signed(bool flag);

	// This returns true if the expression has a definite
	// width. This is generally true, but in some cases the
	// expression is amorphous and desires a width from its
	// environment. For example, 'd5 has indefinite width, but
	// 5'd5 has a definite width.

	// This method is only really used within concatenation
	// expressions to check validity.
      virtual bool has_width() const;

	// Return the enumeration set that defines this expressions
	// enumeration type, or return nil if the expression is not
	// part of the enumeration.
      virtual const netenum_t*enumeration() const;

	// True only for a scalar compile-progress placeholder returned for a
	// method call through an unresolved class type parameter. This belongs
	// to the elaborated value, not the reusable parse expression: width
	// probing and later concrete specializations may elaborate the same
	// PExpr along different paths.
      bool deferred_type_parameter_stub() const
	    { return deferred_type_parameter_stub_; }
      void mark_deferred_type_parameter_stub()
	    { deferred_type_parameter_stub_ = true; }
      void inherit_deferred_type_parameter_stub(const NetExpr&source)
	    { if (source.deferred_type_parameter_stub_)
		  deferred_type_parameter_stub_ = true; }

	// A subroutine default is elaborated in its declaration scope, but IEEE
	// 1800-2017/2023 13.5.3 evaluates it at the call site. Preserve whether it
	// contains a copy-out/ref call so the caller's statement context can be
	// checked when that default is actually used.
      bool requires_procedural_context() const
	    { return requires_procedural_context_; }
      void mark_requires_procedural_context()
	    { requires_procedural_context_ = true; }

	// This method evaluates the expression and returns an
	// equivalent expression that is reduced as far as compile
	// time knows how. Essentially, this is designed to fold
	// constants.
      virtual NetExpr*eval_tree();

	// Make a duplicate of myself, and subexpressions if I have
	// any. This is a deep copy operation.
      virtual NetExpr*dup_expr() const =0;

	// Evaluate the expression at compile time, a la within a
	// constant function. This is used by the constant function
	// evaluation function code, and the return value is an
	// allocated constant, or nil if the expression cannot be
	// evaluated for any reason.
      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const;

	// Get the Nexus that are the input to this
	// expression. Normally this descends down to the reference to
	// a signal that reads from its input.
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const =0;

	// Return a version of myself that is structural. This is used
	// for converting expressions to gates. The arguments are:
	//
	//  des, scope:  The context where this work is done
	//
        //  root: The root expression of which this expression is a part.
        //
	//  rise/fall/decay: Attach these delays to the driver for the
	//                   expression output.
	//
	//  drive0/drive1: Attach these strengths to the driver for
	//                 the expression output.
      virtual NetNet*synthesize(Design*des, NetScope*scope, NetExpr*root);

    protected:
      void expr_width(unsigned wid) { width_ = wid; }
      void cast_signed_base_(bool flag) { signed_flag_ = flag; }
      void set_net_type(ivl_type_t type);

    private:
      ivl_type_t net_type_;
      unsigned width_;
      bool signed_flag_;
      bool deferred_type_parameter_stub_;
      bool requires_procedural_context_ = false;

    private: // not implemented
      NetExpr(const NetExpr&);
      NetExpr& operator=(const NetExpr&);
};

class NetEArrayPattern  : public NetExpr {

    public:
      NetEArrayPattern(ivl_type_t lv_type, std::vector<NetExpr*>&items);
      ~NetEArrayPattern() override;

      inline size_t item_size() const { return items_.size(); }
      const NetExpr* item(size_t idx) const { return items_[idx]; }

	// For an unpacked union assignment pattern, identify the sole member
	// selected by the constructor. Struct patterns use -1. Keeping this on
	// the expression lets the target initialize only the selected member;
	// storing synthesized defaults into every overlapping union member would
	// otherwise lose both the value and the active tag.
      inline void union_active_member(int idx) { union_active_member_ = idx; }
      inline int union_active_member() const { return union_active_member_; }
      void set_vpi_source_order(const std::vector<unsigned>&order)
      { source_order_ = order; }
      bool has_vpi_source_order() const { return !source_order_.empty(); }
      size_t vpi_source_order_size() const { return source_order_.size(); }
      unsigned vpi_source_order(size_t idx) const { return source_order_[idx]; }

      void set_conditional(NetExpr*cond, NetEArrayPattern*true_pattern,
			   NetEArrayPattern*false_pattern);
      inline const NetExpr* condition() const { return condition_; }
      inline const NetEArrayPattern* true_pattern() const { return true_pattern_; }
      inline const NetEArrayPattern* false_pattern() const { return false_pattern_; }

      void expr_scan(struct expr_scan_t*) const override;
      void dump(std::ostream&) const override;

      NetEArrayPattern* dup_expr() const override;
      NetExpr*evaluate_function(const LineInfo&loc,
				std::map<perm_string,LocalVar>&context_map) const override;
      NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                          bool nested_func = false) const override;
      NetNet* synthesize(Design *des, NetScope *scope, NetExpr *root) override;

    private:
      std::vector<NetExpr*> items_;
      std::vector<unsigned> source_order_;
      int union_active_member_ = -1;
      NetExpr* condition_ = nullptr;
      NetEArrayPattern* true_pattern_ = nullptr;
      NetEArrayPattern* false_pattern_ = nullptr;
};

/*
 * A constant slice of a one-dimensional fixed unpacked-array signal.
 *
 * canonical_base/count identify the selected words in the signal's flat,
 * increasing-numeric-index storage. selected_range preserves the range the
 * source program presented, including its direction, so targets can marshal
 * values in SystemVerilog left-to-right order and retain DPI actual bounds.
 * The signal and selected array type are borrowed from the elaborated design;
 * the expression reference-counts the signal but does not own either object.
 */
class NetEArraySlice : public NetExpr {

    public:
      NetEArraySlice(NetNet*signal, const netuarray_t*slice_type,
		     long canonical_base, unsigned long count,
		     const netrange_t&selected_range);
      ~NetEArraySlice() override;

      NetNet* signal() { return signal_; }
      const NetNet* signal() const { return signal_; }
      const netuarray_t* slice_type() const { return slice_type_; }
      long canonical_base() const { return canonical_base_; }
      unsigned long count() const { return count_; }
      const netrange_t& selected_range() const { return selected_range_; }
      long selected_left() const { return selected_range_.get_msb(); }
      long selected_right() const { return selected_range_.get_lsb(); }

      void expr_scan(struct expr_scan_t*) const override;
      void dump(std::ostream&) const override;
      NetEArraySlice* dup_expr() const override;
      NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
			  bool nested_func = false) const override;

    private:
      NetNet*signal_;
      const netuarray_t*slice_type_;
      long canonical_base_;
      unsigned long count_;
      netrange_t selected_range_;
};

/*
 * The expression constant is slightly special, and is sometimes
 * returned from other classes that can be evaluated at compile
 * time. This class represents constant values in expressions.
 */
class NetEConst  : public NetExpr {

    public:
      explicit NetEConst(ivl_type_t type, const verinum&val);
      explicit NetEConst(const verinum&val);
      ~NetEConst() override;

      const verinum&value() const;

      bool is_unbounded() const { return unbounded_; }
      void mark_unbounded(bool flag = true) { unbounded_ = flag; }

      virtual void cast_signed(bool flag) override;
      virtual bool has_width() const override;
      virtual ivl_variable_type_t expr_type() const override;

        /* This method allows the constant value to be converted
           to an unsized value. This is used after evaluating a
           unsized constant expression. */
      void trim();

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

      virtual NetEConst* dup_expr() const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*) override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const override;

    private:
      verinum value_;
      bool unbounded_ = false;
};

class NetEConstEnum  : public NetEConst {

    public:
      explicit NetEConstEnum(perm_string name, const netenum_t*enum_set,
			     const verinum&val);
      ~NetEConstEnum() override;

      perm_string name() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

      virtual NetEConstEnum* dup_expr() const override;

    private:
      perm_string name_;
};

class NetEConstParam  : public NetEConst {

    public:
      explicit NetEConstParam(const NetScope*scope, perm_string name,
			      const verinum&val, bool unbounded = false);
      ~NetEConstParam() override;

      perm_string name() const;
      const NetScope*scope() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

      virtual NetEConstParam* dup_expr() const override;

    private:
      const NetScope*scope_;
      perm_string name_;
};

/*
 * This class represents a constant real value.
 */
class NetECReal  : public NetExpr {

    public:
      explicit NetECReal(const verireal&val);
      ~NetECReal() override;

      const verireal&value() const;

      void set_result_net_type(ivl_type_t type) { set_net_type(type); }

	// The type of this expression is ET_REAL
      ivl_variable_type_t expr_type() const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

      virtual NetECReal* dup_expr() const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*) override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const override;

    private:
      verireal value_;
};

class NetECString  : public NetEConst {
    public:
      explicit NetECString(const std::string& val);
      explicit NetECString(const verinum& val);
      ~NetECString() override;

      // The type of a string is IVL_VT_STRING
      ivl_variable_type_t expr_type() const override;
      virtual NetECString* dup_expr() const override;
};

class NetECRealParam  : public NetECReal {

    public:
      explicit NetECRealParam(const NetScope*scope, perm_string name,
			      const verireal&val);
      ~NetECRealParam() override;

      perm_string name() const;
      const NetScope*scope() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

      virtual NetECRealParam* dup_expr() const override;

    private:
      const NetScope*scope_;
      perm_string name_;
};

/*
 * The NetPartSelect device represents a netlist part select of a
 * signal vector. Pin 0 is a vector that is a part select of pin 1,
 * which connected to the NetNet of the signal being selected from.
 *
 * The part to be selected is the canonical (0-based) offset and the
 * specified number of bits (wid).
 *
 * If the offset is non-constant, then pin(2) is the input vector for
 * the selector. If this pin is present, then use the non-constant
 * selector as the input.
 *
 * The NetPartSelect can be output from the signal (i.e. reading a
 * part) or input into the signal. The DIR method gives the type of
 * the node.
 *
 * VP (Vector-to-Part)
 *  Output pin 0 is the part select, and input pin 1 is connected to
 *  the NetNet object.
 *
 * PV (Part-to-Vector)
 *  Output pin 1 is connected to the NetNet, and input pin 0 is the
 *  part select. In this case, the node is driving the NetNet.
 *
 * Note that whatever the direction that data is intended to flow,
 * pin-0 is the part select and pin-1 is connected to the NetNet.
 */
class NetPartSelect  : public NetNode {

    public:
	// enum for the device direction
      enum dir_t { VP, PV};

      explicit NetPartSelect(NetNet*sig,
			     unsigned off, unsigned wid, dir_t dir,
			     bool signed_flag__ = false);
      explicit NetPartSelect(NetNet*sig, NetNet*sel,
			     unsigned wid, bool signed_flag__ = false);
      ~NetPartSelect() override;

      unsigned base()  const;
      unsigned width() const;
      inline dir_t dir()   const { return dir_; }
      bool event_synchronous() const { return event_synchronous_; }
	// A fixed select of an ordinary packed variable at the root of an
	// event expression. Its selected value must be published for every
	// NBA update, including a 0->1->0 pulse in one time step.
      bool event_direct() const { return event_direct_; }
      void set_event_direct(bool flag) { event_direct_ = flag; }

	/* Is the select signal signed? */
      inline bool signed_flag() const { return signed_flag_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      bool emit_node(struct target_t*tgt) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned off_;
      unsigned wid_;
      dir_t    dir_;
      bool signed_flag_;
      bool event_synchronous_;
      bool event_direct_ = false;
};

/* A simulation-only member projection. Pin 0 is the projected value and
 * pin 1 is the object root. Virtual-interface projections also use pin 2
 * for binding validity. For a scalar struct, root_word is UINT_MAX. */
class NetVifProxy : public NetNode {
    public:
      NetVifProxy(NetScope*, unsigned width, NetNet*root,
                  unsigned root_word, const std::vector<unsigned>&path,
                  unsigned member, unsigned word,
                  ivl_variable_type_t struct_leaf_type = IVL_VT_NO_TYPE);
      ~NetVifProxy() override;

      unsigned width() const { return width_; }
      unsigned root_word() const { return root_word_; }
      const std::vector<unsigned>& path() const { return path_; }
      unsigned member() const { return member_; }
      unsigned word() const { return word_; }
      ivl_variable_type_t struct_leaf_type() const { return struct_leaf_type_; }

      bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      unsigned root_word_;
      std::vector<unsigned> path_;
      unsigned member_;
      unsigned word_;
      ivl_variable_type_t struct_leaf_type_;
};

/*
 * This device supports simple substitution of a part within a wider
 * vector. For example, this:
 *
 *      wire [7:0] foo = NetSubstitute(bar, bat, off);
 *
 * means that bar is a vector the same width as foo, bat is a narrower
 * vector. The off is a constant offset into the bar vector. This
 * looks something like this:
 *
 *      foo = bar;
 *      foo[off +: <width_of_bat>] = bat;
 *
 * There is no direct way in Verilog to express this (as a single
 * device), it instead turns up in certain synthesis situation,
 * i.e. the example above.
 */
class NetSubstitute : public NetNode {

    public:
      NetSubstitute(NetNet*sig, NetNet*sub, unsigned wid, unsigned off);
      NetSubstitute(NetNet*sig, NetNet*sub, NetNet*sel,
		    unsigned wid, bool signed_flag);
      ~NetSubstitute() override;

      inline unsigned width() const { return wid_; }
      inline unsigned base() const  { return off_; }
      inline bool has_variable_base() const { return pin_count() == 4; }
      inline bool signed_flag() const { return signed_flag_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*tgt) const override;
      virtual void functor_node(Design*des, functor_t*fun) override;

    private:
      unsigned wid_;
      unsigned off_;
      bool signed_flag_;
};

/*
 * The NetBUFZ is a magic device that represents the continuous
 * assign, with the output being the target register and the input
 * the logic that feeds it. The netlist preserves the directional
 * nature of that assignment with the BUFZ. The target may elide it if
 * that makes sense for the technology.
 *
 * A NetBUFZ is transparent if strengths are passed through it without
 * change. A NetBUFZ is non-transparent if values other than HiZ are
 * converted to the strength of the output.
 */
class NetBUFZ  : public NetNode {

    public:
      explicit NetBUFZ(NetScope*s, perm_string n, unsigned wid, bool transp, int port_info_index = -1);
      ~NetBUFZ() override;

      unsigned width() const;
      bool transparent() const { return transparent_; }
      void reactive_output(bool flag) { reactive_output_ = flag; }
      bool reactive_output() const { return reactive_output_; }
      int port_info_index() const { return port_info_index_; }
      void per_bit_delay(bool flag) { per_bit_delay_ = flag; }
      bool per_bit_delay() const { return per_bit_delay_; }
      void whole_vector_delay(bool flag) { whole_vector_delay_ = flag; }
      bool whole_vector_delay() const { return whole_vector_delay_; }
	/* IEEE 1800-2017/2023 4.9.1/9.4.2: an undelayed explicit
	   assignment from a whole packed variable stages its preload value
	   and delivers it in the time-zero Active region. A four-state
	   assignment only needs that staged event when its destination is
	   probed by an event control; otherwise its value stays directly
	   visible to time-zero readers. */
      void active_preload(bool flag) { active_preload_ = flag; }
      bool active_preload() const { return active_preload_; }
      void active_preload_probe_gated(bool flag) {
            active_preload_probe_gated_ = flag;
      }
      bool active_preload_probe_gated() const {
            return active_preload_probe_gated_;
      }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      bool transparent_;
      bool reactive_output_ = false;
      bool per_bit_delay_ = false;
      bool whole_vector_delay_ = false;
      bool active_preload_ = false;
      bool active_preload_probe_gated_ = false;
      int port_info_index_;
};

/*
 * This node is used to represent case equality in combinational
 * logic. Although this is not normally synthesizable, it makes sense
 * to support an abstract gate that can compare x and z. This node
 * always generates a single bit result, no matter the width of the
 * input. The elaboration, btw, needs to make sure the input widths
 * match.
 *
 * The case compare can be generated to handle ===/!==, or also
 * to test guards in the case/casez/casex statements.
 *
 * This pins are assigned as:
 *
 *     0   -- Output (always returns 0 or 1)
 *     1   -- Input
 *     2   -- Input (wildcard input for EQX and EQZ variants)
 */
class NetCaseCmp  : public NetNode {

    public:
      enum kind_t {
	    EEQ, // ===
	    NEQ, // !==
	    WEQ, // ==?
	    WNE, // !=?
	    XEQ, // casex guard tests
	    ZEQ  // casez guard tests
      };

    public:
      explicit NetCaseCmp(NetScope*s, perm_string n, unsigned wid, kind_t eeq);
      ~NetCaseCmp() override;

      unsigned width() const;
	// What kind of case compare?
      inline kind_t kind() const { return kind_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;

    private:
      unsigned width_;
      const kind_t kind_;
};

extern std::ostream& operator << (std::ostream&fd, NetCaseCmp::kind_t that);

/* NOTE: This class should be replaced with the NetLiteral class
 * below, that is more general in that it supports different types of
 * values.
 *
 * This class represents instances of the LPM_CONSTANT device. The
 * node has only outputs and a constant value. The width is available
 * by getting the pin_count(), and the value bits are available one at
 * a time. There is no meaning to the aggregation of bits to form a
 * wide NetConst object, although some targets may have an easier time
 * detecting interesting constructs if they are combined.
 */
class NetConst  : public NetNode {

    public:
      explicit NetConst(NetScope*s, perm_string n, verinum::V v);
      explicit NetConst(NetScope*s, perm_string n, const verinum&val);
      ~NetConst() override;

      inline const verinum&value(void) const { return value_; }
      verinum::V value(unsigned idx) const;
      inline unsigned width() const { return value_.len(); }
      inline bool is_string() const { return value_.is_string(); }

      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*, functor_t*) override;
      virtual void dump_node(std::ostream&, unsigned ind) const override;

    private:
      verinum value_;
};

/*
 * This class represents instances of the LPM_CONSTANT device. The
 * node has only outputs and a constant value. The width is available
 * by getting the pin_count(), and the value bits are available one at
 * a time. There is no meaning to the aggregation of bits to form a
 * wide NetConst object, although some targets may have an easier time
 * detecting interesting constructs if they are combined.
 */
class NetLiteral  : public NetNode {

    public:
	// A read-valued literal.
      explicit NetLiteral(NetScope*s, perm_string n, const verireal&val);
      ~NetLiteral() override;

      static ivl_variable_type_t data_type();

      const verireal& value_real() const;

      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*, functor_t*) override;
      virtual void dump_node(std::ostream&, unsigned ind) const override;

    private:
      verireal real_;
};

/*
 * This class represents all manner of logic gates. Pin 0 is OUTPUT and
 * all the remaining pins are INPUT. The BUFIF[01] gates have the
 * more specific pinout as follows:
 *
 *     bufif<N>
 *       0  -- output
 *       1  -- input data
 *       2  -- enable
 *
 * The pullup and pulldown gates have no inputs at all, and pin0 is
 * the output 1 or 0, depending on the gate type. It is the strength
 * of that value that is important.
 *
 * All these devices process vectors bitwise, so each bit can be
 * logically separated. The exception is the CONCAT gate, which is
 * really an abstract gate that takes the inputs and turns it into a
 * vector of bits.
 */
class NetLogic  : public NetNode {

    public:
      enum TYPE { AND, BUF, BUFIF0, BUFIF1, CMOS, EQUIV, IMPL, NAND, NMOS,
		  NOR, NOT, NOTIF0, NOTIF1, OR, PULLDOWN, PULLUP, RCMOS,
		  RNMOS, RPMOS, PMOS, XNOR, XOR,
		    /* The charge storage of a trireg net (IEEE 1800-2023 6.6.4):
		       one pin on the net; the pin strength is the charge size
		       and the delays are (rise, fall, charge decay). */
		  TRIREG };

      explicit NetLogic(NetScope*s, perm_string n, unsigned pins,
			TYPE t, unsigned wid, bool is_cassign__=false);

      TYPE type() const;
      unsigned width() const;
      bool is_cassign() const;
      bool event_synchronous() const;
      unsigned signed_xz_mask() const { return signed_xz_mask_; }
      void signed_xz_mask(unsigned mask) { signed_xz_mask_ = mask; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*, functor_t*) override;

    private:
      TYPE type_;
      unsigned width_;
      bool is_cassign_;
      bool event_synchronous_;
      unsigned signed_xz_mask_ = 0;
};

/* Mark combinational nodes built while synthesizing a procedural event
   expression. These nodes must preserve every input transition because an
   edge can be significant even when the expression returns to its old value
   within one scheduler time slot. */
extern bool net_expr_event_synchronous(bool enable);
extern bool net_expr_event_synchronous();

/* The root select of the event expression currently being synthesized.
   Only this node may take the direct fixed-select event path. */
extern void net_expr_event_direct_select(const NetESelect*root);
extern const NetESelect* net_expr_event_direct_select();

/*
 * This class represents a structural sign extension. The pin-0 is a
 * vector of the input pin-1 sign-extended. The input is taken to be
 * signed. This generally matches a hardware implementation of
 * replicating the top bit enough times to create the desired output
 * width.
 */
class NetSignExtend  : public NetNode {

    public:
      explicit NetSignExtend(NetScope*s, perm_string n, unsigned wid);
      ~NetSignExtend() override;

      unsigned width() const;

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*, functor_t*) override;

    private:
      unsigned width_;
};

/*
 * This class represents *reduction* logic operators. Certain boolean
 * logic operators have reduction forms which take in a vector and
 * return a single bit that is calculated by applying the logic
 * operation through the width of the input vector. These correspond
 * to reduction unary operators in Verilog.
 */
class NetUReduce  : public NetNode {

    public:
      enum TYPE {NONE, AND, OR, XOR, NAND, NOR, XNOR};

      NetUReduce(NetScope*s, perm_string n, TYPE t, unsigned wid,
                 bool signed_xz = false);

      TYPE type() const;
      unsigned width() const;
      bool signed_xz() const { return signed_xz_; }

      virtual void dump_node(std::ostream&, unsigned ind) const override;
      virtual bool emit_node(struct target_t*) const override;
      virtual void functor_node(Design*, functor_t*) override;

    private:
      TYPE type_;
      unsigned width_;
      bool signed_xz_;
};

/*
 * The UDP is a User Defined Primitive from the Verilog source. Do not
 * expand it out any further than this in the netlist, as this can be
 * used to represent target device primitives.
 *
 * The UDP can be combinational or sequential. The sequential UDP
 * includes the current output in the truth table, and supports edges,
 * whereas the combinational does not and is entirely level sensitive.
 * In any case, pin 0 is an output, and all the remaining pins are
 * inputs.
 *
 * Set_table takes as input a string with one letter per pin. The
 * parser translates the written sequences to one of these. The
 * valid characters are:
 *
 *      0, 1, x  -- The levels
 *      r   -- (01)
 *      R   -- (x1)
 *      f   -- (10)
 *      F   -- (x0)
 *      P   -- (0x)
 *      N   -- (1x)
 *
 * It also takes one of the following glob letters to represent more
 * than one item.
 *
 *      p   -- 01, 0x or x1 // check this with the lexer
 *      n   -- 10, 1x or x0 // check this with the lexer
 *      ?   -- 0, 1, or x
 *      *   -- any edge
 *      +   -- 01 or x1
 *      _   -- 10 or x0  (Note that this is not the output '-'.)
 *      %   -- 0x or 1x
 *
 * SEQUENTIAL
 * These objects have a single bit of memory. The logic table includes
 * an entry for the current value, and allows edges on the inputs. In
 * canonical form, only the entries that generate 0, 1 or - (no change)
 * are listed.
 *
 * COMBINATIONAL
 * The logic table is a map between the input levels and the
 * output. Each input pin can have the value 0, 1 or x and the output
 * can have the values 0 or 1. If the input matches nothing, the
 * output is x. In canonical form, only the entries that generate 0 or
 * 1 are listed.
 *
 */

class NetUDP  : public NetNode {

    public:
      explicit NetUDP(NetScope*s, perm_string n, unsigned pins, PUdp*u);

      virtual bool emit_node(struct target_t*) const override;
      virtual void dump_node(std::ostream&, unsigned ind) const override;

	/* Use these methods to scan the truth table of the
	   device. "first" returns the first item in the table, and
	   "next" returns the next item in the table. The method will
	   return false when the scan is done. */
      bool first(std::string&inp, char&out) const;
      bool next(std::string&inp, char&out) const;
      unsigned rows() const { return udp->tinput.size(); }

      unsigned nin() const { return pin_count()-1; }
      bool is_sequential() const { return udp->sequential; }
      perm_string udp_name() const { return udp->name_; }
      perm_string udp_file() const { return udp->get_file(); }
      unsigned udp_lineno() const { return udp->get_lineno(); }
      char get_initial() const;

      unsigned port_count() const;
      std::string port_name(unsigned idx) const;

    private:
      mutable unsigned table_idx;
      PUdp *udp;
};

enum DelayType { NO_DELAY, ZERO_DELAY, POSSIBLE_DELAY, DEFINITE_DELAY };

/* =========
 * A process is a behavioral-model description. A process is a
 * statement that may be compound. The various statement types may
 * refer to places in a netlist (by pointing to nodes) but is not
 * linked into the netlist. However, elaborating a process may cause
 * special nodes to be created to handle things like events.
 */
class NetProc : public virtual LineInfo {

    public:
      explicit NetProc();
      virtual ~NetProc() override;

      unsigned statement_coverage_ordinal = 0;
      std::unique_ptr<std::vector<unsigned>> enclosing_coverage_ordinals;

	// Find the nexa that are input by the statement. This is used
	// for example by @* to find the inputs to the process for the
	// sensitivity list.
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const;

	// Find the nexa that are set by the statement. Add the output
	// values to the set passed as a parameter.
      virtual void nex_output(NexusSet&);

	// This method is called to emit the statement to the
	// target. The target returns true if OK, false for errors.
      virtual bool emit_proc(struct target_t*) const;

	/* VPI source-statement metadata. A source block may be collapsed
	   away by elaboration; remember it so the target can preserve it. */
      void vpi_source_block(bool flag = true) { vpi_source_block_ = flag; }
      bool is_vpi_source_block() const { return vpi_source_block_; }
      void add_vpi_source_begin_wrapper()
      { vpi_source_begin_wrappers_ += 1; }
      unsigned vpi_source_begin_wrappers() const
      { return vpi_source_begin_wrappers_; }

	/* Source assignment operands kept when lowering splits or rewrites
	   the statement (IEEE 1800-2017 37.62, 2023 37.64). */
      void set_vpi_source_assign(NetAssign_*lval, NetExpr*rval);
      bool has_vpi_source_assign() const
      { return vpi_source_assign_lval_ && vpi_source_assign_rval_; }
      const NetAssign_*vpi_source_assign_lval() const
      { return vpi_source_assign_lval_; }
      const NetExpr*vpi_source_assign_rval() const
      { return vpi_source_assign_rval_; }
      void set_vpi_source_repeat_control(NetExpr*count,
					 const LineInfo&repeat_loc,
					 const LineInfo&event_loc);
      bool has_vpi_source_repeat_control() const
      { return vpi_source_repeat_control_; }
      const NetExpr*vpi_source_repeat_count() const
      { return vpi_source_repeat_count_; }
      const LineInfo&vpi_source_repeat_location() const
      { return vpi_source_repeat_loc_; }
      const LineInfo&vpi_source_event_location() const
      { return vpi_source_event_loc_; }
      void set_vpi_source_wait(NetExpr*condition, NetProc*body);
      bool has_vpi_source_wait() const
      { return vpi_source_wait_condition_ != nullptr; }
      const NetExpr*vpi_source_wait_condition() const
      { return vpi_source_wait_condition_; }
      const NetProc*vpi_source_wait_body() const
      { return vpi_source_wait_body_; }

	// This method is used by the NetFuncDef object to evaluate a
	// constant function at compile time. The loc is the location
	// of the function call, and is used for error messages. The
	// ctx is a map of name to expression. This is for mapping
	// identifiers to values. The function returns true if the
	// processing succeeds, or false otherwise.
      virtual bool evaluate_function(const LineInfo&loc,
				     std::map<perm_string,LocalVar>&ctx) const;

	// This method is called by functors that want to scan a
	// process in search of matchable patterns.
      virtual int match_proc(struct proc_match_t*);

	// Return true if this represents the root of a combinational
	// process. Most process types are not.
      virtual bool is_asynchronous();

	// Return true if this represents the root of a synchronous
	// process. Most process types are not.
      virtual bool is_synchronous();

	// Synthesize as asynchronous logic, and return true on success.
	//
	// nex_map holds the set of nexuses that are driven by this
	// process, nex_out holds the accumulated outputs from this and
	// preceding sequential processes (i.e statements in the same
	// block), enables holds the accumulated clock/gate enables,
	// and bitmasks holds the accumulated masks that flag which bits
	// are unconditionally driven (i.e. driven by every clause in
	// every statement). On output, the values passed in to nex_out,
	// enables, and bitmasks may either be merged with or replaced
	// by the values originating from this process, depending on the
	// type of statement this process represents.
	//
	// The clock/gate enables generated by synthesis operate at a
	// vector level (i.e. they are asserted if any bit(s) in the
	// vector are driven).
      typedef std::vector<bool> mask_t;
      virtual bool synth_async(Design*des, NetScope*scope,
			       NexusSet&nex_map, NetBus&nex_out,
			       NetBus&enables, std::vector<mask_t>&bitmasks);

	// Synthesize as synchronous logic, and return true on success.
	// That means binding the outputs to the data port of a FF, and
	// the event inputs to a FF clock. Only some key NetProc sub-types
	// that have specific meaning in synchronous statements. The
	// remainder reduce to a call to synth_async that connects the
	// output to the Data input of the FF.
	//
	// The nex_map, nex_out, ff_ce, and bitmasks arguments serve
	// the same purpose as in the synth_async method (where ff_ce
	// is equivalent to enables). The events argument is filled
	// in by the NetEvWait implementation of this method with the
	// probes that it does not itself pick off as a clock. These
	// events should be picked off by e.g. condit statements as
	// asynchronous set/reset inputs to the flipflop being generated.
      virtual bool synth_sync(Design*des, NetScope*scope,
			      bool&ff_negedge,
		      NetNet*ff_clock, NetBus&ff_ce,
		      NetBus&ff_aclr,  NetBus&ff_aset,
		      std::vector<verinum>&ff_aset_value,
		      std::vector<bool>&ff_aset_priority,
		      NexusSet&nex_map, NetBus&nex_out,
			      std::vector<mask_t>&bitmasks,
			      const std::vector<NetEvProbe*>&events);

      virtual void dump(std::ostream&, unsigned ind) const;

	// Recursively checks to see if there is delay in this element.
      virtual DelayType delay_type(bool print_delay=false) const;
	// Check to see if the item is synthesizable.
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const;

    protected:
      bool synth_async_block_substatement_(Design*des, NetScope*scope,
					   NexusSet&nex_map,
					   NetBus&nex_out,
					   NetBus&enables,
					   std::vector<mask_t>&bitmasks,
					   NetProc*substmt);
    private:
      friend class NetBlock;
      NetProc*next_;
      bool vpi_source_block_ = false;
      unsigned vpi_source_begin_wrappers_ = 0;
      NetAssign_*vpi_source_assign_lval_ = nullptr;
      NetExpr*vpi_source_assign_rval_ = nullptr;
      NetExpr*vpi_source_repeat_count_ = nullptr;
      bool vpi_source_repeat_control_ = false;
      LineInfo vpi_source_repeat_loc_;
      LineInfo vpi_source_event_loc_;
      NetExpr*vpi_source_wait_condition_ = nullptr;
      NetProc*vpi_source_wait_body_ = nullptr;

    private: // not implemented
      NetProc(const NetProc&);
      NetProc& operator= (const NetProc&);
};

class NetAlloc  : public NetProc {

    public:
      explicit NetAlloc(NetScope*, unsigned lane_slot = 0);
      ~NetAlloc() override;

      const std::string name() const;

      const NetScope* scope() const;
      unsigned lane_slot() const { return lane_slot_; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;
      virtual void dump(std::ostream&, unsigned ind) const override;

    private:
      NetScope*scope_;
      unsigned lane_slot_;
};

/*
 * Procedural assignment is broken into a suite of classes. These
 * classes represent the various aspects of the assignment statement
 * in behavioral code. (The continuous assignment is *not*
 * represented here.)
 *
 * The NetAssignBase carries the common aspects of an assignment,
 * including the r-value. This class has no cares of blocking vs
 * non-blocking, however it carries nearly all the other properties
 * of the assignment statement. It is abstract because it does not
 * differentiate the virtual behaviors.
 *
 * The NetAssign and NetAssignNB classes are the concrete classes that
 * give the assignment its final, precise meaning. These classes fill
 * in the NetProc behaviors.
 *
 * The l-value of the assignment is a collection of NetAssign_
 * objects that are connected to the structural netlist where the
 * assignment has its effect. The NetAssign_ class is not to be
 * derived from.
 *
 * The collection is arranged from lsb up to msb, and represents the
 * concatenation of l-values. The elaborator may collapse some
 * concatenations into a single NetAssign_. The "more" member of the
 * NetAssign_ object points to the next most significant bits of l-value.
 *
 * NOTE: The elaborator will make an effort to match the width of the
 * r-value to the width of the l-value, but targets and functions
 * should know that this is not a guarantee.
 */

class NetAssign_ {

    public:
      explicit NetAssign_(NetAssign_*nest);
      explicit NetAssign_(NetNet*sig);
      ~NetAssign_();

      NetAssign_(const NetAssign_&) = delete;
      NetAssign_& operator=(const NetAssign_&) = delete;

	// Make an owned semantic copy of this complete l-value chain. This is
	// used by expression nodes that can be duplicated after elaboration but
	// must retain the original writable destination (for example a mailbox
	// ref-output argument).
      NetAssign_* dup_lval() const;

	// This is so NetAssign_ objects can be passed to ivl_assert
	// and other macros that call this method.
      std::string get_fileline() const;

	// If this expression exists, then it is used to select a word
	// from an array/memory.
      NetExpr*word();
      const NetExpr*word() const;

      NetScope*scope()const;

      const NetScope* unsafe_task_body_owner() const
	{ return unsafe_task_body_owner_; }

	// Get the base index of the part select, or 0 if there is no
	// part select.
      const NetExpr* get_base() const;
      ivl_select_type_t select_type() const;

      void set_word(NetExpr*);
      NetExpr* release_word() { NetExpr*w = word_; word_ = 0; return w; }
      void set_array_word_prefix(unsigned first, unsigned count)
      { array_word_prefix_ = true; array_word_first_ = first;
        array_word_count_ = count; }
      bool has_array_word_prefix() const { return array_word_prefix_; }
      unsigned array_word_first() const { return array_word_first_; }
      unsigned array_word_count() const { return array_word_count_; }
	// Mark this l-value as an unpacked-array *slice*: a partial index
	// into a multi-dimensional unpacked array (e.g. `m[i]` where m is
	// int[2][3]) that selects a whole sub-array rather than a scalar
	// element. base_word is the flat (canonical) word index of the first
	// element of the slice; slice_type is the sub-array type the slice
	// presents to the r-value (int[3] in the example). Used for
	// assignment-pattern stores into a slice (IEEE 1800-2017 7.6/10.9).
      void set_array_slice(NetExpr*base_word, ivl_type_t slice_type);
      bool is_array_slice() const { return slice_type_ != nullptr; }
	// A multidimensional indexed slice keeps this coordinate separate
	// from word(), which sums only the checked ordinary indices.
      void set_array_slice_projection(NetExpr*coordinate, unsigned long stride,
				      unsigned long dimension_width);
      const NetExpr* array_slice_coordinate() const { return slice_coordinate_; }
      unsigned long array_slice_stride() const { return slice_stride_; }
      unsigned long array_slice_dimension_width() const { return slice_dim_width_; }
	// Set a part select expression for the l-value vector. Note
	// that the expression calculates a CANONICAL bit address.
      void set_part(NetExpr* loff, unsigned wid,
                    ivl_select_type_t = IVL_SEL_OTHER);
      void set_source_select(NetExpr*sel, bool is_bit,
                             ivl_select_type_t sel_type = IVL_SEL_OTHER);
      const NetExpr* source_select() const { return source_select_; }
      bool source_select_is_bit() const { return source_select_is_bit_; }
      ivl_select_type_t source_select_type() const { return source_select_type_; }
	// Set a part select expression for the l-value vector. Note
	// that the expression calculates a CANONICAL bit address.
	// The part select has a specific type and the width of the select will
	// be that of the type.
      void set_part(NetExpr *loff, ivl_type_t data_type);
      void set_part_carrier(uint64_t off, unsigned wid)
      { part_carrier_off_ = off; part_carrier_wid_ = wid; }
      bool has_part_carrier() const { return part_carrier_wid_ != 0; }
      uint64_t part_carrier_off() const { return part_carrier_off_; }
      unsigned part_carrier_width() const { return part_carrier_wid_; }
      void set_dynamic_part_carrier(NetExpr*base, unsigned wid);
      bool has_dynamic_part_carrier() const
      { return dynamic_part_carrier_ != nullptr; }
      const NetExpr* dynamic_part_carrier() const
      { return dynamic_part_carrier_; }
      void collect_dynamic_selectors(std::vector<const NetExpr*>&) const;
      size_t replace_dynamic_selectors(const std::vector<NetNet*>&,
                                       size_t offset = 0);
	// Set the member or property name if the signal type is a
	// class.
      void set_property(const perm_string&name, unsigned int idx);
      inline int get_property_idx(void) const { return member_idx_; }

	// Determine if the assigned object is signed or unsigned.
	// This is used when determining the expression type for
	// a compressed assignment statement.
      bool get_signed() const { return signed_; }
      void set_signed(bool flag) { signed_ = flag; }

	// Get the width of the r-value that this node expects. This
	// method accounts for the presence of the mux, so it is not
	// necessarily the same as the pin_count().
      unsigned lwidth() const;
      ivl_variable_type_t expr_type() const;

	// Get the expression type of the l-value. This may be
	// different from the type of the contained signal if for
	// example a darray is indexed.
      ivl_type_t net_type() const;

	// Return the type of this ONE l-value node, even when it is linked
	// into a concatenation through more. net_type() deliberately returns
	// nil for a concatenation head; streaming-unpack lowering needs the
	// exact type of every member so dynamically-sized targets are not
	// mistaken for one-bit packed values.
      ivl_type_t lval_type() const;

      void set_stream_range(ivl_stream_range_t kind, NetExpr*first,
                            NetExpr*second);
      ivl_stream_range_t stream_range() const { return stream_range_; }
      const NetExpr* stream_range_first() const { return stream_range_first_; }
      const NetExpr* stream_range_second() const { return stream_range_second_; }

	// Get the name of the underlying object.
      perm_string name() const;

      NetNet* sig() const;
      inline const NetAssign_* nest() const { return nest_; }

      // A direct member of a statically bound interface port is backed by a
      // real signal in the bound interface-instance scope during synthesis.
      bool is_interface_member() const;
      NetNet* resolve_interface_member_signal() const;
      static const std::set<const NetAssign_*>& interface_member_lvals();

      // Force/release targets are temporary overrides, not permanent
      // procedural drivers. Mark the complete nested l-value chain so
      // continuous-driver conflict analysis can distinguish them.
      void mark_force_lval();
      bool is_force_lval() const { return force_lval_; }

	// A synchronous synthesis pass may represent one run-time-selected
	// whole-word array write by a compact structural array port. The token
	// is the synthetic process output used by the ordinary condition/enable
	// machinery; the port is filled in when the assignment is lowered.
      NetNet* synth_array_write_token();
      bool has_synth_array_write_token() const
	{ return synth_array_write_token_ != nullptr; }
      NetArrayDq* synth_array_write_port() const;
      void synth_array_write_port(NetArrayDq*port);

	// Mark that the synthesizer has worked with this l-value, so
	// when it is released, the l-value signal should be turned
	// into a wire.
      void turn_sig_to_wire_on_release();

	// It is possible that l-values can have *inputs*, as well as
	// being outputs. For example foo[idx] = ... is the l-value
	// (NetAssign_ object) with a foo l-value and the input
	// expression idx.
      NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                          bool nested_func = false) const;

	// Figuring out nex_output to process ultimately comes down to
	// this method.
      void nex_output(NexusSet&);

	// This pointer is for keeping simple lists.
      NetAssign_* more;

      void dump_lval(std::ostream&o) const;

    private:
	// Nested l-value. If this is set, sig_ must NOT be set!
      NetAssign_*nest_;
      NetNet *sig_;
      const NetScope*unsafe_task_body_owner_ = nullptr;
	// Memory word index
      NetExpr*word_;
      bool array_word_prefix_ = false;
      unsigned array_word_first_ = 0;
      unsigned array_word_count_ = 0;
	// member/property if signal is a class.
      perm_string member_;
      int member_idx_ = -1;

      bool signed_;
      bool force_lval_ = false;
      bool turn_sig_to_wire_on_release_;
	// These are synthesis-only carriers. They are scope/design owned and
	// deliberately survive deletion of the behavioral assignment.
      NetNet*synth_array_write_token_ = nullptr;
      NetArrayDq*synth_array_write_port_ = nullptr;
	// indexed part select base
      NetExpr*base_;
      NetExpr*source_select_ = nullptr;
      bool source_select_is_bit_ = false;
      ivl_select_type_t source_select_type_ = IVL_SEL_OTHER;
      unsigned lwid_;
      ivl_select_type_t sel_type_;
      ivl_type_t part_data_type_ = nullptr;
      uint64_t part_carrier_off_ = 0;
      unsigned part_carrier_wid_ = 0;
      NetExpr*dynamic_part_carrier_ = nullptr;
	// Non-null when this l-value is an unpacked-array slice (partial
	// index). Holds the sub-array type the slice presents; word_ holds
	// the flat base word index. See set_array_slice().
      ivl_type_t slice_type_ = nullptr;
      NetExpr*slice_coordinate_ = nullptr;
      unsigned long slice_stride_ = 0;
      unsigned long slice_dim_width_ = 0;
      ivl_stream_range_t stream_range_ = IVL_STREAM_RANGE_NONE;
      NetExpr*stream_range_first_ = nullptr;
      NetExpr*stream_range_second_ = nullptr;
};

class NetAssignBase : public NetProc {

    public:
      NetAssignBase(NetAssign_*lv, NetExpr*rv);
      virtual ~NetAssignBase() override =0;

	// This is the (procedural) value that is to be assigned when
	// the assignment is executed.
      NetExpr*rval();
      const NetExpr*rval() const;

      void set_rval(NetExpr*);

      // Shared, assignment-sized value cache for an executing procedural
      // continuous assignment and its static RHS reevaluation process.
      void set_proc_cont_previous(NetNet*);
      const NetNet* proc_cont_previous() const { return proc_cont_previous_; }

      NetAssign_* l_val(unsigned);
      const NetAssign_* l_val(unsigned) const;
      unsigned l_val_count() const;

      void set_delay(NetExpr*);
      const NetExpr* get_delay() const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&o) override;


	// This returns the total width of the accumulated l-value. It
	// accounts for any grouping of NetAssign_ objects that might happen.
      unsigned lwidth() const;

      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;

	// This dumps all the lval structures.
      void dump_lval(std::ostream&) const;
      virtual void dump(std::ostream&, unsigned ind) const override;

    protected:
        // Replace the r-value without deleting either expression. This is for
        // derived-class lowering passes that must temporarily substitute an
        // equivalent expression while preserving the behavioral IR.
      NetExpr* exchange_rval(NetExpr*);

    private:
      NetAssign_*lval_;
      NetExpr   *rval_;
      NetExpr   *delay_;
      NetNet*proc_cont_previous_ = nullptr;
};

class NetAssign : public NetAssignBase {

    public:
      explicit NetAssign(NetAssign_*lv, NetExpr*rv);
      explicit NetAssign(NetAssign_*lv, char op, NetExpr*rv);
      ~NetAssign() override;

      bool is_asynchronous() override;

      inline char assign_operator(void) const { return op_; }

      // The VVP target needs this after associative compound assignments expand.
      void set_assoc_rmw(bool flag = true) { assoc_rmw_ = flag; }
      bool assoc_rmw() const { return assoc_rmw_; }

      // Elaboration marks compiler-generated, immutable blocking snapshots
      // whose per-iteration value may be used while lowering the enclosing
      // synthesized block. User assignments never receive this marker.
      void synth_generated_snapshot(bool flag = true)
      { synth_generated_snapshot_ = flag; }
      bool has_synth_generated_snapshot() const
      { return synth_generated_snapshot_; }

      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual int match_proc(struct proc_match_t*) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      void eval_func_lval_op_real_(const LineInfo&loc, verireal&lv, const verireal&rv) const;
      void eval_func_lval_op_(const LineInfo&loc, verinum&lv, const verinum&rv) const;
      bool eval_func_lval_(const LineInfo&loc, std::map<perm_string,LocalVar>&ctx,
			   const NetAssign_*lval, NetExpr*rval_result) const;

      char op_;
      bool assoc_rmw_ = false;
      bool synth_generated_snapshot_ = false;
};

class NetAssignNB  : public NetAssignBase {
    public:
      struct RepeatControl {
	    LineInfo repeat_loc;
	    LineInfo event_loc;
	    std::unique_ptr<NetExpr> optimized_count;
      };

      explicit NetAssignNB(NetAssign_*lv, NetExpr*rv, NetEvWait*ev,
                           NetExpr*cnt);
      ~NetAssignNB() override;

      void set_clocking_drive(bool flag = true)
      { clocking_drive_ = flag; }
      bool is_clocking_drive() const { return clocking_drive_; }


      bool synth_async(Design*des, NetScope*scope,
                       NexusSet&nex_map, NetBus&nex_out,
                       NetBus&enables, std::vector<mask_t>&bitmasks) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual int match_proc(struct proc_match_t*) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

      unsigned nevents() const;
      const NetEvent*event(unsigned) const;
      const NetExpr* get_count() const;

      void set_repeat_control(std::unique_ptr<RepeatControl> control);
      const RepeatControl* repeat_control() const { return repeat_control_.get(); }
      const NetExpr* source_repeat_count() const;

    private:
      NetEvWait*event_;
      NetExpr*count_;
      std::unique_ptr<RepeatControl> repeat_control_;
      bool clocking_drive_ = false;
};

/*
 * A block is stuff like begin-end blocks, that contain an ordered
 * list of NetProc statements.
 *
 * NOTE: The emit method calls the target->proc_block function but
 * does not recurse. It is up to the target-supplied proc_block
 * function to call emit_recurse.
 */
class NetBlock  : public NetProc {

    public:
      enum Type { SEQU, PARA, PARA_JOIN_ANY, PARA_JOIN_NONE };
      enum class ExpectAction { None, Block, Null };

      NetBlock(Type t, NetScope*subscope);
      ~NetBlock() override;

      Type type() const    { return type_; }
      NetScope* subscope() const { return subscope_; }
      void automatic_task_call(const NetScope*scope) { automatic_task_call_ = scope; }
	// A synthetic sequential wrapper whose completion block must be skipped
	// when the named fork activation it follows is cancelled by `disable'.
      void block_event_scope(NetScope*scope) { block_event_scope_ = scope; }
      NetScope* block_event_scope() const { return block_event_scope_; }
      void add_call_external(NexusSet&out, const NexusSet&in) const;
      void randsequence_block(ivl_randsequence_block_t kind)
      { randsequence_block_ = kind; }
      ivl_randsequence_block_t randsequence_block() const
      { return randsequence_block_; }

      void expect_action(ExpectAction kind) { expect_action_ = kind; }
      ExpectAction expect_action() const { return expect_action_; }

      void expect_dispatch(const NetProc*stmt, bool pass_guard, bool else_guard,
			   perm_string label)
      {
	    expect_dispatch_ = stmt;
	    expect_pass_guard_ = pass_guard;
	    expect_else_guard_ = else_guard;
	    expect_label_ = label;
      }
      const NetProc* expect_dispatch() const { return expect_dispatch_; }
      bool expect_pass_guard() const { return expect_pass_guard_; }
      bool expect_else_guard() const { return expect_else_guard_; }
      perm_string expect_label() const { return expect_label_; }

      struct ExpectSpecEvent {
	    int edge = 0;
	    NetExpr*expr = nullptr;
	    NetExpr*guard = nullptr;
      };
      void expect_spec(NetExpr*expr, std::vector<ExpectSpecEvent> clocks)
      {
	    expect_spec_expr_ = expr;
	    expect_spec_clocks_ = std::move(clocks);
      }
      const NetExpr* expect_spec_expr() const { return expect_spec_expr_; }
      unsigned expect_spec_clock_count() const
      { return expect_spec_clocks_.size(); }
      int expect_spec_clock_edge(unsigned idx) const
      { return expect_spec_clocks_[idx].edge; }
      const NetExpr* expect_spec_clock_expr(unsigned idx) const
      { return expect_spec_clocks_[idx].expr; }
      const NetExpr* expect_spec_clock_guard(unsigned idx) const
      { return expect_spec_clocks_[idx].guard; }

	// A lexical or frame wrapper for an expect or its source action.
      void vpi_source_stmt(const NetProc*stmt) { vpi_source_stmt_ = stmt; }
      const NetProc* vpi_source_stmt() const { return vpi_source_stmt_; }

	// IEEE 1800-2017 16.17: this block is the lowered form of a
	// procedural `expect' statement; VPI reports vpiExpectStmt.
      void set_expect_stmt() { expect_stmt_ = true; }
      bool is_expect_stmt() const { return expect_stmt_; }

	// IEEE 1800-2017/2023 37.63/37.65: this wrapper block is the
	// lowered form of a source @ event control. Keep the original body
	// so the target can expose the source vpiEventControl body relation.
      void set_source_event_control(NetProc*body)
      { source_event_control_ = true; source_event_body_ = body; }
      bool is_source_event_control() const { return source_event_control_; }
      NetProc* source_event_body() const { return source_event_body_; }

      void append(NetProc*);
      void prepend(NetProc*);

      const NetProc*proc_first() const;
      const NetProc*proc_next(const NetProc*cur) const;

      bool evaluate_function(const LineInfo&loc,
                             std::map<perm_string,LocalVar>&ctx) const override;

	// synthesize as asynchronous logic, and return true.
      bool synth_async(Design*des, NetScope*scope,
                       NexusSet&nex_map, NetBus&nex_out,
                       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      bool synth_sync(Design*des, NetScope*scope,
		      bool&ff_negedge,
		      NetNet*ff_clk, NetBus&ff_ce,
		      NetBus&ff_aclr,NetBus&ff_aset,
		      std::vector<verinum>&ff_aset_value,
		      std::vector<bool>&ff_aset_priority,
		      NexusSet&nex_map, NetBus&nex_out,
		      std::vector<mask_t>&bitmasks,
		      const std::vector<NetEvProbe*>&events) override;

	// This version of emit_recurse scans all the statements of
	// the begin-end block sequentially. It is typically of use
	// for sequential blocks.
      void emit_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual int match_proc(struct proc_match_t*) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      const Type type_;
      NetScope*subscope_;
      const NetScope*automatic_task_call_ = nullptr;
      NetScope*block_event_scope_ = nullptr;
      ivl_randsequence_block_t randsequence_block_;
      bool expect_stmt_ = false;
      bool source_event_control_ = false;
      NetProc*source_event_body_ = nullptr;
      ExpectAction expect_action_ = ExpectAction::None;
      bool expect_pass_guard_ = false;
      bool expect_else_guard_ = false;
      perm_string expect_label_;
      const NetProc*expect_dispatch_ = nullptr;
      NetExpr*expect_spec_expr_ = nullptr;
      std::vector<ExpectSpecEvent> expect_spec_clocks_;
      const NetProc*vpi_source_stmt_ = nullptr;

      NetProc*last_;
};

class NetBreak : public NetProc {
    public:
      explicit NetBreak(ivl_flow_control_t kind = IVL_FLOW_LOOP_BREAK)
      : kind_(kind) { }
      ivl_flow_control_t flow_control() const { return kind_; }
      virtual NexusSet* nex_input(bool rem_out = true,
				  bool always_sens = false,
				  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool emit_proc(struct target_t*) const override;
      bool evaluate_function(const LineInfo &loc,
			     std::map<perm_string,LocalVar> &ctx) const final;

    private:
      ivl_flow_control_t kind_;
};

/*
 * A CASE statement in the Verilog source leads, eventually, to one of
 * these. This is different from a simple conditional because of the
 * way the comparisons are performed. Also, it is likely that the
 * target may be able to optimize differently.
 *
 * Case statements can have unique, unique0, or priority attached to
 * them. If not otherwise adorned, it is QBASIC.
 *
 * Case can be one of three types:
 *    EQ  -- All bits must exactly match
 *    EQZ -- z bits are don't care
 *    EQX -- x and z bits are don't care.
 */
class NetCase  : public NetProc {

    public:
      enum TYPE { EQ, EQX, EQZ };

      NetCase(ivl_case_quality_t q, TYPE c, NetExpr*ex, unsigned cnt,
              bool quality_if = false);
      ~NetCase() override;

      void set_case(unsigned idx, NetExpr*ex, NetProc*st, unsigned group);

      void prune();

      inline ivl_case_quality_t case_quality() const { return quality_; }
      inline bool is_quality_if() const { return quality_if_; }
      TYPE type() const;
      const NetExpr*expr() const { return expr_; }
      inline unsigned nitems() const { return items_.size(); }

      inline const NetExpr*expr(unsigned idx) const { return items_[idx].guard;}
      inline const NetProc*stat(unsigned idx) const { return items_[idx].statement; }
      inline unsigned group(unsigned idx) const { return items_[idx].group; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&out) override;

      bool synth_async(Design*des, NetScope*scope,
                       NexusSet&nex_map, NetBus&nex_out,
                       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      bool evaluate_function_vect_(const LineInfo&loc,
				   std::map<perm_string,LocalVar>&ctx) const;
      bool evaluate_function_real_(const LineInfo&loc,
				   std::map<perm_string,LocalVar>&ctx) const;

      bool synth_async_casez_(Design*des, NetScope*scope,
			      NexusSet&nex_map, NetBus&nex_out,
			      NetBus&enables, std::vector<mask_t>&bitmasks);

      ivl_case_quality_t quality_;
      TYPE type_;
      bool quality_if_;

      struct Item {
	    inline Item() : guard(0), statement(0), group(0) { }
	    NetExpr*guard;
	    NetProc*statement;
	    unsigned group;
      };

      NetExpr* expr_;
      std::vector<Item>items_;
};

/*
 * The cassign statement causes the r-val net to be forced onto the
 * l-val reg when it is executed. The code generator is expected to
 * know what that means.
 */
class NetCAssign  : public NetAssignBase {

    public:
      explicit NetCAssign(NetAssign_*lv, NetExpr*rv, NetExpr*link_rv = 0);
      ~NetCAssign() override;

      const NetExpr* cassign_link_rval() const;

      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetExpr*cassign_link_rval_;

    private: // not implemented
      NetCAssign(const NetCAssign&);
      NetCAssign& operator= (const NetCAssign&);
};


/*
 * A condit represents a conditional. It has an expression to test,
 * and a pair of statements to select from. If the original statement
 * has empty clauses, then the NetProc for it will be a null pointer.
 */
class NetCondit  : public NetProc {

    public:
      explicit NetCondit(NetExpr*ex, NetProc*i, NetProc*e, bool folded = false);
      ~NetCondit() override;

      const NetExpr*expr() const;
      NetExpr*expr();

      void set_source_if(ivl_if_kind_t kind, const NetExpr*expr = nullptr,
			 std::unique_ptr<NetExpr> owner = nullptr);
      ivl_if_kind_t source_if_kind() const { return source_if_kind_; }
      const NetExpr*source_expr() const { return source_expr_; }
      bool is_folded() const { return folded_; }

      NetProc* if_clause();
      NetProc* else_clause();
      void set_else_clause_borrowed(NetProc*);
      const NetProc* if_clause() const;
      const NetProc* else_clause() const;
	// Transfer the if-clause without deleting it. Synthesis uses this to
	// apply a temporary conditional guard to a shared unrolled-loop body.
      NetProc* release_if_clause();

	/* Preserve the source provenance of immediate assertion conditionals.
	 * Their action blocks are observable verification behavior even when
	 * they contain only assignments, so targets must not treat them as
	 * ordinary side-effect-free control flow. */
      void immediate_assertion(bool flag = true)
	{ immediate_assertion_ = flag; }
      bool is_immediate_assertion() const
	{ return immediate_assertion_; }

	// Replace the condition expression.
      void set_expr(NetExpr*ex);

      bool emit_recurse_if(struct target_t*) const;
      bool emit_recurse_else(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&o) override;

      bool synth_async(Design*des, NetScope*scope,
                       NexusSet&nex_map, NetBus&nex_out,
                       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      bool synth_sync(Design*des, NetScope*scope,
                      bool&ff_negedge,
                      NetNet*ff_clk, NetBus&ff_ce,
                      NetBus&ff_aclr,NetBus&ff_aset,
                      std::vector<verinum>&ff_aset_value,
                      std::vector<bool>&ff_aset_priority,
                      NexusSet&nex_map, NetBus&nex_out,
                      std::vector<mask_t>&bitmasks,
                      const std::vector<NetEvProbe*>&events) override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual int match_proc(struct proc_match_t*) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetExpr* expr_;
      NetProc*if_;
      NetProc*else_;
      bool owns_else_;
      bool immediate_assertion_;
      bool folded_;
      ivl_if_kind_t source_if_kind_ = IVL_IF_NONE;
	// The source expression can be part of the execution predicate's tree.
      const NetExpr*source_expr_ = nullptr;
      std::unique_ptr<NetExpr> source_owner_;
};

class NetContinue : public NetProc {
    public:
      virtual NexusSet* nex_input(bool rem_out = true,
				  bool always_sens = false,
				  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool emit_proc(struct target_t*) const override;
      bool evaluate_function(const LineInfo &loc,
			     std::map<perm_string,LocalVar> &ctx) const final;
};

/*
 * This represents the analog contribution statement. The l-val is a
 * branch expression, and the r-value is an arbitrary expression that
 * may include branches and real values.
 */
class NetContribution : public NetProc {

    public:
      explicit NetContribution(NetEAccess*lval, NetExpr*rval);
      ~NetContribution() override;

      const NetEAccess* lval() const;
      const NetExpr* rval() const;

      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;

    private:
      NetEAccess*lval_;
      NetExpr*rval_;
};

/*
 * The procedural deassign statement (the opposite of assign) releases
 * any assign expressions attached to the bits of the reg. The
 * lval is the expression of the "deassign <expr>;" statement with the
 * expr elaborated to a net.
 */
class NetDeassign : public NetAssignBase {

    public:
      explicit NetDeassign(NetAssign_*l);
      ~NetDeassign() override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private: // not implemented
      NetDeassign(const NetDeassign&);
      NetDeassign& operator= (const NetDeassign&);
};

/*
 * This node represents the behavioral disable statement. The Verilog
 * source that produces it looks like:
 *
 *          disable <scope>;
 *
 * Where the scope is a named block or a task. It cannot be a module
 * instance scope because module instances cannot be disabled.
 */
class NetDisable  : public NetProc {

    public:
      explicit NetDisable(NetScope*tgt, bool flow_control = false);
      ~NetDisable() override;

      const NetScope*target() const;
      bool flow_control() const { return flow_control_; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetScope*target_;
       // If false all threads in the target_ scope are disabled. If true only
       // the closest thread in thread hierarchy of the target_ scope is
       // disabled. The latter is used to implement flow control statements like
       // `return`.
      bool flow_control_;

    private: // not implemented
      NetDisable(const NetDisable&);
      NetDisable& operator= (const NetDisable&);
};

/*
 * The do/while statement is a condition that is tested at the end of
 * each iteration, and a statement (a NetProc) that is executed once and
 * then again as long as the condition is true.
 */
class NetDoWhile  : public NetProc {

    public:
      NetDoWhile(NetExpr*c, NetProc*p)
      : cond_(c), proc_(p) { }
      ~NetDoWhile() override;

      const NetExpr*expr() const { return cond_; }

      void emit_proc_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetExpr* cond_;
      NetProc*proc_;
};

/*
 * A NetEvent is an object that represents an event object, that is
 * objects declared like so in Verilog:
 *
 *        event foo;
 *
 * Once an object of this type exists, behavioral code can wait on the
 * event or trigger the event. Event waits refer to this object, as do
 * the event trigger statements. The NetEvent class may have a name and
 * a scope. The name is a simple name (no hierarchy) and the scope is
 * the NetScope that contains the object. The scope member is written
 * by the NetScope object when the NetEvent is stored.
 *
 * The NetEvWait class represents a thread wait for an event. When
 * this statement is executed, it starts waiting on the
 * event. Conceptually, it puts itself on the event list for the
 * referenced event. When the event is triggered, the wait ends its
 * block and starts the associated statement.
 *
 * The NetEvTrig class represents trigger statements. Executing this
 * statement causes the referenced event to be triggered, which in
 * turn awakens the waiting threads. Each NetEvTrig object references
 * exactly one event object.
 *
 * The NetEvNBTrig class represents non-blocking trigger statements.
 * Executing this statement causes the referenced event to be triggered
 * at some time in the future, which in turn awakens the waiting threads.
 * Each NetEvNBTrig object references exactly one event object.
 *
 * The NetEvProbe class is the structural equivalent of the NetEvTrig,
 * in that it is a node and watches bit values that it receives. It
 * checks for edges then if appropriate triggers the associated
 * NetEvent. Each NetEvProbe references exactly one event object, and
 * the NetEvent objects have a list of NetEvProbe objects that
 * reference it.
 */
class NetEvent : public LineInfo {

      friend class NetScope;
      friend class NetEvProbe;
      friend class NetEvTrig;
      friend class NetEvNBTrig;
      friend class NetEvWait;
      friend class NetEEvent;

    public:
	// The name of the event is the basename, and should not
	// include the scope. Also, the name passed here should be
	// perm-allocated.
      explicit NetEvent (perm_string n);
      ~NetEvent() override;

      perm_string name() const;

      bool is_declared_event() const { return is_declared_event_; }
      void set_declared_event() { is_declared_event_ = true; }
      bool is_sequence_endpoint() const { return sequence_endpoint_; }
      void validate_sva_disable_clock(Design*des, NetScope*scope,
				      const LineInfo&use) const;
      void set_sequence_endpoint(bool clocked)
      {
	    sequence_endpoint_ = true;
	    sequence_endpoint_clocked_ = clocked;
      }

	// An ANSI event port is a handle to the connected event. Keep the formal
	// NetEvent for its scope and lexical declaration, while all HDL references
	// resolve through this alias to the actual synchronization object. The
	// alias retains the actual until the formal is destroyed.
	void set_alias(NetEvent*event);
      NetEvent* canonical_event();
      const NetEvent* canonical_event() const;

      unsigned lexical_pos() const { return lexical_pos_; }
      void lexical_pos(unsigned lp) { lexical_pos_ = lp; }

      bool local_flag() const { return local_flag_; }
      void local_flag(bool f) { local_flag_ = f; }

      ivl_lifetime_t lifetime_override() const { return lifetime_override_; }
      void lifetime_override(ivl_lifetime_t val) { lifetime_override_ = val; }

	// A non-static class `event` property is per-instance: each object
	// owns its own runtime event. Such events are flagged here and
	// carry a design-global unique slot used by the runtime object to
	// key its per-instance event storage (IEEE 1800-2017 15.5).
      bool is_class_event() const { return is_class_event_; }
      void set_class_event() { is_class_event_ = true; }
      unsigned obj_slot();

	// An unpacked array of named events (IEEE 1800-2017 6.20, e.g.
	// `event arr[3];`) is elaborated as ONE NetEvent flagged here,
	// carrying the declared bounds plus a contiguous run of
	// design-global slots (one per element) used by the runtime to
	// key a global per-slot event table. Each element behaves as its
	// own independent named event; there is no runtime object backing
	// the group NetEvent itself. Multi-dimensional event arrays are
	// out of scope and are rejected before this is ever set.
      bool is_event_array() const { return is_event_array_; }
      void set_event_array(long msb, long lsb, unsigned count);
      unsigned array_count() const { return array_count_; }
      unsigned array_base_slot() const { return array_base_slot_; }
      long array_msb() const { return array_msb_; }
      long array_lsb() const { return array_lsb_; }
	// Map a user index to a 0-based element offset. Returns false
	// (leaving word unset) if index is out of the declared bounds.
      bool array_index_to_word(long index, unsigned&word) const;

	// Get information about probes connected to me.
      unsigned nprobe() const;
      NetEvProbe* probe(unsigned);
      const NetEvProbe* probe(unsigned) const;

	// Return the number of NetEvWait nodes that reference me.
      unsigned nwait() const;
      unsigned ntrig() const;
      unsigned nnb_trig() const;
      unsigned nexpr() const;

      NetScope* scope();
      const NetScope* scope() const;

      void nex_output(NexusSet&);

	// Locate the first event that matches my behavior and
	// monitors the same signals.
      void find_similar_event(std::list<NetEvent*>&);

	// This method replaces pointers to me with pointers to
	// that. It is typically used to replace similar events
	// located by the find_similar_event method.
      void replace_event(NetEvent*that);

    private:
	// This returns a nexus set if it represents possibly
	// asynchronous inputs, otherwise 0.
      NexusSet*nex_async_();
      void release_alias_();

    private:
      perm_string name_;
      unsigned lexical_pos_;
      bool local_flag_;
      ivl_lifetime_t lifetime_override_;
      bool is_declared_event_ = false;
      bool sequence_endpoint_ = false;
      bool sequence_endpoint_clocked_ = false;
	// Null for an ordinary event; otherwise points at the event handle
	// passed through an ANSI event port.
      NetEvent* alias_ = nullptr;
	// Number of formal event handles that retain this actual event.
      unsigned aliasref_;

	// Per-instance class event support (see is_class_event()).
      bool is_class_event_ = false;
      unsigned obj_slot_ = 0;
      bool obj_slot_set_ = false;

	// Named-event array support (see is_event_array()).
      bool is_event_array_ = false;
      long array_msb_ = 0;
      long array_lsb_ = 0;
      unsigned array_count_ = 0;
      unsigned array_base_slot_ = 0;

	// The NetScope class uses these to list the events.
      NetScope*scope_;
      NetEvent*snext_;

	// Use these methods to list the probes attached to me.
      NetEvProbe*probes_;

	// Use these methods to list the triggers attached to me.
      NetEvTrig* trig_;

	// Use these methods to list the non-blocking triggers attached to me.
      NetEvNBTrig* nb_trig_;

	// Use This member to count references by NetEvWait objects.
      unsigned waitref_;
      struct wcell_ {
	    NetEvWait*obj;
	    struct wcell_*next;
      };
      struct wcell_ *wlist_;

	// expression references, ala. task/funcs
      unsigned exprref_;

    private: // not implemented
      NetEvent(const NetEvent&);
      NetEvent& operator= (const NetEvent&);
};

class NetEvTrig  : public NetProc {

      friend class NetEvent;

    public:
      explicit NetEvTrig(NetEvent*tgt);
      ~NetEvTrig() override;

      const NetEvent*event() const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetEvent*event_;
	// This is used to place me in the NetEvents lists of triggers.
      NetEvTrig*enext_;
};

class NetEvNBTrig  : public NetProc {

      friend class NetEvent;

    public:
      explicit NetEvNBTrig(NetEvent*tgt, NetExpr*dly);
      ~NetEvNBTrig() override;

      const NetExpr*delay() const;
      const NetEvent*event() const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetEvent*event_;
      NetExpr*dly_;
	// This is used to place me in the NetEvents lists of triggers.
      NetEvNBTrig*enext_;
};

/*
 * Trigger a per-instance class event (IEEE 1800-2017 15.5.1):
 * `->obj.ev` or the nonblocking `->>obj.ev`. Unlike NetEvTrig this does
 * not reference a static NetEvent; it evaluates an object-handle
 * expression at run time and triggers that object's private event
 * identified by a design-global slot.
 */
class NetEvTrigObj : public NetProc {

    public:
      explicit NetEvTrigObj(NetExpr*obj, unsigned slot, bool nb, NetExpr*dly,
                            bool event_handle = false);
      ~NetEvTrigObj() override;
      bool is_event_handle() const { return event_handle_; }

      const NetExpr*obj() const { return obj_; }
      unsigned slot() const { return slot_; }
      bool is_nb() const { return nb_; }
      const NetExpr*delay() const { return dly_; }

      bool emit_proc(struct target_t*) const override;
      void dump(std::ostream&, unsigned ind) const override;

    private:
      NetExpr*obj_;
      unsigned slot_;
      bool nb_;
      bool event_handle_;
      NetExpr*dly_;
};

/*
 * Wait on a per-instance class event (IEEE 1800-2017 15.5): `@(obj.ev)`.
 * Evaluates an object-handle expression at run time and waits on that
 * object's private event identified by a design-global slot.
 */
class NetEvWaitObj : public NetProc {

    public:
      explicit NetEvWaitObj(NetExpr*obj, unsigned slot,
                            bool event_handle = false);
      ~NetEvWaitObj() override;
      bool is_event_handle() const { return event_handle_; }

      const NetExpr*obj() const { return obj_; }
      unsigned slot() const { return slot_; }
	/* True for an explicit procedural `@` event control. */
      bool is_source_event_control() const { return source_event_control_; }
      void set_source_event_control() { source_event_control_ = true; }

      NetProc*statement() { return statement_; }
      const NetProc*statement() const { return statement_; }
      void set_statement(NetProc*s) { statement_ = s; }

      bool emit_proc(struct target_t*) const override;
      bool emit_recurse(struct target_t*) const;
      void dump(std::ostream&, unsigned ind) const override;
      DelayType delay_type(bool print_delay=false) const override;

    private:
      NetExpr*obj_;
      unsigned slot_;
      bool event_handle_;
      bool source_event_control_ = false;
      NetProc*statement_ = nullptr;
};

/*
 * Trigger an element of a named-event array (IEEE 1800-2017 6.20):
 * `->arr[i]` or the nonblocking `->>arr[i]`. Unlike NetEvTrig this does
 * not target a single static event; it evaluates an index expression at
 * run time and triggers the array element identified by the array's
 * design-global base slot plus that index (IEEE 1800-2017 6.20: each
 * element of an unpacked array of events is its own independent named
 * event).
 */
class NetEvTrigArr : public NetProc {

    public:
      explicit NetEvTrigArr(NetEvent*ev, NetExpr*idx, bool nb, NetExpr*dly);
      ~NetEvTrigArr() override;

      const NetEvent*event() const { return event_; }
      const NetExpr*index() const { return index_; }
      bool is_nb() const { return nb_; }
      const NetExpr*delay() const { return dly_; }

      bool emit_proc(struct target_t*) const override;
      void dump(std::ostream&, unsigned ind) const override;

    private:
      NetEvent*event_;
      NetExpr*index_;
      bool nb_;
      NetExpr*dly_;
};

/*
 * Wait on an element of a named-event array (IEEE 1800-2017 6.20):
 * `@(arr[i])`. Evaluates an index expression at run time and waits on
 * the array element identified by the array's design-global base slot
 * plus that index.
 */
class NetEvWaitArr : public NetProc {

    public:
      explicit NetEvWaitArr(NetEvent*ev, NetExpr*idx);
      ~NetEvWaitArr() override;

      const NetEvent*event() const { return event_; }
      const NetExpr*index() const { return index_; }
	/* True for an explicit procedural `@` event control. */
      bool is_source_event_control() const { return source_event_control_; }
      void set_source_event_control() { source_event_control_ = true; }

      NetProc*statement() { return statement_; }
      const NetProc*statement() const { return statement_; }
      void set_statement(NetProc*s) { statement_ = s; }

      bool emit_proc(struct target_t*) const override;
      bool emit_recurse(struct target_t*) const;
      void dump(std::ostream&, unsigned ind) const override;
      DelayType delay_type(bool print_delay=false) const override;

    private:
      NetEvent*event_;
      NetExpr*index_;
      bool source_event_control_ = false;
      NetProc*statement_ = nullptr;
};

class NetEvWait  : public NetProc {

    public:
      explicit NetEvWait(NetProc*st);
      ~NetEvWait() override;

      void add_event(NetEvent*tgt);
      void add_wait_order_event(NetEvent*tgt);
      void add_wait_order_expr(NetExpr*expr);
      void add_wait_order_array(NetEvent*tgt, NetExpr*index);
      void add_wait_order_class_obj(NetExpr*obj, unsigned slot);
      void replace_event(NetEvent*orig, NetEvent*repl);
      inline void set_t0_trigger() { has_t0_trigger_ = true; };

      inline unsigned nevents() const { return events_.size(); }
      inline const NetEvent*event(unsigned idx) const { return events_[idx]; }
      inline NetEvent*event(unsigned idx) { return events_[idx]; }
      inline bool has_t0_trigger() const { return has_t0_trigger_; };
	/* True when this statement is the lowering of source `wait (expr)`
	   syntax, not of an `@` event control. */
      inline bool is_source_wait() const { return source_wait_; }
      inline void set_source_wait() { source_wait_ = true; }
	/* True for an explicit procedural `@` event control. */
      inline bool is_source_event_control() const
      { return source_event_control_; }
      inline void set_source_event_control()
      { source_event_control_ = true; }
      inline bool is_wait_order() const { return wait_order_; }
      inline void set_wait_order() { wait_order_ = true; }
      struct wait_order_item_s {
	    NetEvent*event;
	    NetExpr*expr;
	    NetEvent*array_event;
	    NetExpr*array_index;
	    NetExpr*class_obj;
	    unsigned class_slot;
      };
      unsigned wait_order_item_count() const { return wait_order_items_.size(); }
      bool wait_order_item_is_expr(unsigned idx) const
      { return wait_order_items_[idx].expr != nullptr; }
      bool wait_order_item_is_array(unsigned idx) const
      { return wait_order_items_[idx].array_event != nullptr; }
      bool wait_order_item_is_class_obj(unsigned idx) const
      { return wait_order_items_[idx].class_obj != nullptr; }
      const NetEvent*wait_order_item_event(unsigned idx) const
      { return wait_order_items_[idx].event; }
      const NetExpr*wait_order_item_expr(unsigned idx) const
      { return wait_order_items_[idx].expr; }
      const NetEvent*wait_order_item_array_event(unsigned idx) const
      { return wait_order_items_[idx].array_event; }
      const NetExpr*wait_order_item_array_index(unsigned idx) const
      { return wait_order_items_[idx].array_index; }
      const NetExpr*wait_order_item_class_object(unsigned idx) const
      { return wait_order_items_[idx].class_obj; }
      unsigned wait_order_item_class_slot(unsigned idx) const
      { return wait_order_items_[idx].class_slot; }

      NetProc*statement();
      const NetProc*statement() const;
      inline void set_statement(NetProc*s) { statement_ = s; }
      NetProc*failure_statement() { return failure_statement_; }
      const NetProc*failure_statement() const { return failure_statement_; }
      inline void set_failure_statement(NetProc*s) { failure_statement_ = s; }

      virtual bool emit_proc(struct target_t*) const override;
      bool emit_recurse(struct target_t*) const;
      virtual int match_proc(struct proc_match_t*) override;

	// It is possible that this is the root of a combinational
	// process. This method checks.
      virtual bool is_asynchronous() override;

	// It is possible that this is the root of a synchronous
	// process? This method checks.
      virtual bool is_synchronous() override;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&out) override;

      virtual bool synth_async(Design*des, NetScope*scope,
			       NexusSet&nex_map, NetBus&nex_out,
			       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      virtual bool synth_sync(Design*des, NetScope*scope,
			      bool&ff_negedge,
		      NetNet*ff_clk, NetBus&ff_ce,
		      NetBus&ff_aclr,NetBus&ff_aset,
		      std::vector<verinum>&ff_aset_value,
		      std::vector<bool>&ff_aset_priority,
		      NexusSet&nex_map, NetBus&nex_out,
			      std::vector<mask_t>&bitmasks,
			      const std::vector<NetEvProbe*>&events) override;

      virtual void dump(std::ostream&, unsigned ind) const override;
	// This will ignore any statement.
      virtual void dump_inline(std::ostream&) const;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetProc*statement_;
	// Present only for wait_order; the absent source else is elaborated to $error.
      NetProc*failure_statement_ = nullptr;
	// Events that I might wait for.
      std::vector<NetEvent*>events_;
	// Ordered wait_order operands: static events or dynamic handle expressions.
      std::vector<wait_order_item_s>wait_order_items_;
      bool has_t0_trigger_;
      bool source_wait_ = false;
      bool source_event_control_ = false;
      bool wait_order_ = false;
};

std::ostream& operator << (std::ostream&out, const NetEvWait&obj);

class NetEvProbe  : public NetNode {

      friend class NetEvent;

    public:
      enum edge_t { ANYEDGE, POSEDGE, NEGEDGE, EDGE };

      explicit NetEvProbe(NetScope*s, perm_string n,
                          NetEvent*tgt, edge_t t, unsigned p);
      ~NetEvProbe() override;

      edge_t edge() const;
      NetEvent* event();
      const NetEvent* event() const;

      void set_vif_validity(NetNet*net) { vif_validity_ = net; }
      NetNet* vif_validity() const { return vif_validity_; }

      void set_synthesis_expr(const NetExpr*expr);
      NetExpr* synthesis_expr() { return synthesis_expr_; }
      const NetExpr* synthesis_expr() const { return synthesis_expr_; }
      void set_event_observer_expr(NetExpr*expr, edge_t edge = ANYEDGE);
      const NetExpr* event_observer_expr() const { return event_observer_expr_; }
      edge_t event_observer_edge() const { return event_observer_edge_; }

      void find_similar_probes(std::list<NetEvProbe*>&);

      // VIF edge support: @(posedge/negedge/edge vif.signal)
      // For 2-level: base.vif[N].signal[M]   (pre_N = UINT_MAX = unused)
      // For 3-level: base.pre[pre_N].vif[N].signal[M]
      void set_vif_posedge(unsigned N, unsigned M, unsigned pre_N = UINT_MAX);
      void set_vif_negedge(unsigned N, unsigned M, unsigned pre_N = UINT_MAX);
      void set_vif_anyedge(unsigned N, unsigned M, unsigned pre_N = UINT_MAX);
      void set_vif_posedge_path(const std::vector<unsigned>&path, unsigned M,
                                unsigned member_word = UINT_MAX);
      void set_vif_negedge_path(const std::vector<unsigned>&path, unsigned M,
                                unsigned member_word = UINT_MAX);
      void set_vif_anyedge_path(const std::vector<unsigned>&path, unsigned M,
                                unsigned member_word = UINT_MAX);
      bool is_vif_posedge() const { return is_vif_posedge_; }
      bool is_vif_negedge() const { return is_vif_negedge_; }
      bool is_vif_anyedge() const { return is_vif_anyedge_; }
      /* A direct class/interface handle event uses identity-change
       * semantics. Keep this as metadata on an ANYEDGE probe so targets that
       * do not distinguish object delivery from handle replacement retain
       * their existing event layout. */
      void set_obj_handle_change();
      bool is_obj_handle_change() const { return is_obj_handle_change_; }
      unsigned vif_N() const { return vif_N_; }
      unsigned vif_M() const { return vif_M_; }
      unsigned vif_member_word() const { return vif_member_word_; }
      unsigned vif_pre_N() const { return vif_pre_N_; }
      bool has_vif_pre_N() const { return vif_pre_N_ != UINT_MAX; }
      const std::vector<unsigned>& vif_path() const { return vif_path_; }
      void set_vif_root_pin(unsigned pin) { vif_root_pin_ = pin; }
      unsigned vif_root_pin() const { return vif_root_pin_; }
      void set_vif_object_expr(const NetExpr*expr);
      const NetExpr* vif_object_expr() const { return vif_object_expr_; }

      // Dynamic class-object mutation sensitivity. For a direct property of
      // the root object obj_N is UINT_MAX. For `base.owner[N].field`, obj_N
      // selects the owner object that must wake the wait expression.
      // property_N/property_word select the value observed by an @ event;
      // UINT_MAX retains the wildcard invalidation used by wait(expr).
      void set_obj_mutation(unsigned N, unsigned pre_N = UINT_MAX,
                            unsigned root_pin = 0,
                            unsigned property_N = UINT_MAX,
                            unsigned property_word = UINT_MAX,
                            const NetExpr*property_word_expr = nullptr,
                            unsigned property_bit = UINT_MAX,
                            const NetExpr*property_bit_expr = nullptr,
                            const NetExpr*owner_expr = nullptr);
      void add_obj_mutation(unsigned N, unsigned pre_N = UINT_MAX,
                            unsigned root_pin = 0,
                            unsigned property_N = UINT_MAX,
                            unsigned property_word = UINT_MAX,
                            const NetExpr*property_word_expr = nullptr,
                            unsigned property_bit = UINT_MAX,
                            const NetExpr*property_bit_expr = nullptr,
                            const NetExpr*owner_expr = nullptr);
      bool is_obj_mutation() const { return is_obj_mutation_; }
      unsigned obj_N() const { return obj_N_; }
      unsigned obj_pre_N() const { return obj_pre_N_; }
      unsigned obj_root_pin() const { return obj_root_pin_; }
      unsigned obj_mutation_count() const { return obj_mutation_N_.size(); }
      unsigned obj_mutation_N(unsigned idx) const
            { return obj_mutation_N_.at(idx); }
      unsigned obj_mutation_pre_N(unsigned idx) const
            { return obj_mutation_pre_N_.at(idx); }
      unsigned obj_mutation_root_pin(unsigned idx) const
            { return obj_mutation_root_pin_.at(idx); }
      unsigned obj_mutation_property_N(unsigned idx) const
            { return obj_mutation_property_N_.at(idx); }
      unsigned obj_mutation_property_word(unsigned idx) const
            { return obj_mutation_property_word_.at(idx); }
      const NetExpr*obj_mutation_property_word_expr(unsigned idx) const
            { return obj_mutation_property_word_expr_.at(idx); }
      const NetExpr*obj_mutation_property_word_observer_expr(unsigned idx) const
            { return obj_mutation_property_word_observer_expr_.at(idx); }
      unsigned obj_mutation_property_bit(unsigned idx) const
            { return obj_mutation_property_bit_.at(idx); }
      const NetExpr*obj_mutation_property_bit_expr(unsigned idx) const
            { return obj_mutation_property_bit_expr_.at(idx); }
      const NetExpr*obj_mutation_property_bit_observer_expr(unsigned idx) const
            { return obj_mutation_property_bit_observer_expr_.at(idx); }
      const NetExpr*obj_mutation_owner_expr(unsigned idx) const
            { return obj_mutation_owner_expr_.at(idx); }
      const NetExpr*obj_mutation_owner_observer_expr(unsigned idx) const
            { return obj_mutation_owner_observer_expr_.at(idx); }

      virtual bool emit_node(struct target_t*) const override;
      virtual void dump_node(std::ostream&, unsigned ind) const override;

    private:
      NetEvent*event_;
      edge_t edge_;
	// The NetEvent class uses this to list me.
      NetEvProbe*enext_;
      NetNet*vif_validity_ = 0;
      NetExpr*synthesis_expr_ = 0;
      NetExpr*event_observer_expr_ = 0;
      edge_t event_observer_edge_ = ANYEDGE;
      bool is_vif_posedge_ = false;
      bool is_vif_negedge_ = false;
      bool is_vif_anyedge_ = false;
      bool is_obj_handle_change_ = false;
      unsigned vif_N_ = 0;
      unsigned vif_M_ = 0;
      unsigned vif_member_word_ = UINT_MAX;
      unsigned vif_pre_N_ = UINT_MAX;
      std::vector<unsigned> vif_path_;
      unsigned vif_root_pin_ = 0;
      NetExpr*vif_object_expr_ = nullptr;
      bool is_obj_mutation_ = false;
      unsigned obj_N_ = UINT_MAX;
      unsigned obj_pre_N_ = UINT_MAX;
      unsigned obj_root_pin_ = 0;
      std::vector<unsigned> obj_mutation_N_;
      std::vector<unsigned> obj_mutation_pre_N_;
      std::vector<unsigned> obj_mutation_root_pin_;
      std::vector<unsigned> obj_mutation_property_N_;
      std::vector<unsigned> obj_mutation_property_word_;
      std::vector<NetExpr*> obj_mutation_property_word_expr_;
      std::vector<const NetExpr*> obj_mutation_property_word_observer_expr_;
      std::vector<unsigned> obj_mutation_property_bit_;
      std::vector<NetExpr*> obj_mutation_property_bit_expr_;
      std::vector<const NetExpr*> obj_mutation_property_bit_observer_expr_;
      std::vector<NetExpr*> obj_mutation_owner_expr_;
      std::vector<const NetExpr*> obj_mutation_owner_observer_expr_;
};

/*
 * The force statement causes the r-val net to be forced onto the
 * l-val net when it is executed. The code generator is expected to
 * know what that means.
 */
class NetForce  : public NetAssignBase {

    public:
      struct LhsNode {
	    explicit LhsNode(NetAssign_*l) : lval(l), children() { }
	    ~LhsNode();
	    NetAssign_*lval; /* null for a concatenation operation */
	    std::vector<LhsNode*>children;
      };

      explicit NetForce(NetAssign_*l, NetExpr*r, NetExpr*link_r = 0);
      ~NetForce() override;

        /* The live source is a signal or a link descriptor containing one
	 * signal per concatenation leaf. The ordinary rval is evaluated when
	 * the force first executes. */
      const NetExpr* force_link_rval() const;

	/* Unfolded source RHS operation tree for user VPI traversal. */
      void set_force_vpi_rhs(NetExpr*e) { force_vpi_rhs_ = e; }
      const NetExpr* force_vpi_rhs() const { return force_vpi_rhs_; }

	/* Source-order concatenation grouping, when the force LHS is a
	   concatenation. The flat lvalue chain is LSB-first and loses this. */
      void set_lhs_tree(LhsNode*t) { lhs_tree_ = t; }
      const LhsNode* lhs_tree() const { return lhs_tree_; }

      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetExpr*force_link_rval_;
      NetExpr*force_vpi_rhs_ = nullptr;
      LhsNode*lhs_tree_ = nullptr;
};

/*
 * A forever statement is executed over and over again forever. Or
 * until its block is disabled.
 */
class NetForever : public NetProc {

    public:
      explicit NetForever(NetProc*s);
      ~NetForever() override;

      void emit_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
				     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetProc*statement_;
};

class NetForLoop : public NetProc {

    public:
      explicit NetForLoop(NetNet*index, NetExpr*initial_expr, NetExpr*cond,
			  NetProc*sub, NetProc*step);
      ~NetForLoop() override;

      void emit_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

      bool emit_recurse_init(struct target_t*) const;
      bool emit_recurse_stmt(struct target_t*) const;
      bool emit_recurse_step(struct target_t*) const;
      bool emit_recurse_condition(struct expr_scan_t*) const;

	/* True for source `for' syntax, false for generated array-copy and
	   foreach loops. */
      bool is_source_for() const { return source_for_; }
      void set_source_for() { source_for_ = true; }
	/* Scope introduced by a declaring `for' initializer, if any. */
      const NetScope*for_scope() const { return for_scope_; }
      void set_for_scope(NetScope*scope) { for_scope_ = scope; }

	// synthesize as asynchronous logic, and return true.
      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;

    private:
      NetNet*index_;
      NetExpr*init_expr_;
      NetProc*init_statement_; // Generated form index_ and init_expr_.
      NetExpr*condition_;
      NetProc*statement_;
      NetProc*step_statement_;
      bool source_for_ = false;
      NetScope*for_scope_ = nullptr;
};

class NetFree   : public NetProc {

    public:
      explicit NetFree(NetScope*, unsigned lane_slot = 0);
      ~NetFree() override;

      const std::string name() const;

      const NetScope* scope() const;
      unsigned lane_slot() const { return lane_slot_; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;
      virtual void dump(std::ostream&, unsigned ind) const override;

    private:
      NetScope*scope_;
      unsigned lane_slot_;
};

/*
 * A function definition is elaborated just like a task, though by now
 * it is certain that the first parameter (a phantom parameter) is the
 * output and all the remaining parameters are the inputs. This makes
 * for easy code generation in targets that support behavioral
 * descriptions.
 *
 * The NetNet array that is passed in as a parameter is the set of
 * signals that make up its parameter list. These are all internal to
 * the scope of the function.
 */
class NetFuncDef : public NetBaseDef {

    public:
      NetFuncDef(NetScope*, NetNet*result, const std::vector<NetNet*>&po,
		 const std::vector<NetExpr*>&pd);
      ~NetFuncDef() override;

	// Return true if the function returns "void". We still treat
	// it as a function since we need to check that the contents
	// meet the requirements of a function, but we need to know
	// that it is void because it can be evaluated differently.
      inline bool is_void() const { return result_sig_ == 0; }

	// Non-void functions have a return value as a signal.
      const NetNet*return_sig() const;

	// Report an extern function whose definition is needed for implicit
	// sensitivity before physical interface-port binding is complete.
      static void set_extern_sensitivity_collector(bool*pending);

	// When we want to evaluate the function during compile time,
	// use this method to pass in the argument and get out a
	// result. The result should be a constant. If the function
	// cannot evaluate to a constant, this returns nil.
      NetExpr* evaluate_function(const LineInfo&loc, const std::vector<NetExpr*>&args) const;

      void dump(std::ostream&, unsigned ind) const;

    private:
      NetNet*result_sig_;
};

/*
 * This class represents delay statements of the form:
 *
 *     #<expr> <statement>
 *
 * Where the statement may be null. The delay is evaluated at
 * elaboration time to make a constant unsigned long that is the delay
 * in simulation ticks.
 *
 * If the delay expression is non-constant, construct the NetPDelay
 * object with a NetExpr* instead of the d value, and use the expr()
 * method to get the expression. If expr() returns 0, use the delay()
 * method to get the constant delay.
 */
class NetPDelay  : public NetProc {

    public:
      NetPDelay(uint64_t d, NetProc*st);
      NetPDelay(NetExpr* d, NetProc*st);
      ~NetPDelay() override;

      uint64_t delay() const;
      const NetExpr*expr() const;

	/* True for a standalone source delay control, false for delays
	   generated by an intra-assignment delay. */
      bool is_source_delay() const { return source_delay_; }
      void set_source_delay() { source_delay_ = true; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;

	// A zero-delay wrapper holds a vif time-zero result until the startup
	// threads arm; synthesis lowers its inner statement.
      bool synth_async(Design*des, NetScope*scope,
		       NexusSet&nex_map, NetBus&nex_out,
		       NetBus&enables, std::vector<mask_t>&bitmasks) override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;

      bool emit_proc_recurse(struct target_t*) const;

    private:
      uint64_t delay_;
      NetExpr*expr_;
      NetProc*statement_;
      bool source_delay_ = false;
};

/*
 * A repeat statement is executed some fixed number of times.
 */
class NetRepeat : public NetProc {

    public:
      explicit NetRepeat(NetExpr*e, NetProc*s);
      ~NetRepeat() override;

      const NetExpr*expr() const;
      void emit_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
				     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetExpr*expr_;
      NetProc*statement_;
};

/*
 * The procedural release statement (the opposite of force) releases
 * any force expressions attached to the bits of the wire or reg. The
 * lval is the expression of the "release <expr>;" statement with the
 * expr elaborated to a net.
 */
class NetRelease : public NetAssignBase {

    public:
      explicit NetRelease(NetAssign_*l);
      ~NetRelease() override;

      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
};


/*
 * The NetSTask class is a call to a system task. These kinds of tasks
 * are generally handled very simply in the target. They certainly are
 * handled differently from user defined tasks because ivl knows all
 * about the user defined tasks.
 */
class NetSTask  : public NetProc {

    public:
      NetSTask(const char*na, ivl_sfunc_as_task_t sfat,
               const std::vector<NetExpr*>&);
      ~NetSTask() override;

      const char* name() const;
      ivl_sfunc_as_task_t sfunc_as_task() const;

      unsigned nparms() const;

      const NetExpr* parm(unsigned idx) const;

	/* Some built-in system tasks have a true ref-output actual. Keep its
	 * assignment l-value separate from the ordinary expression arguments so
	 * targets neither lose the destination shape nor evaluate it as an
	 * r-value. This object owns the l-value after set_ref_output().
	 * A VPI ref-output also records its zero-based argument index. */
      void set_ref_output(NetAssign_*lval, unsigned vpi_arg = ~0U);
      const NetAssign_* ref_output() const { return ref_output_; }
      unsigned ref_output_arg() const { return ref_output_arg_; }

      void set_pla_probe(unsigned arg, NetEEvent*event) { pla_probe_[arg] = event; }
      const NetEEvent* pla_probe(unsigned arg) const { return pla_probe_[arg]; }

	/* A compiler-generated named-event triggered wait is an event
	 * control (IEEE 1800-2017/2023 9.2.2.1, 9.4.2, 15.5.3), even though
	 * it is lowered to a system task. Mark only that lowerer's task so
	 * the process-delay checks see a definite event delay. */
      void event_control(bool flag = true) { event_control_ = flag; }
      bool is_event_control() const { return event_control_; }

	/* IEEE 1800-2017/2023 21.2.1: for the $display/$write/$strobe/$monitor
	 * families the source compiler classifies each actual as a format
	 * literal ('f'), a string value or empty display slot ('s'), or an
	 * ordinary value ('v'). The runtime needs this to stop treating a
	 * string variable or parameter as a format string. Empty for tasks
	 * outside those families. */
      void set_display_roles(const std::string&roles) { display_roles_ = roles; }
      const std::string& display_roles() const { return display_roles_; }

	/* A dynamic virtual-interface task call carries the exact concrete
	 * method scopes represented by its instance-keyed argument rows. The
	 * Design owns these scopes; this statement only borrows their pointers. */
      void add_vif_method(NetScope*method);
      unsigned vif_method_count() const;
      const NetScope* vif_method(unsigned idx) const;

	/* This call came from an immediate-assertion action block. It remains
	   executable in simulation, but it is verification-only and must not
	   be diagnosed as logic that the containing procedural block needs to
	   synthesize. */
      void assertion_action(bool flag = true) { assertion_action_ = flag; }
      bool is_assertion_action() const { return assertion_action_; }

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool synth_async(Design*des, NetScope*scope,
			       NexusSet&nex_map, NetBus&nex_out,
			       NetBus&enables,
			       std::vector<mask_t>&bitmasks) override;
      virtual bool evaluate_function(const LineInfo&loc,
                                     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      const char* name_;
      ivl_sfunc_as_task_t sfunc_as_task_;
      std::vector<NetExpr*>parms_;
      NetAssign_*ref_output_;
      unsigned ref_output_arg_ = ~0U;
            NetEEvent* pla_probe_[2] = {};
      bool event_control_ = false;
      std::string display_roles_;
      std::vector<NetScope*>vif_methods_;
      bool assertion_action_ = false;
};

/*
 * This class represents an elaborated class definition. NetUTask
 * classes may refer to objects of this type to get the meaning of the
 * defined task.
 *
 * The task also introduces a scope, and the parameters are actually
 * reg objects in the new scope. The task is called by the calling
 * thread assigning (blocking assignment) to the in and inout
 * parameters, then invoking the thread, and finally assigning out the
 * output and inout variables. The variables accessible as ports are
 * also elaborated and accessible as ordinary reg objects.
 */
class NetTaskDef : public NetBaseDef {

    public:
      NetTaskDef(NetScope*n, const std::vector<NetNet*>&po,
		 const std::vector<NetExpr*>&pd);
      ~NetTaskDef() override;

      void dump(std::ostream&, unsigned) const;
      DelayType delay_type(bool print_delay=false) const;

    private: // not implemented
      NetTaskDef(const NetTaskDef&);
      NetTaskDef& operator= (const NetTaskDef&);
};

/*
 * The NetELast expression node takes as an argument a net, that is
 * intended to be a queue or dynamic array object. The return value is
 * the index of the last item in the node. This is intended to
 * implement the '$' is the expression "foo[$]".
 */
class NetELast : public NetExpr {

    public:
      explicit NetELast(NetNet*sig);
      ~NetELast() override;

      inline const NetNet*sig() const { return sig_; }

      virtual ivl_variable_type_t expr_type() const override;
      virtual void dump(std::ostream&) const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetELast*dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

    private:
      NetNet*sig_;
};

/*
 * This node represents a function call in an expression. The object
 * contains a pointer to the function definition, which is used to
 * locate the value register and input expressions.
 */
class NetEUFunc  : public NetExpr {

    public:
      NetEUFunc(NetScope*, NetScope*, NetESignal*, std::vector<NetExpr*>&, bool, bool = false);
      ~NetEUFunc() override;

      const NetESignal*result_sig() const;

      unsigned parm_count() const;
      const NetExpr* parm(unsigned idx) const;

      const NetScope* func() const;
      bool super_call() const;
      void nex_input_body(NexusSet&inputs, NexusSet&outputs) const;

      virtual void dump(std::ostream&) const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEUFunc*dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual NetExpr* eval_tree() override;
      virtual NetExpr*evaluate_function(const LineInfo&loc,
                                        std::map<perm_string,LocalVar>&ctx) const override;

      virtual NetNet* synthesize(Design*des, NetScope*scope, NetExpr*root) override;

    private:
      NetScope*scope_;
      NetScope*func_;
      NetESignal*result_sig_;
      std::vector<NetExpr*> parms_;
      bool need_const_;
      bool super_call_;

    private: // not implemented
      NetEUFunc(const NetEUFunc&);
      NetEUFunc& operator= (const NetEUFunc&);
};

/*
 * A call to a nature access function for a branch.
 */
class NetEAccess : public NetExpr {

    public:
      explicit NetEAccess(NetBranch*br, ivl_nature_t nat);
      ~NetEAccess() override;

      ivl_nature_t get_nature() const { return nature_; }
      NetBranch*   get_branch() const { return branch_; }

      virtual ivl_variable_type_t expr_type() const override;
      virtual void dump(std::ostream&) const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEAccess*dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

    private:
      NetBranch*branch_;
      ivl_nature_t nature_;
};

/*
 * A call to a user defined task is elaborated into this object. This
 * contains a pointer to the elaborated task definition, but is a
 * NetProc object so that it can be linked into statements.
 */
class NetUTask  : public NetProc {

    public:
      explicit NetUTask(NetScope*, bool = false);
      ~NetUTask() override;

      const std::string name() const;

      const NetScope* task() const;
      bool super_call() const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;

    private:
      NetScope*task_;
      bool super_call_;
};

/*
 * The while statement is a condition that is tested in the front of
 * each iteration, and a statement (a NetProc) that is executed as
 * long as the condition is true.
 */
class NetWhile  : public NetProc {

    public:
      NetWhile(NetExpr*c, NetProc*p)
      : cond_(c), proc_(p) { }
      ~NetWhile() override;

      const NetExpr*expr() const { return cond_; }

      void emit_proc_recurse(struct target_t*) const;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void nex_output(NexusSet&) override;
      virtual bool emit_proc(struct target_t*) const override;
      virtual void dump(std::ostream&, unsigned ind) const override;
      virtual DelayType delay_type(bool print_delay=false) const override;
      virtual bool check_synth(ivl_process_type_t pr_type, const NetScope*scope) const override;
      virtual bool evaluate_function(const LineInfo&loc,
				     std::map<perm_string,LocalVar>&ctx) const override;

    private:
      NetExpr*cond_;
      NetProc*proc_;
};


/*
 * The is the top of any process. It carries the type (initial or
 * always) and a pointer to the statement, probably a block, that
 * makes up the process.
 */
class NetProcTop  : public LineInfo, public Attrib {

    public:
      NetProcTop(NetScope*s, ivl_process_type_t t, class NetProc*st);
      ~NetProcTop() override;

      ivl_process_type_t type() const { return type_; }
      NetProc*statement();
      const NetProc*statement() const;

      NetScope*scope();
      const NetScope*scope() const;

      void generated_verification(bool flag = true)
      { generated_verification_ = flag; }
      bool is_generated_verification() const
      { return generated_verification_; }

      void source_type(ivl_process_type_t t) { source_type_ = t; }
      ivl_process_type_t source_type() const { return source_type_; }

	/* The elaborated statement that is the process's source body root. */
      void vpi_source_root(NetProc*root) { vpi_source_root_ = root; }
      NetProc*vpi_source_root() const { return vpi_source_root_; }

	/* Return true if this process represents combinational logic. */
      bool is_asynchronous() const;

	/* Create asynchronous logic from this thread and return true,
	   or return false if that cannot be done. */
      bool synth_async(Design*des);

	/* Return true if this process represents synchronous logic. */
      bool is_synchronous();

	/* Create synchronous logic from this thread and return true,
	   or return false if that cannot be done. */
      bool synth_sync(Design*des);

      void dump(std::ostream&, unsigned ind) const;
      bool emit(struct target_t*tgt) const;

    private:
      bool tie_off_floating_inputs_(Design*des,
				    NexusSet&nex_map, NetBus&nex_in,
				    const std::vector<NetProc::mask_t>&bitmasks,
				    bool is_ff_input,
				    NetBus*process_enables = 0,
				    const std::vector<NetProc::mask_t>*
					  process_write_masks = 0);

      const ivl_process_type_t type_;
      NetProc*const statement_;
      Design*synthesized_design_;
      bool generated_verification_ = false;
      ivl_process_type_t source_type_ = IVL_PR_NONE;
      NetProc*vpi_source_root_ = nullptr;

      NetScope*scope_;
      friend class Design;
      NetProcTop*next_;
};

class NetAnalogTop  : public LineInfo, public Attrib {

    public:
      NetAnalogTop(NetScope*scope, ivl_process_type_t t, NetProc*st);
      ~NetAnalogTop() override;

      ivl_process_type_t type() const { return type_; }

      NetProc*statement();
      const NetProc*statement() const;

      NetScope*scope();
      const NetScope*scope() const;

      void dump(std::ostream&, unsigned ind) const;
      bool emit(struct target_t*tgt) const;

    private:
      const ivl_process_type_t type_;
      NetProc* statement_;

      NetScope*scope_;
      friend class Design;
      NetAnalogTop*next_;
};

/*
 * This class represents a binary operator, with the left and right
 * operands and a single character for the operator. The operator
 * values are:
 *
 *   ^  -- Bit-wise exclusive OR
 *   +  -- Arithmetic add
 *   -  -- Arithmetic minus
 *   *  -- Arithmetic multiply
 *   /  -- Arithmetic divide
 *   %  -- Arithmetic modulus
 *   p  -- Arithmetic power (**)
 *   &  -- Bit-wise AND
 *   |  -- Bit-wise OR
 *   <  -- Less than
 *   >  -- Greater than
 *   e  -- Logical equality (==)
 *   E  -- Case equality (===)
 *   L  -- Less or equal
 *   G  -- Greater or equal
 *   n  -- Logical inequality (!=)
 *   N  -- Case inequality (!==)
 *   a  -- Logical AND (&&)
 *   A  -- Bitwise NAND (~&)
 *   o  -- Logical OR (||)
 *   O  -- Bit-wise NOR (~|)
 *   l  -- Left shift (<<)
 *   r  -- Right shift (>>)
 *   R  -- signed right shift (>>>)
 *   X  -- Bitwise exclusive NOR (~^)
 *   m  -- min(a,b)
 *   M  -- max(a,b)
 */
class NetEBinary  : public NetExpr {

    public:
      NetEBinary(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBinary() override;

      const NetExpr*left() const { return left_; }
      const NetExpr*right() const { return right_; }

      char op() const { return op_; }

	// A binary expression node only has a definite
	// self-determinable width if the operands both have definite
	// widths.
      virtual bool has_width() const override;

      virtual NetEBinary* dup_expr() const override;
      virtual NetExpr* eval_tree() override;
      virtual NetExpr* evaluate_function(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

    protected:
      char op_;
      NetExpr* left_;
      NetExpr* right_;

      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const;
};

/*
 * The addition operators have slightly more complex width
 * calculations because there is the optional carry bit that can be
 * used. The operators covered by this class are:
 *   +  -- Arithmetic add
 *   -  -- Arithmetic minus
 */
class NetEBAdd : public NetEBinary {

    public:
      NetEBAdd(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBAdd() override;

      virtual ivl_variable_type_t expr_type() const override;

      virtual NetEBAdd* dup_expr() const override;
      virtual NetExpr* eval_tree() override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
      NetECReal* eval_tree_real_(const NetExpr*l, const NetExpr*r) const;
};

/*
 * This class represents the integer division operators.
 *   /  -- Divide
 *   %  -- Modulus
 */
class NetEBDiv : public NetEBinary {

    public:
      NetEBDiv(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBDiv() override;

      virtual ivl_variable_type_t expr_type() const override;

      virtual NetEBDiv* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
      NetExpr* eval_tree_real_(const NetExpr*l, const NetExpr*r) const;
};

/*
 * The bitwise binary operators are represented by this class. This is
 * a specialization of the binary operator, so is derived from
 * NetEBinary. The particular constraints on these operators are that
 * operand and result widths match exactly, and each bit slice of the
 * operation can be represented by a simple gate. The operators
 * covered by this class are:
 *
 *   ^  -- Bit-wise exclusive OR
 *   &  -- Bit-wise AND
 *   |  -- Bit-wise OR
 *   O  -- Bit-wise NOR
 *   X  -- Bit-wise XNOR (~^)
 */
class NetEBBits : public NetEBinary {

    public:
      NetEBBits(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBBits() override;

      virtual NetEBBits* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

      ivl_variable_type_t expr_type() const override;

    private:
      virtual NetEConst* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
};

/*
 * The binary comparison operators are handled by this class. This
 * this case the bit width of the expression is 1 bit, and the
 * operands take their natural widths. The supported operators are:
 *
 *   <  -- Less than
 *   >  -- Greater than
 *   e  -- Logical equality (==)
 *   E  -- Case equality (===)
 *   L  -- Less or equal (<=)
 *   G  -- Greater or equal (>=)
 *   n  -- Logical inequality (!=)
 *   N  -- Case inequality (!==)
 */
class NetEBComp : public NetEBinary {

    public:
      NetEBComp(char op, NetExpr*l, NetExpr*r);
      ~NetEBComp() override;

	/* A compare expression has a definite width. */
      virtual bool has_width() const override;
      virtual ivl_variable_type_t expr_type() const override;
      virtual NetEBComp* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
      NetEConst* must_be_leeq_(const NetExpr*le, const verinum&rv, bool eq_flag) const;

      virtual NetEConst*eval_arguments_(const NetExpr*le, const NetExpr*re) const override;
      NetEConst*eval_eqeq_(bool ne_flag, const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_eqeq_real_(bool ne_flag, const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_less_(const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_leeq_(const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_leeq_real_(const NetExpr*le, const NetExpr*ri, bool eq_flag) const;
      NetEConst*eval_gt_(const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_gteq_(const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_eqeqeq_(bool ne_flag, const NetExpr*le, const NetExpr*re) const;
      NetEConst*eval_weqeq_(bool ne_flag, const NetExpr*le, const NetExpr*re) const;
};

/*
 * The binary logical operators are those that return boolean
 * results. The supported operators are:
 *
 *   a  -- Logical AND (&&)
 *   o  -- Logical OR (||)
 */
class NetEBLogic : public NetEBinary {

    public:
      NetEBLogic(char op, NetExpr*l, NetExpr*r);
      ~NetEBLogic() override;

      virtual NetEBLogic* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

      ivl_variable_type_t expr_type() const override;

    private:
      virtual NetEConst* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
};

/*
 * Support the binary min(l,r) and max(l,r) operators. The opcodes
 * supported are:
 *
 *   m -- min
 *   M -- max
 */
class NetEBMinMax : public NetEBinary {

    public:
      NetEBMinMax(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBMinMax() override;

      virtual ivl_variable_type_t expr_type() const override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
      NetExpr* eval_tree_real_(const NetExpr*l, const NetExpr*r) const;
};

/*
 * Support the binary multiplication (*) operator.
 */
class NetEBMult : public NetEBinary {

    public:
      NetEBMult(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBMult() override;

      virtual ivl_variable_type_t expr_type() const override;

      virtual NetEBMult* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
      NetExpr* eval_tree_real_(const NetExpr*l, const NetExpr*r) const;
};

/*
 * Support the binary power (**) operator.
 */
class NetEBPow : public NetEBinary {

    public:
      NetEBPow(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBPow() override;

      virtual ivl_variable_type_t expr_type() const override;

      virtual NetEBPow* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
      NetExpr* eval_tree_real_(const NetExpr*l, const NetExpr*r) const;
};


/*
 * Support the binary shift operators. The supported operators are:
 *
 *   l  -- left shift (<<)
 *   r  -- right shift (>>)
 *   R  -- right shift arithmetic (>>>)
 */
class NetEBShift : public NetEBinary {

    public:
      NetEBShift(char op, NetExpr*l, NetExpr*r, unsigned wid, bool signed_flag);
      ~NetEBShift() override;

	// A shift expression only needs the left expression to have a
	// definite width to give the expression a definite width.
      virtual bool has_width() const override;

      virtual NetEBShift* dup_expr() const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

      ivl_variable_type_t expr_type() const override;

    private:
      virtual NetEConst* eval_arguments_(const NetExpr*l, const NetExpr*r) const override;
};


/*
 * This expression node supports the concat expression. This is an
 * operator that just glues the results of many expressions into a
 * single value.
 *
 * Note that the class stores the parameter expressions in source code
 * order. That is, the parm(0) is placed in the most significant
 * position of the result.
 */
class NetEConcat  : public NetExpr {

    public:
      NetEConcat(unsigned cnt, unsigned repeat, ivl_variable_type_t vt);
      ~NetEConcat() override;

	// Manipulate the parameters.
      void set(unsigned idx, NetExpr*e);

      unsigned repeat() const { return repeat_; }
      unsigned nparms() const { return parms_.size() ; }
      NetExpr* parm(unsigned idx) const { return parms_[idx]; }

      virtual ivl_variable_type_t expr_type() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual NetEConcat* dup_expr() const override;
      virtual NetEConst*  eval_tree() override;
      virtual NetExpr* evaluate_function(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*root) override;
      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

    private:
      std::vector<NetExpr*>parms_;
      unsigned repeat_;
      ivl_variable_type_t expr_type_;

      NetEConst* eval_arguments_(const std::vector<NetExpr*>&vals, unsigned gap) const;
};


/*
 * This expression node supports bit/part selects from general
 * expressions. The sub-expression is self-sized, and has bits
 * selected from it. The base is the expression that identifies the
 * lsb of the expression, and the wid is the width of the part select,
 * or 1 for a bit select. No matter what the subexpression is, the
 * base is translated in canonical bits. It is up to the elaborator
 * to figure this out and adjust the expression if the subexpression
 * has a non-canonical base or direction.
 *
 * If the base expression is null, then this expression node can be
 * used to express width expansion, signed or unsigned depending on
 * the has_sign() flag.
 *
 * An alternative form of this expression node is used for dynamic
 * array word selects and for packed struct member selects. In this
 * case use_type indicates the type of the selected element/member.
 */
class NetESelect  : public NetExpr {

    public:
      NetESelect(NetExpr*exp, NetExpr*base, unsigned wid,
                 ivl_select_type_t sel_type = IVL_SEL_OTHER);
      NetESelect(NetExpr*exp, NetExpr*base, unsigned wid,
                 ivl_type_t use_type,
                 ivl_select_type_t sel_type = IVL_SEL_OTHER);
      ~NetESelect() override;

      const NetExpr*sub_expr() const;
      const NetExpr*select() const;
      void set_select(NetExpr*sel) { delete base_; base_ = sel; }
      void set_source_select(NetExpr*sel, bool is_bit)
      { delete source_select_; source_select_ = sel; source_select_is_bit_ = is_bit; }
      const NetExpr* source_select() const { return source_select_; }
      bool source_select_is_bit() const { return source_select_is_bit_; }
      void set_explicit_cast() { explicit_cast_ = true; }
      bool explicit_cast() const { return explicit_cast_; }
      void set_explicit_sign_cast(ivl_type_t type)
      { explicit_cast_ = true; sign_cast_ = true; set_net_type(type); }
      bool sign_cast() const { return sign_cast_; }
      ivl_select_type_t select_type() const;

	// The type of a bit/part select is the base type of the
	// sub-expression. The type of an array/member select is
	// the base type of the element/member.
      virtual ivl_variable_type_t expr_type() const override;

      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEConst* eval_tree() override;
      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const override;
      virtual NetESelect* dup_expr() const override;
      virtual NetNet*synthesize(Design*des, NetScope*scope, NetExpr*root) override;
      virtual void dump(std::ostream&) const override;

    private:
      NetExpr*expr_;
      NetExpr*base_;
      NetExpr*source_select_;
      bool source_select_is_bit_;
      bool explicit_cast_;
      bool sign_cast_;
      ivl_select_type_t sel_type_;
};

/*
 * This node is for representation of named events.
 */
class NetEEvent : public NetExpr {

    public:
      explicit NetEEvent(NetEvent*);
      ~NetEEvent() override;

      const NetEvent* event() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEEvent* dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

    private:
      NetEvent*event_;
};

/*
 * A named sequence reference used as a sequence formal default. The
 * declaration is identified by its elaborated declaring scope and its
 * index in that scope's sequence declaration list (IEEE 1800-2017 16.8,
 * 37.51/37.53).
 */
class NetESequenceRef : public NetExpr {

    public:
      NetESequenceRef(NetScope*scope, unsigned index);
      ~NetESequenceRef() override;

      const NetScope* scope() const;
      unsigned index() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetESequenceRef* dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

    private:
      NetScope* scope_;
      unsigned index_;
};

/*
 * A named property reference used as a property formal default. The
 * declaration is identified by its elaborated declaring scope and its index
 * in that scope's property declaration list.
 */
class NetEPropertyRef : public NetExpr {

    public:
      NetEPropertyRef(NetScope*scope, unsigned index)
      : scope_(scope), index_(index) { }
      ~NetEPropertyRef() override { }

      const NetScope* scope() const { return scope_; }
      unsigned index() const { return index_; }

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEPropertyRef* dup_expr() const override;
      virtual NexusSet* nex_input(bool, bool, bool) const override
      { return new NexusSet; }

    private:
      NetScope* scope_;
      unsigned index_;
};

/*
 * This class is a special (and magical) expression node type that
 * represents enumeration types. These can only be found as parameters
 * to NetSTask objects.
 */
class NetENetenum  : public NetExpr {

    public:
      explicit NetENetenum(const netenum_t*);
      ~NetENetenum() override;

      const netenum_t* netenum() const;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetENetenum* dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

    private:
      const netenum_t*netenum_;
};

class NetENew : public NetExpr {
    public:
	// Make class object
      explicit NetENew(ivl_type_t);
	// dynamic array of objects.
      explicit NetENew(ivl_type_t, NetExpr*size, NetExpr* init_val=0);
      ~NetENew() override;

      inline const NetExpr*size_expr() const { return size_; }
      inline const NetExpr*init_expr() const { return init_val_; }

      virtual ivl_variable_type_t expr_type() const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetENew* dup_expr() const override;
      virtual NetExpr* evaluate_function(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

    private:
      NetExpr*size_;
      NetExpr*init_val_;
};

/*
 * NetENull represents the SystemVerilog null class-handle literal and the
 * internal empty-container value used for an empty assignment pattern. The
 * latter carries the complete context type in NetExpr::net_type(); an untyped
 * NetENull remains the literal null.
 */
class NetENull : public NetExpr {

    public:
      explicit NetENull(ivl_type_t type = 0);
      ~NetENull() override;

      ivl_variable_type_t expr_type() const override;
	      virtual void expr_scan(struct expr_scan_t*) const override;
	      virtual NetENull* dup_expr() const override;
	      virtual NetExpr* evaluate_function(const LineInfo&loc,
						 std::map<perm_string,LocalVar>&ctx) const override;
	      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
	                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;
};

/*
 * The NetEProperty represents a SystemVerilog property select of a
 * class object. In SV, the expression would look like "a.b", where
 * the "a" is the signal (the NetNet) and "b" is the property name.
 *
 * The canon_index is an optional expression to address an element for
 * parameters that are arrays.
 */
class NetEProperty : public NetExpr {
    public:
      NetEProperty(NetNet*n, size_t pidx_, NetExpr*canon_index =0);
      NetEProperty(NetExpr*base, size_t pidx_, NetExpr*canon_index =0);
      ~NetEProperty() override;

      inline const NetNet* get_sig() const { return net_; }
      inline const NetExpr* get_base() const { return expr_; }
      inline size_t property_idx() const { return pidx_; }
      inline const NetExpr*get_index() const { return index_; }
      void set_index(NetExpr*idx) { delete index_; index_ = idx; }

      // A typed leaf of an unpacked struct variable or a constant-selected
      // fixed array element can drive an ordinary event probe.
      bool is_struct_event_member() const;

      // Resolve a direct member of a statically bound interface port to the
      // concrete signal in the interface-instance scope. Ordinary class
      // properties and run-time-selected interface-port arrays return nil.
      bool is_interface_member() const;
      NetNet* resolve_interface_member_signal() const;

      // An implicit event control (@* / always_comb / always_latch) obtains
      // its dependencies by recursively calling nex_input() on the process.
      // Install a short-lived collector around that walk so direct or nested
      // virtual-interface member reads can also be represented by dynamic
      // VIF watchers; their object handles do not change when a member does.
      // The elaborator is single-threaded and collectors must not be nested.
      static void set_nex_input_vif_collector(
            std::vector<const NetEProperty*>*collector);

    public: // Overridden methods
	      virtual void expr_scan(struct expr_scan_t*) const override;
	      virtual NetEProperty* dup_expr() const override;
	      virtual NetExpr* evaluate_function(const LineInfo&loc,
						 std::map<perm_string,LocalVar>&ctx) const override;
	      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
	                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*root) override;

      static void set_synthesis_vif_validity_collector(
            std::map<const NetEProperty*,NetNet*>*collector);

    private:
      NetNet*net_;
      NetExpr*expr_;
      size_t pidx_;
      NetExpr*index_;
};

/* Read the active member index of an unpacked tagged-union value. Unlike
 * packed tagged unions, unpacked union tags are object metadata rather than
 * bits in the value. */
class NetEUnionTag : public NetExpr {
    public:
      explicit NetEUnionTag(NetExpr*value);
      ~NetEUnionTag() override;

      const NetExpr*value() const { return value_; }

      void expr_scan(struct expr_scan_t*) const override;
      NetEUnionTag*dup_expr() const override;
      NexusSet*nex_input(bool rem_out = true, bool always_sens = false,
                         bool nested_func = false) const override;
      void dump(std::ostream&os) const override;

    private:
      NetExpr*value_;
};

/*
 * This class is a special (and magical) expression node type that
 * represents scope names. These can only be found as parameters to
 * NetSTask objects.
 */
class NetEScope  : public NetExpr {

    public:
      explicit NetEScope(NetScope*, ivl_type_t type = 0);
      ~NetEScope() override;

      const NetScope* scope() const;

	// An interface port binding whose member PID is a module path
	// destination: the module's view of that member is the module-local
	// shadow SIG (IEEE 1800 25.6).
      void add_vif_bind(unsigned pid, NetNet*sig)
      { vif_binds_.push_back(std::make_pair(pid, sig)); }
      const std::vector<std::pair<unsigned,NetNet*> >& vif_binds() const
      { return vif_binds_; }

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEScope* dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

    private:
      NetScope*scope_;
      std::vector<std::pair<unsigned,NetNet*> > vif_binds_;
};

/*
 * This node represents a system function call in an expression. The
 * object contains the name of the system function, which the backend
 * uses to do VPI matching.
 */
class NetESFunc  : public NetExpr {

    public:
      NetESFunc(const char*name, ivl_variable_type_t t,
		unsigned width, unsigned nprms, bool is_overridden =false);
      NetESFunc(const char*name, ivl_type_t rtype, unsigned nprms);
      NetESFunc(const char*name, ivl_type_t rtype, unsigned nprms,
		ivl_variable_type_t expr_type);
      ~NetESFunc() override;

      const char* name() const;

	/* Stable identity of this elaborated source occurrence, preserved
	 * across duplicate expression trees for VPI metadata. */
      uint64_t vpi_source_id() const { return vpi_source_id_; }

      unsigned nparms() const;
      void parm(unsigned idx, NetExpr*expr);
      NetExpr* parm(unsigned idx);
      const NetExpr* parm(unsigned idx) const;

	/* Optional true ref-output actual for compiler-known system functions.
	 * It is not an r-value parameter and is owned by this expression. */
      void set_ref_output(NetAssign_*lval);
      const NetAssign_* ref_output() const { return ref_output_; }
      void set_ref_output2(NetAssign_*lval);
      const NetAssign_* ref_output2() const { return ref_output2_; }

	/* A dynamic virtual-interface function expression can select one of
	 * several concrete interface-instance method scopes at run time. The
	 * Design owns these scopes; this expression only borrows their pointers. */
      void add_vif_method(NetScope*method);
      unsigned vif_method_count() const;
      const NetScope* vif_method(unsigned idx) const;
      void mark_vif_parm_default(unsigned idx);
      bool vif_parm_is_default(unsigned idx) const;

	// Collect event-state reads during a generated assertion disable's
	// input walk, including operands skipped by runtime short-circuiting.
      static void set_nex_input_triggered_collector(
	    std::vector<const NetESFunc*>*collector);

      virtual NetExpr* eval_tree() override;
      virtual NetExpr* evaluate_function(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const override;

      virtual ivl_variable_type_t expr_type() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void dump(std::ostream&) const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetESFunc*dup_expr() const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*root) override;

    private:
	/* Use the 32 bit ID as follows:
	 *   The lower sixteen bits are used to identify the individual
	 *   functions.
	 *
	 *   The top sixteen bits are used to indicate the number of
	 *   arguments the function can take by bit position. If more
	 *   than one bit is set the argument can take a different number
	 *   of arguments. This varies from 0 to 14 with the MSB indicating
	 *   fifteen or more (an unbounded value). For example all bit set
	 *   except for the LSB indicate 1 or more arguments are allowed.
	 */
      uint64_t vpi_source_id_;

      enum ID { NOT_BUILT_IN = 0x0,
                  /* Available in all version of Verilog/SystemVerilog. */
                ITOR   = 0x00020001,  /* $itor takes one argument. */
                RTOI   = 0x00020002,  /* $rtoi takes one argument. */
                BITSTOR = 0x00020029,  /* $bitstoreal takes one argument. */
                REALTOB = 0x0002002a,  /* $realtobits takes one argument. */
                SHORTTOB= 0x0002002b,  /* $shortrealtobits takes one argument. */
                BITSTOS = 0x0002002c,  /* $bitstoshortreal takes one argument. */
                  /* Available in Verilog 2005 and later. */
                ACOS   = 0x00020003,  /* $acos takes one argument. */
                ACOSH  = 0x00020004,  /* $acosh takes one argument. */
                ASIN   = 0x00020005,  /* $asin takes one argument. */
                ASINH  = 0x00020006,  /* $asinh takes one argument. */
                ATAN   = 0x00020007,  /* $atan takes one argument. */
                ATANH  = 0x00020008,  /* $atanh takes one argument. */
                ATAN2  = 0x00040009,  /* $atan2 takes two argument. */
                CEIL   = 0x0002000a,  /* $ceil takes one argument. */
                CLOG2  = 0x0002000b,  /* $clog2 takes one argument. */
                COS    = 0x0002000c,  /* $cos takes one argument. */
                COSH   = 0x0002000d,  /* $cosh takes one argument. */
                EXP    = 0x0002000e,  /* $exp takes one argument. */
                FLOOR  = 0x0002000f,  /* $floor takes one argument. */
                HYPOT  = 0x00040010,  /* $hypot takes two argument. */
                LN     = 0x00020011,  /* $ln takes one argument. */
                LOG10  = 0x00020012,  /* $log10 takes one argument. */
                POW    = 0x00040013,  /* $pow takes two argument. */
                SIN    = 0x00020014,  /* $sin takes one argument. */
                SINH   = 0x00020015,  /* $sinh takes one argument. */
                SQRT   = 0x00020016,  /* $sqrt takes one argument. */
                TAN    = 0x00020017,  /* $tan takes one argument. */
                TANH   = 0x00020018,  /* $tanh takes one argument. */
                  /* Added in SystemVerilog 2005 and later. */
                DIMS   = 0x00020019,  /* $dimensions takes one argument. */
                HIGH   = 0x0006001a,  /* $high takes one or two arguments. */
                INCR   = 0x0006001b,  /* $increment takes one or two arguments. */
                LEFT   = 0x0006001c,  /* $left takes one or two arguments. */
                LOW    = 0x0006001d,  /* $low takes one or two arguments. */
                RIGHT  = 0x0006001e,  /* $right takes one or two arguments. */
                SIZE   = 0x0006001f,  /* $size takes one or two arguments. */
                UPDIMS = 0x00020020,  /* $unpacked_dimensions takes one argument. */
                ISUNKN = 0x00020021,  /* $isunknown takes one argument. */
                ONEHT  = 0x00020022,  /* $onehot takes one argument. */
                ONEHT0 = 0x00020023,  /* $onehot0 takes one argument. */
                  /* Added in SystemVerilog 2009 and later. */
                CTONES = 0x00020024,  /* $countones takes one argument. */
                  /* Added in SystemVerilog 2012 and later. */
                CTBITS = 0xfffc0025,  /* $countbits takes two or more arguments. */
                  /* Added as Icarus extensions to Verilog-A. */
                ABS    = 0x00020026,  /* $abs takes one argument. */
                MAX    = 0x00040027,  /* $max takes two argument. */
                MIN    = 0x00040028,  /* $min takes two argument. */
                  /* A dummy value to properly close the enum. */
		DUMMY  = 0xffffffff };

      static bool takes_nargs_(ID func, unsigned nargs) {
	    if (nargs > 15) nargs = 15;
	    return func & (1U << (nargs + 16));
      }

      const char* name_;
      ivl_variable_type_t type_;
      std::vector<NetExpr*>parms_;
      NetAssign_*ref_output_;
      NetAssign_*ref_output2_;
      std::vector<NetScope*>vif_methods_;
      std::vector<bool>vif_default_parms_;
      bool is_overridden_;

      ID built_in_id_() const;

      NetExpr* evaluate_one_arg_(ID id, const NetExpr*arg) const;
      NetExpr* evaluate_two_arg_(ID id, const NetExpr*arg0,
					const NetExpr*arg1) const;

      static NetEConst* evaluate_rtoi_(const NetExpr*arg);
      static NetECReal* evaluate_itor_(const NetExpr*arg);
      static NetExpr* evaluate_real_conversion_(ID id, const NetExpr*arg);

      NetEConst* evaluate_clog2_(const NetExpr*arg) const;

      NetECReal* evaluate_math_one_arg_(ID id, const NetExpr*arg) const;
      NetECReal* evaluate_math_two_arg_(ID id, const NetExpr*arg0,
					       const NetExpr*arg1) const;

      NetExpr* evaluate_abs_(const NetExpr*arg) const;
      NetExpr* evaluate_min_max_(ID id, const NetExpr*arg0,
					const NetExpr*arg1) const;

	/* Constant SystemVerilog functions. */
      NetEConst* evaluate_countones_(const NetExpr*arg) const;
      NetEConst* evaluate_dimensions_(const NetExpr*arg) const;
      NetEConst* evaluate_isunknown_(const NetExpr*arg) const;
      NetEConst* evaluate_onehot_(const NetExpr*arg) const;
      NetEConst* evaluate_onehot0_(const NetExpr*arg) const;
      static NetEConst* evaluate_unpacked_dimensions_(const NetExpr*arg);

	/* This value is used as a default when the array functions are
	 * called with a single argument. */
      static const NetEConst*const_one_;

      NetEConst* evaluate_array_funcs_(ID id,
                                       const NetExpr*arg0,
                                       const NetExpr*arg1) const;
      NetEConst* evaluate_countbits_(void) const;

    public:
      bool is_built_in() const { return built_in_id_() != NOT_BUILT_IN; };

    private: // not implemented
      NetESFunc(const NetESFunc&);
      NetESFunc& operator= (const NetESFunc&);
};

/* Target-export carrier for an assignment expression. It deliberately
 * retains the system-function representation used by code generators, while
 * correcting expression sensitivity: a simple `=' does not read its l-value,
 * whereas every compound assignment does. */
class NetEAssignExpr : public NetESFunc {

    public:
      NetEAssignExpr(const char*name, ivl_variable_type_t type,
                     unsigned width, bool reads_left);

      NexusSet* nex_input(bool rem_out = true,
                          bool always_sens = false,
                          bool nested_func = false) const override;
      NetExpr* evaluate_function(const LineInfo&loc,
                          std::map<perm_string,LocalVar>&ctx) const override;
      NetEAssignExpr* dup_expr() const override;

    private:
      bool reads_left_;
};

class NetEShallowCopy : public NetExpr {
    public:
	// Make a shallow copy from arg2 into arg1.
      explicit NetEShallowCopy(NetExpr*arg1, NetExpr*arg2);
      ~NetEShallowCopy() override;

      virtual ivl_variable_type_t expr_type() const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual NetEShallowCopy* dup_expr() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;

      virtual void dump(std::ostream&os) const override;

      void expr_scan_oper1(struct expr_scan_t*) const;
      void expr_scan_oper2(struct expr_scan_t*) const;

    private:
      NetExpr*arg1_;
      NetExpr*arg2_;
};

/*
 * This class represents the ternary (?:) operator. It has 3
 * expressions, one of which is a condition used to select which of
 * the other two expressions is the result.
 */
class NetETernary  : public NetExpr {

    public:
      NetETernary(NetExpr*c, NetExpr*t, NetExpr*f, unsigned wid,
		  bool signed_flag, ivl_type_t type = nullptr);
      ~NetETernary() override;

      const netenum_t* enumeration() const override;

      const NetExpr*cond_expr() const;
      const NetExpr*true_expr() const;
      const NetExpr*false_expr() const;

      virtual NetETernary* dup_expr() const override;
      virtual NetExpr* eval_tree() override;
      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const override;
      virtual ivl_variable_type_t expr_type() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;
      virtual NetNet*synthesize(Design*, NetScope*scope, NetExpr*root) override;

    public:
      static bool test_operand_compat(ivl_variable_type_t tru, ivl_variable_type_t fal);

    private:
      NetExpr* blended_arguments_(const NetExpr*t, const NetExpr*f) const;

      NetExpr*cond_;
      NetExpr*true_val_;
      NetExpr*false_val_;
};

/*
 * This class represents a unary operator, with the single operand
 * and a single character for the operator. The operator values are:
 *
 *   ~  -- Bit-wise negation
 *   !  -- Logical negation
 *   &  -- Reduction AND
 *   |  -- Reduction OR
 *   ^  -- Reduction XOR
 *   +  --
 *   -  --
 *   A  -- Reduction NAND (~&)
 *   N  -- Reduction NOR (~|)
 *   X  -- Reduction NXOR (~^ or ^~)
 *   m  -- abs(x)  (i.e. "magnitude")
 *   v  -- Cast from real to integer (vector)
 *   2  -- Cast from real or logic (vector) to bool (vector)
 *   r  -- Cast from integer (vector) to real
 *   i  -- post-increment
 *   I  -- pre-increment
 *   d  -- post-decrement
 *   D  -- pre-decrement
 */
class NetEUnary  : public NetExpr {

    public:
      NetEUnary(char op, NetExpr*ex, unsigned wid, bool signed_flag);
      ~NetEUnary() override;

      char op() const { return op_; }
      const NetExpr* expr() const { return expr_; }
      bool two_state_part_incdec() const { return two_state_part_incdec_; }
      void two_state_part_incdec(bool flag) { two_state_part_incdec_ = flag; }
      void set_incdec_lval(NetAssign_*lval) { incdec_lval_ = lval; }

      virtual NetEUnary* dup_expr() const override;
      virtual NetExpr* eval_tree() override;
      virtual NetExpr* evaluate_function(const LineInfo&loc,
					 std::map<perm_string,LocalVar>&ctx) const override;
      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

      virtual ivl_variable_type_t expr_type() const override;
      virtual NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                                  bool nested_func = false) const override;
      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

    protected:
      char op_;
      NetExpr* expr_;

    private:
      bool two_state_part_incdec_ = false;
      NetAssign_*incdec_lval_ = nullptr;
      virtual NetExpr* eval_arguments_(const NetExpr*ex) const;
      virtual NetExpr* eval_tree_real_(const NetExpr*ex) const;
};

class NetEUBits : public NetEUnary {

    public:
      NetEUBits(char op, NetExpr*ex, unsigned wid, bool signed_flag);
      ~NetEUBits() override;

      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;

      virtual NetEUBits* dup_expr() const override;
};

class NetEUReduce : public NetEUnary {

    public:
      NetEUReduce(char op, NetExpr*ex, bool explicit_reduction = false);
      ~NetEUReduce() override;

      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;
      virtual NetEUReduce* dup_expr() const override;
      virtual ivl_variable_type_t expr_type() const override;

    private:
      bool explicit_reduction_;
      virtual NetEConst* eval_arguments_(const NetExpr*ex) const override;
      virtual NetEConst* eval_tree_real_(const NetExpr*ex) const override;
};

class NetECast : public NetEUnary {

    public:
      NetECast(char op, NetExpr*ex, unsigned wid, bool signed_flag,
	       ivl_type_t result_type = nullptr);
      ~NetECast() override;

      virtual NetNet* synthesize(Design*, NetScope*scope, NetExpr*root) override;
      virtual NetECast* dup_expr() const override;
      virtual ivl_variable_type_t expr_type() const override;
      virtual void dump(std::ostream&) const override;

    private:
      virtual NetExpr* eval_arguments_(const NetExpr*ex) const override;
};

/*
 * When a signal shows up in an expression, this type represents
 * it. From this the expression can get any kind of access to the
 * structural signal, including arrays.
 *
 * The NetESignal may refer to an array, if the word_index is
 * included. This expression calculates the index of the word in the
 * array. It may only be nil if the expression refers to the whole
 * array, and that is legal only in limited situation.
 */
class NetESignal  : public NetExpr {

    public:
      explicit NetESignal(NetNet*n);
      NetESignal(NetNet*n, NetExpr*word_index);
      ~NetESignal() override;

      void set_interface_view_type(ivl_type_t type) { set_net_type(type); }

      perm_string name() const;

      virtual NetESignal* dup_expr() const override;
      NetNet* synthesize(Design*des, NetScope*scope, NetExpr*root) override;
      NexusSet* nex_input(bool rem_out = true, bool always_sens = false,
                          bool nested_func = false) const override;
      NexusSet* nex_input_base(bool rem_out, bool always_sens, bool nested_func,
                               unsigned base, unsigned width) const;

      virtual NetExpr*evaluate_function(const LineInfo&loc,
					std::map<perm_string,LocalVar>&ctx) const override;

	// This is the expression for selecting an array word, if this
	// signal refers to an array.
      const NetExpr* word_index() const;
      void set_word_index(NetExpr*idx) { delete word_; word_ = idx; }

	// This is the width of the vector that this signal refers to.
      unsigned vector_width() const;
	// Point back to the signal that this expression node references.
      const NetNet* sig() const;
      NetNet* sig();
	// Declared vector dimensions for the signal.
      long msi() const;
      long lsi() const;

      virtual ivl_variable_type_t expr_type() const override;

      virtual void expr_scan(struct expr_scan_t*) const override;
      virtual void dump(std::ostream&) const override;

    private:
      NetNet*net_;
	// Expression to select a word from the net.
      NetExpr*word_;
};

/*
 * The Design object keeps a list of work items for processing
 * elaboration. This is the type of those work items.
 */
struct elaborator_work_item_t {
      explicit elaborator_work_item_t(Design*d)
      : des(d) { }
      virtual ~elaborator_work_item_t() { }
      virtual void elaborate_runrun() =0;
    protected:
      Design*des;
};

/*
 * This class contains an entire design. It includes processes and a
 * netlist, and can be passed around from function to function.
 */
extern void reset_synth_checked_subroutines();

class Design {

    public:
      Design();
      ~Design();

	/* We need to pass the tool delay selection for $sdf_annotate. */
      enum delay_sel_t { MIN, TYP, MAX };
      void set_delay_sel(delay_sel_t sel);
      const char* get_delay_sel() const;

	/* The flags are a generic way of accepting command line
	   parameters/flags and passing them to the processing steps
	   that deal with the design. The compilation driver sets the
	   entire flags map after elaboration is done. Subsequent
	   steps can then use the get_flag() function to get the value
	   of an interesting key. */

      void set_flags(const std::map<std::string,const char*>&f) { flags_ = f; }

      const char* get_flag(const std::string&key) const;

      NetScope* make_root_scope(perm_string name, NetScope*unit_scope,
				bool program_block, bool is_interface);
      NetScope* find_root_scope();
      std::list<NetScope*>&find_root_scopes() const;

      NetScope* make_package_scope(perm_string name, NetScope*unit_scope,
				   bool is_unit);
      std::list<NetScope*> find_package_scopes() const;

	/* Package subroutine signatures may be materialized by an early class
	 * specialization. Their bodies must wait until late class-typed signals
	 * have been repaired. */
      bool package_subroutine_bodies_ready() const;
      void set_package_subroutine_bodies_ready(bool ready);

	/* Attempt to set the precision to the specified value. If the
	   precision is already more precise, the keep the precise
	   setting. This is intended to hold the simulation precision
	   for use throughout the entire design. */

      void set_precision(int val);
      int  get_precision() const;

	/* This function takes a delay value and a scope, and returns
	   the delay value scaled to the precision of the design. */
      uint64_t scale_to_precision(uint64_t, const NetScope*)const;

	/* Look up a scope. If no starting scope is passed, then the
	   path is taken as an absolute scope name. Otherwise, the
	   scope is located starting at the passed scope and working
	   up if needed. */
      NetScope* find_scope(const hname_t&path) const;
      NetScope* find_scope(NetScope*, const hname_t&name,
                           NetScope::TYPE type = NetScope::MODULE) const;

      NetScope* find_package(perm_string name) const;

	// Note: Try to remove these versions of find_scope. Avoid
	// using these in new code, use the above forms (or
	// symbol_search) instead.
      NetScope* find_scope(const std::list<hname_t>&path) const;
      NetScope* find_scope(NetScope*, const std::list<hname_t>&path,
                           NetScope::TYPE type = NetScope::MODULE) const;

	/* These members help manage elaboration of scopes. When we
	   get to a point in scope elaboration where we want to put
	   off a scope elaboration, an object of scope_elaboration_t
	   is pushed onto the scope_elaborations list. The scope
	   elaborator will go through this list elaborating scopes
	   until the list is empty. */
      std::list<elaborator_work_item_t*>elaboration_work_list;
      void run_elaboration_work(void);

	/* Scopes whose definition attributes wait for final defparams. */
      std::vector<NetScope*> scope_attr_work_list;
	// A module statement evaluates its attributes once in the enclosing
	// scope; every concrete instance receives a private copy.
      struct scope_inst_attr_job_t {
	    const std::map<perm_string,named_pexpr_t>* source = nullptr;
	    const std::map<perm_string,PExpr*>* legacy_source = nullptr;
	    NetScope* eval_scope = nullptr;
	    std::vector<NetScope*> owners;
      };
      std::vector<scope_inst_attr_job_t> scope_inst_attr_work_list;
      void elaborate_scope_attributes();

      std::set<NetScope*> defparams_later;

	// PARAMETERS

      void run_defparams();
      void evaluate_parameters();
      void record_defparam_resolution(NetScope* source_scope,
				      const std::list<hname_t>& path,
				      NetScope* target_scope, PExpr* value);
      void check_defparam_resolutions();
	// Look for defparams that never matched, and print warnings.
      void residual_defparams();

	/* This method locates a signal, starting at a given
	   scope. The name parameter may be partially hierarchical, so
	   this method, unlike the NetScope::find_signal method,
	   handles global name binding. */

      NetNet*find_signal(NetScope*scope, pform_name_t path);

      void register_nettype_scope(const nettype_t*type, NetScope*scope);
      NetScope* find_nettype_scope(const nettype_t*type,
                                   const NetScope*context = 0) const;

      void register_interconnect(NetNet*net);
      void finalize_interconnects();

	// Functions
	/* search_up=false confines lookup to the starting scope and its
	 * imports; package-qualified calls use this downward-only form. */
      NetFuncDef* find_function(NetScope*scope, const pform_name_t&key,
				bool search_up = true);

	// Tasks
      NetScope* find_task(NetScope*scope, const pform_name_t&name,
			  bool search_up = true);

	// NODES
      void add_node(NetNode*);
      void del_node(NetNode*);

	// BRANCHES
      void add_branch(NetBranch*);

	// PROCESSES
      void add_process(NetProcTop*);
      // I5 (Phase 62m): append a process at the TAIL of procs_ (versus
      // the default prepend).  After the dll/emit double-reversal, this
      // makes the process end up FIRST in vvp's schedule_init list, so
      // its init runs BEFORE other inits.  Used for parameterized-class
      // specialization static initializers, which must run before any
      // user-class init that calls into the specialization (e.g. the
      // UVM `uvm_register_cb` pattern).
      void add_process_at_tail(NetProcTop*);
      void add_process(NetAnalogTop*);
      void delete_process(NetProcTop*);
      bool check_proc_delay() const;
      bool check_proc_synth() const;

      NetNet* find_discipline_reference(ivl_discipline_t dis, NetScope*scope);

	// Iterate over the design...
      void dump(std::ostream&) const;
      void functor(struct functor_t*);
      void join_islands(void);
      int emit(struct target_t*);

	/* Drop elaboration-only indexes/caches at the terminal code-generation
	 * boundary. The Net* design graph and all target-visible metadata remain
	 * alive. */
      void release_elaboration_caches();
      void elaborate_typedef_types();

	// This is incremented by elaboration when an error is
	// detected. It prevents code being emitted.
      unsigned errors;

      void loop_enter(const NetScope*scope = nullptr)
      {
            loop_depth++;
            loop_scopes.push_back(scope);
      }
      void loop_exit()
      {
            loop_depth--;
            if (!loop_scopes.empty()) loop_scopes.pop_back();
      }
      const NetScope* loop_scope() const
      {
            return loop_scopes.empty() ? nullptr : loop_scopes.back();
      }
      void fork_enter() { fork_loop_depths.push_back(loop_depth); }
      void fork_exit() { fork_loop_depths.pop_back(); }
      bool is_in_fork() const { return !fork_loop_depths.empty(); }
      unsigned fork_depth() const { return fork_loop_depths.size(); }
      bool jump_controls_outer_loop() const
      {
	    return is_in_fork() && loop_depth <= fork_loop_depths.back();
      }
      const std::vector<unsigned>& fork_loop_context() const
      {
	    return fork_loop_depths;
      }
      void restore_fork_loop_context(const std::vector<unsigned>&context)
      {
	    fork_loop_depths = context;
      }

      unsigned loop_depth = 0;
      std::vector<const NetScope*> loop_scopes;
      std::vector<unsigned> fork_loop_depths;

	/* Unpacked-struct member defaults are validated when their declaring
	 * pform type is elaborated, even when no variable uses the type or a
	 * whole-variable initializer suppresses the runtime default. Borrowed
	 * initializer assignments consult this cache so an invalid declaration
	 * is not elaborated (and diagnosed) a second time. The defining NetScope
	 * is part of the key because a module typedef can depend on parameters
	 * whose values differ between instances. */
      void record_struct_member_default_validation(const PExpr*expr,
						   const NetScope*scope,
						   bool valid);
      bool get_struct_member_default_validation(const PExpr*expr,
						const NetScope*scope,
						bool&valid) const;

	/* Constraint IR can be emitted repeatedly for the same parsed item
	 * while foreach bodies are unrolled or a generic class is specialized.
	 * Keep "diagnose once" state on the Design that owns the elaboration;
	 * a process-static AST-pointer cache can suppress errors in a later
	 * Design after the first parse/elaboration has finished. */
      bool mark_constraint_randc_diagnostic(const PExpr*expr);
      bool mark_constraint_real_implication_warning(const PExpr*expr);
      bool mark_randc_cycle_cap_warning(const class_type_t::prop_info_t*prop,
                                        long width);
      bool mark_constraint_order_diagnostic(const PExpr*expr);
      bool mark_constraint_dist_diagnostic(const PExpr*expr);

    private:
      /* Keep successful early defparam lookups so they can be checked
	 against the completed hierarchy after generate elaboration. */
      struct defparam_resolution_t {
	    NetScope* source_scope;
	    std::list<hname_t> path;
	    NetScope* target_scope;
	    PExpr* value;
      };
      std::list<defparam_resolution_t> defparam_resolutions_;

      NetScope* find_scope_(NetScope*, const hname_t&name,
                            NetScope::TYPE type = NetScope::MODULE) const;

      NetScope* find_scope_(NetScope*, const std::list<hname_t>&path,
                            NetScope::TYPE type = NetScope::MODULE) const;

	// Keep a tree of scopes. The NetScope class handles the wide
	// tree and per-hop searches for me.
      std::list<NetScope*>root_scopes_;

	// Keep a map of all the elaborated packages. Note that
	// packages do not nest.
      std::map<perm_string,NetScope*>packages_;
      std::map<const nettype_t*,std::vector<NetScope*> >nettype_scopes_;
      std::vector<NetNet*>interconnect_nets_;

	// List the nodes in the design.
      NetNode*nodes_;
	// These are in support of the node functor iterator.
      NetNode*nodes_functor_cur_;
      NetNode*nodes_functor_nxt_;

	// List the branches in the design.
      NetBranch*branches_;

	// List the processes in the design.
      NetProcTop*procs_;
      NetProcTop*procs_idx_;

	// List the ANALOG processes in the design.
      NetAnalogTop*aprocs_;

	// Map of discipline take to NetNet for the reference node.
      std::map<perm_string,NetNet*>discipline_references_;

	// Map the design arguments to values.
      std::map<std::string,const char*> flags_;

      int des_precision_;
      delay_sel_t des_delay_sel_;

      std::map<std::pair<const PExpr*,const NetScope*>,bool>
	    struct_member_default_validations_;
      std::set<const PExpr*> constraint_randc_diagnostic_sites_;
      std::set<const PExpr*> constraint_real_implication_warning_sites_;
      std::map<const class_type_t::prop_info_t*,std::set<long> >
            randc_cycle_cap_warning_sites_;
      std::set<const PExpr*> constraint_order_diagnostic_sites_;
      std::set<const PExpr*> constraint_dist_diagnostic_sites_;
      bool package_subroutine_bodies_ready_;

    private: // not implemented
      Design(const Design&);
      Design& operator= (const Design&);
};


/* =======
 */

inline bool operator == (const Link&l, const Link&r)
{ return l.is_equal(r); }

inline bool operator != (const Link&l, const Link&r)
{ return ! l.is_equal(r); }

/* Connect the pins of two nodes together. Either may already be
   connected to other things, connect is transitive. */
extern void connect(Link&, Link&);

/* Return true if l and r are connected. */
inline bool connected(const Link&l, const Link&r)
{ return l.is_linked(r); }

/* Return the number of signals in the nexus. */
extern unsigned count_signals(const Link&pin);

/* Find the next link that is an output into the nexus. */
extern Link* find_next_output(Link*lnk);

/* Find the signal connected to the given node pin. There should
   always be exactly one signal. The bidx parameter gets filled with
   the signal index of the Net, in case it is a vector. */
const NetNet* find_link_signal(const NetObj*net, unsigned pin,
			       unsigned&bidx);

inline std::ostream& operator << (std::ostream&o, const NetExpr&exp)
{ exp.dump(o); return o; }

extern std::ostream& operator << (std::ostream&, NetNet::Type);

/*
 * Manipulator to dump a scope complete path to the output. The
 * manipulator is "scope_path" and works like this:
 *
 *   out << .... << scope_path(sc) << ... ;
 */
struct __ScopePathManip { const NetScope*scope; };
inline __ScopePathManip scope_path(const NetScope*scope)
{ __ScopePathManip tmp; tmp.scope = scope; return tmp; }

extern std::ostream& operator << (std::ostream&o, __ScopePathManip);

struct __ObjectPathManip { const NetObj*obj; };
inline __ObjectPathManip scope_path(const NetObj*obj)
{ __ObjectPathManip tmp; tmp.obj = obj; return tmp; }

extern std::ostream& operator << (std::ostream&o, __ObjectPathManip);

/*
 * If this link has a nexus_ pointer, then it is the last Link in the
 * list. next_nlink() returns 0 for the last Link.
 */
inline Link* Link::next_nlink()
{
      if (nexus_) return 0;
      else return next_;
}

inline const Link* Link::next_nlink() const
{
      if (nexus_) return 0;
      else return next_;
}

inline NetPins*Link::get_obj()
{
      if (pin_zero_)
	    return node_;
      Link*tmp = this - pin_;
      assert(tmp->pin_zero_);
      return tmp->node_;
}

inline const NetPins*Link::get_obj() const
{
      if (pin_zero_)
	    return node_;
      const Link*tmp = this - pin_;
      assert(tmp->pin_zero_);
      return tmp->node_;
}

inline unsigned Link::get_pin() const
{
      if (pin_zero_)
	    return 0;
      else
	    return pin_;
}

#undef ENUM_UNSIGNED_INT
#endif /* IVL_netlist_H */

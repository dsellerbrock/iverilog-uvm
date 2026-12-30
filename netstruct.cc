/*
 * Copyright (c) 2011-2022 Stephen Williams (steve@icarus.com)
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

# include  "netlist.h"
# include  "netclass.h"
# include  "netdarray.h"
# include  "netparray.h"
# include  "netscalar.h"
# include  "netstruct.h"
# include  "netvector.h"
# include  <iostream>

# include  "ivl_assert.h"

using namespace std;

static bool net_type_contains_dynamic_(ivl_type_t type)
{
      if (dynamic_cast<const netdarray_t*>(type)
	  || dynamic_cast<const netclass_t*>(type)
	  || dynamic_cast<const netstring_t*>(type))
	    return true;

      if (const netarray_t*array = dynamic_cast<const netarray_t*>(type))
	    return net_type_contains_dynamic_(array->element_type());

      if (const netstruct_t*record = dynamic_cast<const netstruct_t*>(type)) {
	    for (const netstruct_t::member_t&member : record->members())
		  if (net_type_contains_dynamic_(member.net_type))
			return true;
      }
      return false;
}

static bool net_type_contains_chandle_(ivl_type_t type)
{
      if (type == &netvector_t::chandle_type)
	    return true;

      if (const netarray_t*array = dynamic_cast<const netarray_t*>(type))
	    return net_type_contains_chandle_(array->element_type());

      if (const netstruct_t*record = dynamic_cast<const netstruct_t*>(type)) {
	    for (const netstruct_t::member_t&member : record->members())
		  if (net_type_contains_chandle_(member.net_type))
			return true;
	    return false;
      }

      return false;
}

netstruct_t::netstruct_t()
: union_(false), packed_(false), signed_(false)
{
}

netstruct_t::~netstruct_t()
{
      for (member_t&member : members_)
	    delete member.default_expr;
}

void netstruct_t::union_flag(bool flag)
{
	// This MUST be called before any members are pushed into the
	// definition. This is because the append relies on this flag
	// being accurate.
      ivl_assert(*this, members_.empty());
      union_ = flag;
}

void netstruct_t::tagged_flag(bool flag)
{
      // Marks a `union tagged`. For packed tagged unions the tag is part
      // of the value itself, above the shared member payload. Unpacked
      // tagged unions carry the same metadata in their runtime value.
      tagged_ = flag;
}

void netstruct_t::soft_union_flag(bool flag)
{
      ivl_assert(*this, members_.empty());
      soft_union_ = flag;
}

unsigned netstruct_t::tag_bits() const
{
      if (members_.empty()) return 0;
      unsigned n = (unsigned)members_.size();
      unsigned b = 0;
      while ((1u << b) < n) b++;
      return b ? b : 1;
}

unsigned netstruct_t::member_index(perm_string name) const
{
      for (unsigned i = 0; i < members_.size(); i++)
            if (members_[i].name == name) return i;
      return (unsigned)-1;
}

void netstruct_t::packed(bool flag)
{
      ivl_assert(*this, members_.empty());
      packed_ = flag;
}

bool netstruct_t::has_member_defaults() const
{
      for (const member_t&memb : members_) {
	    if (memb.has_default) return true;
	    const netstruct_t*sub = dynamic_cast<const netstruct_t*>(memb.net_type);
	    if (sub && !sub->packed() && sub->has_member_defaults()) return true;
      }
      return false;
}

void netstruct_t::append_member(Design*des, const netstruct_t::member_t&val)
{
      ivl_assert(*this, val.net_type);

	// IEEE 1800-2017/2023 7.3.2 forbids dynamic types in untagged
	// unions, including aggregates containing dynamic members.
      if (union_ && !tagged_ && net_type_contains_dynamic_(val.net_type)) {
	    cerr << get_fileline() << ": error: dynamic type is not permitted "
		 << "in untagged union member '" << val.name
		 << "' (IEEE 1800-2017/2023 7.3.2)." << endl;
	    des->errors += 1;
      }

	// IEEE 1800-2017/2023 6.14 excludes chandle from packed types and
	// untagged unions. Check the elaborated member type so typedefs and
	// aggregate/array wrappers cannot hide a chandle.
      if ((packed_ || (union_ && !tagged_))
	  && net_type_contains_chandle_(val.net_type)) {
	    cerr << get_fileline() << ": error: chandle is not permitted in a "
		 << (packed_ ? "packed type" : "untagged union")
		 << " (IEEE 1800-2017/2023 6.14)." << endl;
	    des->errors += 1;
	}

      members_.push_back(val);
      if (packed_) {
	    if (! members_.back().net_type->packed()) {
		  cerr << get_fileline() << ": error: "
		       << "Member " << members_.back().name
		       << " of packed struct/union"
		       << " must be packed." << endl;
		  des->errors += 1;
	    }
      }
      if (union_ && packed_ && !soft_union_ && !tagged_ && members_.size() > 1) {
	    unsigned long expect_wid = members_.front().net_type->packed_width();
	    unsigned long got_wid = members_.back().net_type->packed_width();
	    if (expect_wid != got_wid) {
		  cerr << get_fileline() << ": error: "
		       << "Member " << val.name
		       << " of packed union"
		       << " is " << got_wid
		       << " bits, expecting " << expect_wid << " bits." << endl;
		  des->errors += 1;
	    }
      }
}

const netstruct_t::member_t* netstruct_t::packed_member(perm_string name, unsigned long&off) const
{
      unsigned long count_off = 0;
      for (size_t idx = members_.size() ; idx > 0 ; idx -= 1) {
	    if (members_[idx-1].name == name) {
		  off = count_off;
		  return &members_[idx-1];
	    }
	      // If this is not a union, then the members are lined up
	      // from LSB to MSB.  If this is a union, then all
	      // members are at offset 0.
	    if (!union_)
		  count_off += members_[idx-1].net_type->packed_width();
      }

      return 0;
}

long netstruct_t::packed_width(void) const
{
      if (! packed_)
	    return -1;

	// Soft and tagged packed unions use the largest member width.
	// A tagged union additionally stores the discriminant at the MSB.
	if (union_) {
	    long width = members_.front().net_type->packed_width();
	    if (soft_union_ || tagged_)
		  for (size_t idx = 1; idx < members_.size(); idx += 1)
			if (members_[idx].net_type->packed_width() > width)
			      width = members_[idx].net_type->packed_width();
	    return width + (tagged_ ? tag_bits() : 0);
	}

	// The width of a packed struct is the sum of member widths.
      long res = 0;
      for (size_t idx = 0 ; idx < members_.size() ; idx += 1)
	    res += members_[idx].net_type->packed_width();

      return res;
}

netranges_t netstruct_t::slice_dimensions() const
{
      netranges_t tmp;
      tmp .push_back(netrange_t(packed_width()-1, 0));
      return tmp;
}

ivl_variable_type_t netstruct_t::base_type() const
{
      if (! packed_)
	    return IVL_VT_NO_TYPE;

      for (size_t idx = 0 ;  idx < members_.size() ; idx += 1) {
	    // A void tagged-union member has no payload and does not
	    // determine the state type of the packed representation.
	    if (union_ && tagged_ && members_[idx].data_type() == IVL_VT_VOID)
		  continue;
	    if (members_[idx].data_type() != IVL_VT_BOOL)
		  return members_[idx].data_type();
      }

      return IVL_VT_BOOL;
}

bool netstruct_t::test_compatibility(ivl_type_t that) const
{
      if (!packed_)
	    return test_equivalence(that);

      return packed_type_compatible(that);
}

bool netstruct_t::test_equivalence(ivl_type_t that) const
{
      if (!packed_) {
	    if (this == that)
		  return true;
	    const netstruct_t*other = dynamic_cast<const netstruct_t*>(that);
	    if (!other || other->packed())
		  return false;
	    if (!definition_ || !other->definition_)
		  return false;
	    return definition_ == other->definition_
		  && owner_identity_ == other->owner_identity_;
      }

      return packed_types_equivalent(this, that);
}

#ifndef IVL_netstruct_H
#define IVL_netstruct_H
/*
 * Copyright (c) 2011-2025 Stephen Williams (steve@icarus.com)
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

# include  "LineInfo.h"
# include  <vector>
# include  "ivl_target.h"
# include  "nettypes.h"
# include  "property_qual.h"
# include  <string>

class Design;
class NetExpr;

class netstruct_t : public LineInfo, public ivl_type_s {

    public:
      struct member_t {
	    perm_string name;
	    ivl_type_t net_type;
	    perm_string interface_modport;
	      // The typedef aliases the member was declared with, outermost
	      // first, for VPI (IEEE 1800-2023 37.25 detail 1).
	    std::vector<perm_string> typedef_aliases;
	    property_qualifier_t qualifier = property_qualifier_t::make_none();
	      // The member's declaration has an initial assignment (7.2.2).
	    bool has_default = false;
	      // The validated, member-typed default expression for the scope in
	      // which this aggregate specialization was elaborated, or null.
	    NetExpr*default_expr = 0;
	    inline ivl_variable_type_t data_type() const
	    { return net_type->base_type(); };
	    bool get_signed() const
	    { return net_type->get_signed(); }
      };

    public:
      netstruct_t();
      ~netstruct_t() override;

	// If this is a union (instead of struct) then this flag is
	// set. We handle union and struct together because they are
	// so similar.
      void union_flag(bool);
      bool union_flag(void) const;

      void soft_union_flag(bool);
      bool soft_union_flag(void) const;

	// Phase 63b/B7: marks a `union tagged` (vs plain union).
	// When set, packed_width() includes ceil(log2(member_count))
	// tag bits at the MSB, and member access codegen sets the
	// tag on write / checks the tag on case-matches dispatch.
      void tagged_flag(bool);
      bool tagged_flag(void) const;
      unsigned tag_bits() const;
      // Index of a member by name (0..N-1), or (unsigned)-1 if not found.
      unsigned member_index(perm_string name) const;

	/* Preserve nominal provenance for every record. IEEE 1800 type matching
	 * is stricter than packed-type equivalence, so two declarations must not
	 * alias merely because their visible shapes happen to match. */
      void set_nominal_identity(const void*definition,
				const std::string&owner)
      { definition_ = definition; owner_identity_ = owner; }
      const void* nominal_definition() const { return definition_; }
      const std::string& nominal_owner_identity() const
      { return owner_identity_; }
      void set_typedef_type_name(const std::string&name) const
      { if (typedef_type_name_.empty()) typedef_type_name_ = name; }
      const std::string& typedef_type_name() const
      { return typedef_type_name_; }

      void packed(bool flag);
      bool packed(void) const override;

        // When the struct is accessed as a primary it can be signed or unsigned
      void set_signed(bool flag) { signed_ = flag; }
      bool get_signed(void) const override { return signed_; }

	// Append a new member to the struct/union. This must be done
	// after the union_flag and packed settings are set. This
	// function does error checking, and the "des" argument is
	// only present so that it can set error flags.
      void append_member(Design*des, const member_t&);

	// Given the name of a member, return a pointer to the member
	// description, and set the off value to be the offset into
	// the packed value where the member begins.
      const struct member_t* packed_member(perm_string name, unsigned long&off) const;
      const std::vector<member_t>& members() const { return members_; }
	// True when a member, or a member of a nested unpacked struct,
	// has an initial assignment in its declaration (7.2.2).
      bool has_member_defaults() const;

	// Return the width (in bits) of the packed record, or -1 if
	// the record is not packed.
      long packed_width() const override;
      netranges_t slice_dimensions() const override;

	// Return the base type of the packed record, or
	// IVL_VT_NO_TYPE if the record is not packed.
      ivl_variable_type_t base_type() const override;

    private:
      bool test_compatibility(ivl_type_t that) const override;
      bool test_equivalence(ivl_type_t that) const override;

    private:
      bool union_;
      bool packed_;
      bool signed_;
      bool tagged_ = false;
      bool soft_union_ = false;
      const void*definition_ = nullptr;
      std::string owner_identity_;
      mutable std::string typedef_type_name_;
      std::vector<member_t>members_;
};

inline bool netstruct_t::union_flag(void) const { return union_; }
inline bool netstruct_t::soft_union_flag(void) const { return soft_union_; }
inline bool netstruct_t::packed(void) const { return packed_; }
inline bool netstruct_t::tagged_flag(void) const { return tagged_; }

#endif /* IVL_netstruct_H */

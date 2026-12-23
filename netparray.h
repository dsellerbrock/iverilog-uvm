#ifndef IVL_netarray_H
#define IVL_netarray_H
/*
 * Copyright (c) 2012-2025 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2012 / Stephen Williams (steve@icarus.com)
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
 *    Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA
 */

# include  "nettypes.h"
# include  <vector>
# include  <string>

/*
 * Arrays with static dimensions (packed and unpacked) share this
 * common base type.
 */
class netsarray_t : public netarray_t {

    public:
      explicit netsarray_t(const netranges_t&packed, ivl_type_t etype);
      ~netsarray_t() override;

    public:
	// Virtual methods from the ivl_type_s type...

    public:
      inline const netranges_t& static_dimensions() const
      { return dims_; }

    private:
      netranges_t dims_;

};

inline netsarray_t::netsarray_t(const netranges_t&pd, ivl_type_t etype)
: netarray_t(etype), dims_(pd)
{
}

/*
 * Packed arrays.
 */
class netparray_t : public netsarray_t {

    public:
      explicit netparray_t(const netranges_t&packed, ivl_type_t etype);
      ~netparray_t() override;

    public:
	// The typedef name that owns this packed-array dimension layer, if any.
      void set_typedef_type_name(const std::string&name) const
      { if (typedef_type_name_.empty()) typedef_type_name_ = name; }
      const std::string& typedef_type_name() const
      { return typedef_type_name_; }

	// The lexical typedef chain carried on the edge to this array's
	// element, outermost first and including the defining name.
      void set_element_typedef_aliases(const std::vector<std::string>&names)
      { if (element_typedef_aliases_.empty()) element_typedef_aliases_ = names; }
      const std::vector<std::string>& element_typedef_aliases() const
      { return element_typedef_aliases_; }

	// Virtual methods from the ivl_type_s type...
      bool packed(void) const override;
      long packed_width(void) const override;
      netranges_t slice_dimensions() const override;

    private:
      mutable std::string typedef_type_name_;
      std::vector<std::string> element_typedef_aliases_;
      bool test_compatibility(ivl_type_t that) const override;
      bool test_equivalence(ivl_type_t that) const override;
};

inline netparray_t::netparray_t(const netranges_t&pd, ivl_type_t etype)
: netsarray_t(pd, etype)
{
}

/*
 * Unpacked arrays are very similar, but lack packed slices.
 */
class netuarray_t : public netsarray_t {

    public:
      explicit netuarray_t(const netranges_t&packed, ivl_type_t etype);
      ~netuarray_t() override;

    public:
	// The typedef name that owns this fixed-array dimension layer, if any.
      void set_typedef_type_name(const std::string&name) const
      { if (typedef_type_name_.empty()) typedef_type_name_ = name; }
      const std::string& typedef_type_name() const
      { return typedef_type_name_; }

	// The lexical typedef chain carried on the edge to this array's
	// element, outermost first and including the defining name.
      void set_element_typedef_aliases(const std::vector<std::string>&names)
      { if (element_typedef_aliases_.empty()) element_typedef_aliases_ = names; }
      const std::vector<std::string>& element_typedef_aliases() const
      { return element_typedef_aliases_; }

	// Variable declarator dimensions form an anonymous outer layer.
      void mark_declarator_outer() { declarator_outer_ = true; }
      bool is_declarator_outer() const { return declarator_outer_; }

	// Virtual methods from the ivl_type_s type...
      netranges_t slice_dimensions() const override;

    private:
      bool test_equivalence(ivl_type_t that) const override;

      mutable std::string typedef_type_name_;
      std::vector<std::string> element_typedef_aliases_;
      bool declarator_outer_ = false;
};

inline netuarray_t::netuarray_t(const netranges_t&pd, ivl_type_t etype)
: netsarray_t(pd, etype)
{
}

#endif /* IVL_netarray_H */

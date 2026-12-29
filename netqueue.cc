/*
 * Copyright (c) 2014-2020 Stephen Williams (steve@icarus.com)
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

# include  "netqueue.h"
# include  <iostream>

using namespace std;

netqueue_t::netqueue_t(ivl_type_t vec, long max_idx, bool assoc_compat,
		       ivl_type_t assoc_index_type)
: netdarray_t(vec), max_idx_(max_idx), assoc_compat_(assoc_compat),
  assoc_index_type_(assoc_index_type), assoc_wildcard_(false)
{
}

netqueue_t::netqueue_t(ivl_type_t vec, long max_idx, bool assoc_compat,
		       ivl_type_t assoc_index_type, bool assoc_wildcard)
: netdarray_t(vec), max_idx_(max_idx), assoc_compat_(assoc_compat),
  assoc_index_type_(assoc_index_type), assoc_wildcard_(assoc_wildcard)
{
}

netqueue_t::~netqueue_t()
{
}

ivl_variable_type_t netqueue_t::base_type() const
{
      return IVL_VT_QUEUE;
}

bool netqueue_t::test_equivalence(ivl_type_t that) const
{
      const netqueue_t*that_queue = dynamic_cast<const netqueue_t*>(that);
      if (!that_queue || assoc_compat_ != that_queue->assoc_compat_)
	    return false;
      /* IEEE 1800-2017/2023 6.22.1: a queue upper bound does not change
	 the queue type, so [$:2] and [$:4] remain equivalent. */
      if (!element_type()->type_equivalent(that_queue->element_type()))
	    return false;
      if (!assoc_compat_)
	    return true;
      if (assoc_wildcard_ != that_queue->assoc_wildcard_)
	    return false;
      if (assoc_wildcard_)
	    return true;
      if (!assoc_index_type_ || !that_queue->assoc_index_type_)
	    return true;
      return assoc_index_type_->type_equivalent(that_queue->assoc_index_type_)
	    && that_queue->assoc_index_type_->type_equivalent(assoc_index_type_);
}

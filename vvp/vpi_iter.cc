/*
 * Copyright (c) 1999-2012 Stephen Williams (steve@icarus.com)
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
 * Find here the methods functions in support of iterator objects.
 */

# include  "vpi_priv.h"
# include  <cstdlib>
# include  <cassert>
# include  "ivl_alloc.h"

static int iterator_free_object(vpiHandle ref)
{
      struct __vpiIterator*hp = dynamic_cast<__vpiIterator*>(ref);
      assert(hp);

      if (hp->free_args_flag)
	    free(hp->args);

      delete hp;
      return 1;
}

__vpiIterator::__vpiIterator() : reference(0)
{ }

vpiHandle __vpiIterator::vpi_handle(int code)
{
      if (code == vpiUse) return reference;
      return __vpiHandle::vpi_handle(code);
}

__vpiHandle::free_object_fun_t __vpiIterator::free_object_fun(void)
{ return &iterator_free_object; }

vpiHandle vpip_make_iterator(unsigned nargs, vpiHandle*args,
			     bool free_args_flag)
{
      struct __vpiIterator*res = new __vpiIterator;
      res->args = args;
      res->nargs = nargs;
      res->next  = 0;

      res->free_args_flag = free_args_flag;

      return res;
}

vpiHandle vpip_make_range(int left, int right)
{
      return new __vpiRange(left, right);
}

vpiHandle __vpiRange::vpi_handle(int code)
{
      if (empty) return 0;
      switch (code) {
          case vpiLeftRange: return &left;
          case vpiRightRange: return &right;
      }
      return 0;
}

int __vpiRange::vpi_get(int code)
{
      if (code == vpiSize)
	    return empty ? 0 : std::llabs(int64_t(left.get_value()) - right.get_value()) + 1;
      return __vpiHandle::vpi_get(code);
}

/*
 * The vpi_scan function only applies to iterators. It returns the
 * next vpiHandle in the iterated list.
 */
vpiHandle vpi_scan(vpiHandle ref)
{
      if (ref == 0) {
	    fprintf(stderr, "ERROR: NULL handle passed to vpi_scan.\n");
	    assert(0);
	    return 0;
      }

      if (struct __vpiIterator*hp = dynamic_cast<__vpiIterator*>(ref)) {
	    if ((hp->frame_binding && !hp->frame_binding->active)
		|| hp->next == hp->nargs) {
		  vpi_free_object(ref);
		  return 0;
	    }

	    return hp->args[hp->next++];
      }

      return ref->vpi_index(0);
}

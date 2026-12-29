#ifndef IVL_cov_cross_dag_H
#define IVL_cov_cross_dag_H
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

# include  <algorithm>
# include  <cstdint>
# include  <map>
# include  <utility>
# include  <vector>

/* Ordered decision DAG for sets of sparse cross-bin tuples (#4255).
 * Every node sits at one axis depth. Edges are disjoint inclusive
 * (term, lo, hi) identity intervals pointing to suffixes at depth+1.
 * Node 0 is the empty set; node 1 is the universal suffix leaf. */
class cov_cross_dag_t {
    public:
      struct span_t {
	    unsigned term;
	    uint64_t lo;
	    uint64_t hi;
	    span_t(unsigned t = 0, uint64_t l = 0, uint64_t h = 0)
		  : term(t), lo(l), hi(h) { }
      };
      typedef std::vector<span_t> axis_t;
      struct edge_t {
	    unsigned term;
	    uint64_t lo;
	    uint64_t hi;
	    int child;
      };
      struct node_t {
	    int depth;
	    long double count;
	    std::vector<edge_t> edges;
      };

      explicit cov_cross_dag_t(unsigned n_dims) : ndims_(n_dims)
      {
	    nodes_.resize(2);
	    nodes_[0].depth = -1;
	    nodes_[0].count = 0.0L;
	    nodes_[1].depth = (int)ndims_;
	    nodes_[1].count = 1.0L;
      }

      unsigned dimensions() const { return ndims_; }
      int empty() const { return 0; }
      int universal() const { return 1; }

      const node_t&node(int id) const { return nodes_[id]; }
      long double count(int id) const { return nodes_[id].count; }

      int make_node(int depth, std::vector<edge_t> edges)
      {
	    std::sort(edges.begin(), edges.end(),
		  [](const edge_t&a, const edge_t&b) {
			if (a.term != b.term) return a.term < b.term;
			if (a.lo != b.lo) return a.lo < b.lo;
			if (a.hi != b.hi) return a.hi < b.hi;
			return a.child < b.child;
		  });
	    std::vector<edge_t> out;
	    for (const auto&edge : edges) {
		  if (!edge.child || edge.lo > edge.hi) continue;
		  if (!out.empty() && out.back().term == edge.term
			&& out.back().child == edge.child
			&& (edge.lo <= out.back().hi
			    || (out.back().hi != UINT64_MAX
				&& edge.lo == out.back().hi + 1))) {
			if (edge.hi > out.back().hi) out.back().hi = edge.hi;
		  } else {
			out.push_back(edge);
		  }
	    }
	    if (out.empty()) return 0;
	    node_t node;
	    node.depth = depth;
	    node.count = 0.0L;
	    node.edges.swap(out);
	    for (const auto&edge : node.edges)
		  node.count += ((long double)(edge.hi - edge.lo) + 1.0L)
			* nodes_[edge.child].count;
	    nodes_.push_back(node);
	    return (int)nodes_.size() - 1;
      }

      int make_product(const std::vector<axis_t>&axes)
      {
	    if (axes.size() != ndims_) return 0;
	    int child = 1;
	    for (unsigned dim = ndims_; dim > 0; dim -= 1) {
		  axis_t normalized = axes[dim - 1];
		  normalize_axis_(normalized);
		  if (normalized.empty()) return 0;
		  std::vector<edge_t> edges;
		  for (const auto&span : normalized)
			edges.push_back({span.term, span.lo, span.hi, child});
		  child = make_node((int)dim - 1, edges);
		  if (!child) return 0;
	    }
	    return child;
      }

      int make_point(const std::vector<span_t>&point)
      {
	    if (point.size() != ndims_) return 0;
	    std::vector<axis_t> axes(ndims_);
	    for (unsigned dim = 0; dim < ndims_; dim += 1)
		  axes[dim].push_back(point[dim]);
	    return make_product(axes);
      }

      static void normalize_axis_(axis_t&axis)
      {
	    std::sort(axis.begin(), axis.end(),
		  [](const span_t&a, const span_t&b) {
			if (a.term != b.term) return a.term < b.term;
			if (a.lo != b.lo) return a.lo < b.lo;
			return a.hi < b.hi;
		  });
	    axis_t out;
	    for (const auto&span : axis) {
		  if (span.lo > span.hi) continue;
		  if (!out.empty() && out.back().term == span.term
			&& (span.lo <= out.back().hi
			    || (out.back().hi != UINT64_MAX
				&& span.lo == out.back().hi + 1))) {
			if (span.hi > out.back().hi) out.back().hi = span.hi;
		  } else {
			out.push_back(span);
		  }
	    }
	    axis.swap(out);
      }

      int uni(int a, int b)
      {
	    return combine_(a, b, 'O');
      }
      int inter(int a, int b)
      {
	    return combine_(a, b, 'A');
      }
      int diff(int a, int b)
      {
	    return combine_(a, b, 'D');
      }

    private:
      int combine_(int a, int b, char op)
      {
	    if (op == 'O') {
		  if (!a) return b;
		  if (!b) return a;
		  if (a == b) return a;
		  if (a == 1 || b == 1) return 1;
	    } else if (op == 'A') {
		  if (!a || !b) return 0;
		  if (a == b) return a;
		  if (a == 1) return b;
		  if (b == 1) return a;
	    } else {
		  if (!a || a == b) return 0;
		  if (!b) return a;
		  if (b == 1) return 0;
	    }
	    uint64_t key = ((uint64_t)(unsigned)a << 32) | (unsigned)b;
	    std::map<uint64_t,int>&memo = op == 'O' ? union_memo_
		  : op == 'A' ? inter_memo_ : diff_memo_;
	    auto found = memo.find(key);
	    if (found != memo.end()) return found->second;
	    const node_t&na = nodes_[a];
	    const node_t&nb = nodes_[b];
	    int depth = na.depth;
	    std::vector<edge_t> out;
	    size_t ia = 0, ib = 0;
	    while (ia < na.edges.size() || ib < nb.edges.size()) {
		  unsigned term;
		  if (ib >= nb.edges.size()) term = na.edges[ia].term;
		  else if (ia >= na.edges.size()) term = nb.edges[ib].term;
		  else term = std::min(na.edges[ia].term, nb.edges[ib].term);
		  size_t ja = ia;
		  while (ja < na.edges.size()
			 && na.edges[ja].term == term) ja += 1;
		  size_t jb = ib;
		  while (jb < nb.edges.size()
			 && nb.edges[jb].term == term) jb += 1;
		  std::vector<unsigned __int128> cuts;
		  for (size_t k = ia; k < ja; k += 1) {
			cuts.push_back((unsigned __int128)na.edges[k].lo);
			cuts.push_back((unsigned __int128)na.edges[k].hi + 1);
		  }
		  for (size_t k = ib; k < jb; k += 1) {
			cuts.push_back((unsigned __int128)nb.edges[k].lo);
			cuts.push_back((unsigned __int128)nb.edges[k].hi + 1);
		  }
		  std::sort(cuts.begin(), cuts.end());
		  cuts.erase(std::unique(cuts.begin(), cuts.end()),
			     cuts.end());
		  size_t pa = ia, pb = ib;
		  for (size_t k = 0; k + 1 < cuts.size(); k += 1) {
			if (cuts[k] == cuts[k + 1]) continue;
			unsigned __int128 lo128 = cuts[k];
			unsigned __int128 hi128 = cuts[k + 1] - 1;
			while (pa < ja
			       && (unsigned __int128)na.edges[pa].hi < lo128)
			      pa += 1;
			while (pb < jb
			       && (unsigned __int128)nb.edges[pb].hi < lo128)
			      pb += 1;
			int ca = 0, cb = 0;
			if (pa < ja
			    && (unsigned __int128)na.edges[pa].lo <= lo128
			    && (unsigned __int128)na.edges[pa].hi >= hi128)
			      ca = na.edges[pa].child;
			if (pb < jb
			    && (unsigned __int128)nb.edges[pb].lo <= lo128
			    && (unsigned __int128)nb.edges[pb].hi >= hi128)
			      cb = nb.edges[pb].child;
			int child = combine_(ca, cb, op);
			if (!child) continue;
			uint64_t lo = (uint64_t)lo128;
			uint64_t hi = (uint64_t)hi128;
			if (!out.empty() && out.back().term == term
			      && out.back().child == child
			      && (lo <= out.back().hi
				  || (out.back().hi != UINT64_MAX
				      && lo == out.back().hi + 1))) {
			      if (hi > out.back().hi) out.back().hi = hi;
			} else {
			      out.push_back({term, lo, hi, child});
			}
		  }
		  ia = ja;
		  ib = jb;
	    }
	    int result = make_node(depth, out);
	    memo[key] = result;
	    return result;
      }

      unsigned ndims_;
      std::vector<node_t> nodes_;
      std::map<uint64_t,int> union_memo_;
      std::map<uint64_t,int> inter_memo_;
      std::map<uint64_t,int> diff_memo_;
};

#endif

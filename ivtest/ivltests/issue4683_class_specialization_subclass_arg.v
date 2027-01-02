class cfg0; int n; endclass
class cfg_c #(int H = 32) extends cfg0; endclass
class seqr0 #(type C = cfg0); C cfg; endclass
class seq0 #(type C = cfg0, type S = seqr0); S p; C cfg;
  function void pre(); cfg = p.cfg; endfunction
endclass
class pseqr #(int H = 32) extends seqr0 #(cfg_c#(H)); endclass
class pseq #(int H = 32) extends seq0 #(cfg_c#(H), pseqr#(H)); endclass
module t;
  pseq #(16) s = new; pseqr #(16) q = new; cfg_c #(16) c = new;
  initial begin c.n = 7; q.cfg = c; s.p = q; s.pre(); $display("ok %0d", s.cfg.n); $display("PASSED"); end
endmodule

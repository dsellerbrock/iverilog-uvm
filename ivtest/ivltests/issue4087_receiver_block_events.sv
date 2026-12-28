class Base;
  int value;
  virtual task run(int mode);
    value = 1 + mode;
    if (mode == 2) disable run;
  endtask
endclass

class Derived extends Base;
  task run(int mode);
    value = 7 + mode;
  endtask
endclass

class Watched;
  int value;
  task hit(int mode);
    value = 1 + mode;
    if (mode == 2) disable hit;
  endtask
endclass

class Owner;
  int val;
  Watched watched;
  Watched alias_watched;
  covergroup cg @@(begin watched.hit or begin alias_watched.hit);
    cp: coverpoint val { bins zero = {0}; bins one = {1}; bins two = {2}; }
  endgroup
  covergroup ce @@(end watched.hit or end alias_watched.hit);
    cp: coverpoint val { bins zero = {0}; bins one = {1}; bins two = {2}; }
  endgroup
  function new(Watched w);
    watched = w;
    alias_watched = w;
    cg = new;
    ce = new;
  endfunction
endclass

class StaticTarget;
  static int value;
  static task touch();
    value = 1;
  endtask
endclass

module issue4087_receiver_block_events;
  Base obj, alias_obj, other, sel, alias_sel;
  Derived d;
  Watched w1, w2;
  Owner o1, o2;
  StaticTarget st;
  int mode;
  int samples;

  function int sample_value();
    samples = samples + 1;
    return mode;
  endfunction

  covergroup cg_b @@(begin sel.run or begin alias_sel.run);
    cp: coverpoint sample_value() {
      bins zero = {0}; bins one = {1}; bins two = {2}; bins seven = {7};
    }
  endgroup

  covergroup cg_e @@(end sel.run or end alias_sel.run);
    cp: coverpoint mode {
      bins zero = {0}; bins one = {1}; bins two = {2}; bins seven = {7};
    }
  endgroup

  covergroup cg_s @@(begin st.touch or end st.touch);
    cp: coverpoint StaticTarget::value { bins zero = {0}; bins one = {1}; }
  endgroup

  cg_b cb = new;
  cg_e ce = new;
  cg_s cs = new;

  initial begin
    samples = 0;
    obj = new;
    alias_obj = obj;
    other = new;
    sel = obj;
    alias_sel = obj;

    mode = 7;
    other.run(7);
    if (cb.get_inst_coverage() != 0.0 || ce.get_inst_coverage() != 0.0)
      $fatal(1, "unselected other sampled %0.1f/%0.1f",
             cb.get_inst_coverage(), ce.get_inst_coverage());
    if (samples != 0)
      $fatal(1, "unselected other evaluated %0d samples", samples);

    mode = 0;
    alias_obj.run(0);
    if (cb.get_inst_coverage() < 24.0 || cb.get_inst_coverage() > 26.0)
      $fatal(1, "begin alias coverage %0.1f, expected 25", cb.get_inst_coverage());
    if (ce.get_inst_coverage() < 24.0 || ce.get_inst_coverage() > 26.0)
      $fatal(1, "end alias coverage %0.1f, expected 25", ce.get_inst_coverage());
    if (samples != 1)
      $fatal(1, "aliased begin alternatives evaluated %0d samples, expected 1", samples);

    mode = 1;
    obj.run(1);
    if (cb.get_inst_coverage() < 49.0 || cb.get_inst_coverage() > 51.0)
      $fatal(1, "begin selected coverage %0.1f, expected 50", cb.get_inst_coverage());
    if (ce.get_inst_coverage() < 49.0 || ce.get_inst_coverage() > 51.0)
      $fatal(1, "end selected coverage %0.1f, expected 50", ce.get_inst_coverage());
    if (samples != 2)
      $fatal(1, "selected call evaluated %0d samples, expected 2", samples);

    sel = null;
    alias_sel = null;
    mode = 2;
    obj.run(2);
    if (cb.get_inst_coverage() < 49.0 || cb.get_inst_coverage() > 51.0)
      $fatal(1, "null selector sampled begin %0.1f", cb.get_inst_coverage());
    if (ce.get_inst_coverage() < 49.0 || ce.get_inst_coverage() > 51.0)
      $fatal(1, "null selector sampled end %0.1f", ce.get_inst_coverage());
    if (samples != 2)
      $fatal(1, "null selector evaluated %0d samples, expected 2", samples);

    sel = other;
    alias_sel = other;
    mode = 2;
    other.run(2);
    if (cb.get_inst_coverage() < 74.0 || cb.get_inst_coverage() > 76.0)
      $fatal(1, "reassigned selector begin coverage %0.1f, expected 75", cb.get_inst_coverage());
    if (ce.get_inst_coverage() < 49.0 || ce.get_inst_coverage() > 51.0)
      $fatal(1, "disabled task sampled end %0.1f, expected 50", ce.get_inst_coverage());
    if (samples != 3)
      $fatal(1, "reassigned selector evaluated %0d samples, expected 3", samples);

    d = new;
    sel = d;
    alias_sel = d;
    samples = 0;
    mode = 0;
    sel.run(0);
    if (d.value != 7)
      $fatal(1, "virtual dispatch did not run Derived::run (%0d)", d.value);
    if (samples != 1)
      $fatal(1, "virtual dispatch evaluated %0d samples, expected 1", samples);

    st = new;
    StaticTarget::value = 0;
    StaticTarget::touch();
    if (cs.get_inst_coverage() != 100.0)
      $fatal(1, "receiverless static coverage %0.1f, expected 100", cs.get_inst_coverage());

    w1 = new; w2 = new;
    o1 = new(w1); o2 = new(w2);
    o1.val = 0; o2.val = 1;
    w1.hit(0);
    if (o1.cg.get_inst_coverage() < 33.0 || o1.cg.get_inst_coverage() > 34.0)
      $fatal(1, "owner1 begin coverage %0.1f, expected 33.3", o1.cg.get_inst_coverage());
    if (o1.ce.get_inst_coverage() < 33.0 || o1.ce.get_inst_coverage() > 34.0)
      $fatal(1, "owner1 end coverage %0.1f, expected 33.3", o1.ce.get_inst_coverage());
    if (o2.cg.get_inst_coverage() != 0.0 || o2.ce.get_inst_coverage() != 0.0)
      $fatal(1, "unselected owner2 sampled %0.1f/%0.1f",
             o2.cg.get_inst_coverage(), o2.ce.get_inst_coverage());

    w2.hit(1);
    if (o1.cg.get_inst_coverage() < 33.0 || o1.cg.get_inst_coverage() > 34.0)
      $fatal(1, "owner1 changed on owner2 call %0.1f", o1.cg.get_inst_coverage());
    if (o2.cg.get_inst_coverage() < 33.0 || o2.cg.get_inst_coverage() > 34.0)
      $fatal(1, "owner2 begin coverage %0.1f, expected 33.3", o2.cg.get_inst_coverage());
    if (o2.ce.get_inst_coverage() < 33.0 || o2.ce.get_inst_coverage() > 34.0)
      $fatal(1, "owner2 end coverage %0.1f, expected 33.3", o2.ce.get_inst_coverage());

    o1.val = 2;
    w1.hit(2);
    if (o1.cg.get_inst_coverage() < 66.0 || o1.cg.get_inst_coverage() > 67.0)
      $fatal(1, "owner1 disabled begin coverage %0.1f, expected 66.7", o1.cg.get_inst_coverage());
    if (o1.ce.get_inst_coverage() < 33.0 || o1.ce.get_inst_coverage() > 34.0)
      $fatal(1, "owner1 disabled end coverage %0.1f, expected 33.3", o1.ce.get_inst_coverage());
    if (o2.cg.get_inst_coverage() < 33.0 || o2.cg.get_inst_coverage() > 34.0)
      $fatal(1, "owner2 changed on disabled owner1 call %0.1f", o2.cg.get_inst_coverage());
    if (o2.ce.get_inst_coverage() < 33.0 || o2.ce.get_inst_coverage() > 34.0)
      $fatal(1, "owner2 end changed on disabled owner1 call %0.1f", o2.ce.get_inst_coverage());

    $display("PASSED");
    $display("issue 4087 receiver-qualified block events");
    $finish(0);
  end
endmodule

module sv_ref_assoc_path;
  class key;
    int id;
    function new(int id);
      this.id = id;
    endfunction
  endclass

  class holder;
    int map[string] = '{default: 17};
    int keymap[int] = '{default: 5};
    int omap[key] = '{default: 13};
    int mm[string][string];
    int frows[string][2];
    int qrows[string][$];
  endclass

  holder h;
  key k;
  int calls;

  function automatic string key_once(string value);
    calls++;
    return value;
  endfunction

  task automatic take_missing(ref int value);
    if (!h.map.exists("missing"))
      $fatal(1, "missing key was not allocated at bind time");
    if (value !== 17)
      $fatal(1, "missing key value was %0d, expected 17", value);
    value = 42;
  endtask

  task automatic observe_const(const ref int value);
    if (!h.map.exists("constkey"))
      $fatal(1, "const ref key was not allocated at bind time");
    if (value !== 17)
      $fatal(1, "const ref value was %0d, expected 17", value);
  endtask

  task automatic aliases(ref int a, ref int b);
    if (a !== 33 || b !== 33)
      $fatal(1, "initial aliases were %0d and %0d", a, b);
    h.map.delete("alias");
    h.map["alias"] = 99;
    if (a !== 33 || b !== 33)
      $fatal(1, "aliases changed after delete and reinsert");
    a = 44;
    if (b !== 44 || h.map["alias"] !== 99)
      $fatal(1, "aliases did not share the detached old cell");
  endtask

  task automatic take_nested(ref int value);
    if (!h.mm.exists("outer") || !h.mm["outer"].exists("inner"))
      $fatal(1, "nested keys were not allocated at bind time");
    if (value !== 0)
      $fatal(1, "nested default was %0d, expected 0", value);
    value = 77;
  endtask

  task automatic take_object_key(ref int value);
    if (!h.omap.exists(k))
      $fatal(1, "object key was not allocated at bind time");
    if (value !== 13)
      $fatal(1, "object key value was %0d, expected 13", value);
    value = 55;
  endtask

  task automatic take_once(ref int value);
    if (!h.map.exists("once") || value !== 17)
      $fatal(1, "one-time key bind failed");
    value = 66;
  endtask

  task automatic invalid_key(ref int value);
    if (h.keymap.num() != 0)
      $fatal(1, "invalid key was allocated at bind time");
    value = 123;
  endtask

  task automatic take_fixed_row(ref int value);
    if (!h.frows.exists("f"))
      $fatal(1, "fixed-array row was not allocated at bind time");
    if (value !== 0)
      $fatal(1, "fixed-array row default was %0d", value);
    value = 88;
  endtask

  task automatic take_queue_row(ref int value);
    if (!h.qrows.exists("r") || h.qrows["r"].size() != 2)
      $fatal(1, "queue row missing at bind time");
    h.qrows["r"].push_front(5);
    if (value !== 20)
      $fatal(1, "queue row alias value was %0d", value);
    value = 72;
    if (h.qrows["r"][2] !== 72)
      $fatal(1, "queue row alias write failed");
  endtask

  initial begin
    integer bad_key;
    h = new;
    k = new(7);
    bad_key = 'x;

    take_missing(h.map["missing"]);
    if (h.map["missing"] !== 42)
      $fatal(1, "missing key write failed");

    observe_const(h.map["constkey"]);
    if (h.map["constkey"] !== 17)
      $fatal(1, "const ref modified its value");

    h.map["alias"] = 33;
    aliases(h.map["alias"], h.map["alias"]);

    take_nested(h.mm["outer"]["inner"]);
    if (h.mm["outer"]["inner"] !== 77)
      $fatal(1, "nested key write failed");

    take_object_key(h.omap[k]);
    if (h.omap[k] !== 55)
      $fatal(1, "object key write failed");

    calls = 0;
    take_once(h.map[key_once("once")]);
    if (calls != 1 || h.map["once"] !== 66)
      $fatal(1, "key expression evaluated %0d times", calls);

    invalid_key(h.keymap[bad_key]);
    if (h.keymap.num() != 0)
      $fatal(1, "invalid key created an entry");

    take_fixed_row(h.frows["f"][0]);
    if (h.frows["f"][0] !== 88)
      $fatal(1, "fixed-array row write failed");

    h.qrows["r"] = '{10, 20};
    take_queue_row(h.qrows["r"][1]);

    $display("PASS");
  end
endmodule

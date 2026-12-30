/* Probe live VPI frames for source named and declaration-bearing fork
   scopes (IEEE 1800-2017/2023 9.3.2, 6.21 and 37.43-37.44). */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>
#ifndef vpiAutomatics
#define vpiAutomatics 136
#endif
#ifndef vpiOrigin
#define vpiOrigin 713
#endif

static int checks = 0, fails = 0;
static vpiHandle host_frame[3], fork_frame[3];
static char host_origin[3][128];
static int init_seen[3], branch_count[3], branch_stage[3];
static int after_seen[3], gone_seen[3];
static vpiHandle unnamed_host_frame, unnamed_frame;
static char unnamed_host_origin[128];
static int unnamed_init_seen, unnamed_branch_seen, unnamed_after_seen;
static int unnamed_gone_seen;
static vpiHandle control_frame;
static int control_before_seen, control_after_seen;
static vpiHandle overlap_host[2], overlap_frame[2];
static char overlap_host_origin[2][128];
static int overlap_init_seen[2], overlap_branch_seen[2];
static int overlap_restored_seen[2], overlap_mid_seen, overlap_gone_seen;
static int overlap_last_id = -1;
static vpiHandle disable_host_frame, disable_frame;
static char disable_host_origin[128];
static int disable_init_seen, disable_restored_seen, disable_after_seen;
static int disable_bad_seen;

static void check(int cond, const char* tag, const char* what) {
  checks++;
  if (!cond) { fails++; vpi_printf("FAIL %s: %s\n", tag, what); }
}
static void get_arg(vpiHandle call, unsigned n, char*out, size_t outsz) {
  out[0] = 0;
  vpiHandle it = vpi_iterate(vpiArgument, call), a;
  unsigned i = 0;
  while (it && (a = vpi_scan(it))) {
    if (i++ == n) {
      s_vpi_value v; v.format = vpiStringVal; vpi_get_value(a, &v);
      if (v.value.str) { strncpy(out, v.value.str, outsz - 1); out[outsz - 1] = 0; }
      return;
    }
  }
}
static int get_arg_int(vpiHandle call, unsigned n) {
  vpiHandle it = vpi_iterate(vpiArgument, call), a;
  unsigned i = 0;
  while (it && (a = vpi_scan(it))) {
    if (i++ == n) {
      s_vpi_value v; v.format = vpiIntVal; v.value.integer = -1;
      vpi_get_value(a, &v);
      return v.value.integer;
    }
  }
  return -1;
}
static int get_int(vpiHandle h) {
  s_vpi_value v; v.format = vpiIntVal; v.value.integer = -999;
  if (h) vpi_get_value(h, &v);
  return v.value.integer;
}
static void copy_str(char* dst, size_t dstsz, const char* src) {
  if (!dstsz) return;
  if (!src) src = "";
  strncpy(dst, src, dstsz - 1);
  dst[dstsz - 1] = 0;
}
static const char* full_name(vpiHandle h) {
  const char* s = h ? vpi_get_str(vpiFullName, h) : 0;
  return s ? s : "";
}
static const char* origin_name(vpiHandle f) {
  vpiHandle o = f ? vpi_handle(vpiOrigin, f) : 0;
  return full_name(o);
}
static const char* parent_origin_name(vpiHandle f) {
  vpiHandle p = f ? vpi_handle(vpiParent, f) : 0;
  return origin_name(p);
}
static vpiHandle find_auto(vpiHandle frame, const char* name) {
  vpiHandle it = frame ? vpi_iterate(vpiAutomatics, frame) : 0, h;
  if (!it) return 0;
  while ((h = vpi_scan(it))) {
    const char* got = vpi_get_str(vpiName, h);
    if (got && strcmp(got, name) == 0) return h;
  }
  return 0;
}
static int ends_with(const char* s, const char* suffix) {
  size_t ls = strlen(s), lf = strlen(suffix);
  return ls >= lf && strcmp(s + ls - lf, suffix) == 0;
}
static int frame_active(vpiHandle f) {
  return f && vpi_get(vpiType, f) == vpiFrame && vpi_get(vpiActive, f) == 1;
}
static int frame_gone(vpiHandle f) {
  return f && vpi_get(vpiType, f) == vpiFrame && vpi_get(vpiActive, f) == 0;
}
static void check_frame(vpiHandle f, const char* tag) {
  check(f != 0, tag, "fork frame non-null");
  if (!f) return;
  check(vpi_get(vpiType, f) == vpiFrame, tag, "type vpiFrame");
  check(vpi_get(vpiActive, f) == 1, tag, "vpiActive=1");
}
static void check_named_branch(vpiHandle f, vpiHandle forkf, int id,
                               const char* tag) {
  int idx = id - 10;
  check(f == 0 || vpi_get(vpiType, f) == vpiFrame, tag,
        "branch current frame if any is a frame");
  check(forkf != 0, tag, "saved fork frame non-null");
  check(frame_active(forkf), tag, "saved fork frame active");
  check(f != forkf, tag, "branch current frame is not fork activation");
  check(!ends_with(origin_name(f), "named_f"), tag,
        "branch current origin is not named fork scope");
  if (!strcmp(tag, "branch") || !strcmp(tag, "branch_local")) {
    check(id >= 0 && id < 3, tag, "named fork id range");
    if (id >= 0 && id < 3) {
      vpiHandle av = find_auto(forkf, "fval");
      check(init_seen[id] > 0, tag, "fork initializer ran before branch");
      check(av != 0, tag, "fork automatic local exposed");
      check(av && get_int(av) == 500 + id, tag, "fork local value");
      if (!strcmp(tag, "branch")) {
        check(branch_stage[id] == 0, tag, "first branch starts first");
        branch_stage[id] = 1;
      } else {
        check(branch_stage[id] == 1, tag, "second branch starts second");
        branch_stage[id] = 2;
      }
      branch_count[id]++;
      vpi_printf("BRANCH %s %d\n", tag, id);
    }
  } else if (id >= 10 && id <= 11) {
    check(idx >= 0 && idx < 2, tag, "overlap id range");
    if (idx >= 0 && idx < 2) {
      vpiHandle av = find_auto(forkf, "lval");
      check(overlap_init_seen[idx] > 0, tag, "overlap init before branch");
      check(av != 0, tag, "overlap automatic local exposed");
      check(av && get_int(av) == 800 + id, tag, "overlap local value");
      check(overlap_frame[0] && overlap_frame[1]
            && overlap_frame[0] != overlap_frame[1], tag,
            "overlap fork handles distinct");
      check(overlap_last_id != id, tag, "overlap branch order");
      if (id == 11)
        check(overlap_last_id == 10, tag, "overlap id 10 before id 11");
      overlap_last_id = id;
      overlap_branch_seen[idx]++;
      vpi_printf("BRANCH overlap %d\n", id);
    }
  }
}

static int probe_common(PLI_BYTE8* u) {
  (void)u;
  vpiHandle call = vpi_handle(vpiSysTfCall, 0);
  char tag[80];
  get_arg(call, 0, tag, sizeof tag);
  int id = get_arg_int(call, 1);
  vpiHandle f = vpi_handle(vpiFrame, 0);

  if (!strcmp(tag, "host")) {
    const char* suffix[3] = { "host_join_blk", "host_any_blk",
                              "host_none_blk" };
    check(id >= 0 && id < 3, tag, "host id range");
    if (id >= 0 && id < 3) {
      host_frame[id] = f;
      copy_str(host_origin[id], sizeof host_origin[id], origin_name(f));
      check_frame(f, tag);
      check(ends_with(origin_name(f), suffix[id]), tag,
            "enclosing host block origin");
    }
  } else if (!strcmp(tag, "named_init")) {
    check(id >= 0 && id < 3, tag, "named init id range");
    if (id >= 0 && id < 3) {
      check_frame(f, tag);
      check(ends_with(origin_name(f), "named_f"), tag,
            "origin is named fork scope");
      check(host_frame[id] != 0 && f != host_frame[id], tag,
            "fork frame distinct from host frame");
      check(host_frame[id] && vpi_handle(vpiParent, f) == host_frame[id],
            tag, "parent is enclosing host frame");
      check(strcmp(parent_origin_name(f), host_origin[id]) == 0, tag,
            "parent origin matches host");
      check(branch_count[id] == 0, tag, "initializer before branch spawn");
      fork_frame[id] = f;
      init_seen[id]++;
    }
  } else if (!strcmp(tag, "branch") || !strcmp(tag, "branch_local")) {
    check(id >= 0 && id < 3, tag, "named branch id range");
    if (id >= 0 && id < 3)
      check_named_branch(f, fork_frame[id], id, tag);
  } else if (!strcmp(tag, "named_after")) {
    check(id >= 0 && id < 3, tag, "named after id range");
    if (id >= 0 && id < 3) {
      after_seen[id]++;
      check(host_frame[id] != 0 && f == host_frame[id], tag,
            "launching frame restored at join continuation");
      check(f != fork_frame[id], tag, "fork activation not current frame");
      check(strcmp(origin_name(f), host_origin[id]) == 0, tag,
            "restored host origin");
      if (id == 0)
        check(frame_gone(fork_frame[id]), tag,
              "join fork activation released");
      else
        check(frame_active(fork_frame[id]), tag,
              "join_any/join_none activation retained by live branch");
    }
  } else if (!strcmp(tag, "named_gone")) {
    check(id >= 0 && id < 3, tag, "named gone id range");
    if (id >= 0 && id < 3) {
      gone_seen[id]++;
      check(host_frame[id] != 0 && f == host_frame[id], tag,
            "host frame remains current");
      check(frame_gone(fork_frame[id]), tag,
            "fork activation released after final branch");
    }
  } else if (!strcmp(tag, "unnamed_host")) {
    unnamed_host_frame = f;
    copy_str(unnamed_host_origin, sizeof unnamed_host_origin,
             origin_name(f));
    check_frame(f, tag);
    check(ends_with(origin_name(f), "host_unnamed_blk"), tag,
          "unnamed host block origin");
  } else if (!strcmp(tag, "unnamed_init")) {
    check_frame(f, tag);
    check(f != unnamed_host_frame, tag,
          "unnamed fork frame distinct from host");
    check(unnamed_host_frame && vpi_handle(vpiParent, f) == unnamed_host_frame,
          tag, "unnamed fork parent is host frame");
    check(strcmp(origin_name(f), unnamed_host_origin) != 0, tag,
          "unnamed declaration-bearing fork has own origin");
    check(*origin_name(f) != 0
          && strcmp(origin_name(f), "issue4078_vpi_fork_frames") != 0,
          tag, "unnamed fork origin is not module scope");
    check(strcmp(parent_origin_name(f), unnamed_host_origin) == 0, tag,
          "unnamed fork parent origin matches host");
    unnamed_frame = f;
    unnamed_init_seen++;
  } else if (!strcmp(tag, "unnamed_branch")) {
    check(unnamed_init_seen > 0, tag, "unnamed init before branch");
    check(f == 0 || vpi_get(vpiType, f) == vpiFrame, tag,
          "unnamed branch current frame if any is a frame");
    check(unnamed_frame && f != unnamed_frame, tag,
          "unnamed branch does not carry fork frame");
    check(frame_active(unnamed_frame), tag, "unnamed fork frame active");
    if (unnamed_frame) {
      vpiHandle av = find_auto(unnamed_frame, "uval");
      check(av != 0, tag, "unnamed fork local exposed");
      check(av && get_int(av) == 700, tag, "unnamed fork local value");
    }
    unnamed_branch_seen++;
    vpi_printf("BRANCH unnamed 7\n");
  } else if (!strcmp(tag, "unnamed_after")) {
    check(unnamed_host_frame && f == unnamed_host_frame, tag,
          "unnamed host frame restored after join");
    check(frame_gone(unnamed_frame), tag, "unnamed fork frame released");
    unnamed_after_seen++;
  } else if (!strcmp(tag, "unnamed_gone")) {
    check(unnamed_host_frame && f == unnamed_host_frame, tag,
          "unnamed host frame still current");
    check(frame_gone(unnamed_frame), tag, "unnamed fork remains inactive");
    unnamed_gone_seen++;
  } else if (!strcmp(tag, "control_before")) {
    control_frame = f;
    control_before_seen++;
    check_frame(f, tag);
    check(ends_with(origin_name(f), "host_control"), tag,
          "empty fork control sees routine frame");
  } else if (!strcmp(tag, "control_after")) {
    control_after_seen++;
    check(control_frame && f == control_frame, tag,
          "empty anonymous fork creates no frame");
    check(ends_with(origin_name(f), "host_control"), tag,
          "control origin remains routine");
  } else if (!strcmp(tag, "overlap_host")) {
    int idx = id - 10;
    check(idx >= 0 && idx < 2, tag, "overlap host id range");
    if (idx >= 0 && idx < 2) {
      overlap_host[idx] = f;
      copy_str(overlap_host_origin[idx], sizeof overlap_host_origin[idx],
               origin_name(f));
      check_frame(f, tag);
      check(ends_with(origin_name(f), "overlap"), tag,
            "overlap host task origin");
    }
  } else if (!strcmp(tag, "overlap_init")) {
    int idx = id - 10;
    check(idx >= 0 && idx < 2, tag, "overlap init id range");
    if (idx >= 0 && idx < 2) {
      check_frame(f, tag);
      check(ends_with(origin_name(f), "overlap_f"), tag,
            "overlap fork origin");
      check(overlap_host[idx] && vpi_handle(vpiParent, f) == overlap_host[idx],
            tag, "overlap parent frame is task frame");
      check(strcmp(parent_origin_name(f), overlap_host_origin[idx]) == 0, tag,
            "overlap parent origin");
      check(overlap_branch_seen[idx] == 0, tag, "init before overlap branch");
      overlap_frame[idx] = f;
      overlap_init_seen[idx]++;
    }
  } else if (!strcmp(tag, "overlap_restored")) {
    int idx = id - 10;
    check(idx >= 0 && idx < 2, tag, "overlap restored id range");
    if (idx >= 0 && idx < 2) {
      overlap_restored_seen[idx]++;
      check(overlap_host[idx] && f == overlap_host[idx], tag,
            "launching task frame restored after join_none");
      check(f != overlap_frame[idx], tag,
            "fork activation not current after join_none");
      check(frame_active(overlap_frame[idx]), tag,
            "overlap fork retained while branch runs");
    }
  } else if (!strcmp(tag, "overlap_branch")) {
    int idx = id - 10;
    check(idx >= 0 && idx < 2, tag, "overlap branch id range");
    if (idx >= 0 && idx < 2)
      check_named_branch(f, overlap_frame[idx], id, tag);
  } else if (!strcmp(tag, "overlap_mid")) {
    overlap_mid_seen++;
    check(overlap_frame[0] && overlap_frame[1], tag,
          "both overlap frames recorded");
    check(frame_gone(overlap_frame[0]), tag,
          "first overlap fork released after its branch");
    check(frame_active(overlap_frame[1]), tag,
          "second overlap fork still retained");
  } else if (!strcmp(tag, "overlap_gone")) {
    overlap_gone_seen++;
    check(frame_gone(overlap_frame[0]) && frame_gone(overlap_frame[1]), tag,
          "both overlap forks released after final branches");
  } else if (!strcmp(tag, "disable_host")) {
    disable_host_frame = f;
    copy_str(disable_host_origin, sizeof disable_host_origin,
             origin_name(f));
    check_frame(f, tag);
    check(ends_with(origin_name(f), "disable_host_blk"), tag,
          "disable host block origin");
  } else if (!strcmp(tag, "disable_init")) {
    check_frame(f, tag);
    check(ends_with(origin_name(f), "disable_f"), tag,
          "disable fork origin");
    check(disable_host_frame && vpi_handle(vpiParent, f) == disable_host_frame,
          tag, "disable fork parent frame");
    check(strcmp(parent_origin_name(f), disable_host_origin) == 0, tag,
          "disable fork parent origin");
    disable_frame = f;
    disable_init_seen++;
  } else if (!strcmp(tag, "disable_restored")) {
    disable_restored_seen++;
    check(disable_host_frame && f == disable_host_frame, tag,
          "disable host frame restored after join_none");
    check(disable_frame && f != disable_frame, tag,
          "disable fork frame not current");
    check(frame_active(disable_frame), tag, "disable fork retained");
  } else if (!strcmp(tag, "disable_after")) {
    disable_after_seen++;
    check(disable_host_frame && f == disable_host_frame, tag,
          "disable host frame restored after disable fork");
    check(frame_gone(disable_frame), tag,
          "disable fork activation released on kill");
  } else if (!strcmp(tag, "disable_bad")) {
    disable_bad_seen++;
    check(0, tag, "detached branch was not killed by disable fork");
  } else {
    check(0, tag, "known probe tag");
  }
  return 0;
}

static PLI_INT32 probe_task(PLI_BYTE8* u) {
  return probe_common(u);
}
static PLI_INT32 probe_init(PLI_BYTE8* u) {
  probe_common(u);
  s_vpi_value v;
  v.format = vpiIntVal;
  v.value.integer = 0;
  vpi_put_value(vpi_handle(vpiSysTfCall, 0), &v, 0, vpiNoDelay);
  return 0;
}

static PLI_INT32 report(PLI_BYTE8* u) {
  int i;
  (void)u;
  for (i = 0; i < 3; i++) {
    check(init_seen[i] == 1, "summary", "named fork initializer recorded");
    check(branch_count[i] == 2, "summary", "both named branches ran");
    check(branch_stage[i] == 2, "summary", "named branch order checked");
    check(after_seen[i] == 1, "summary", "named join continuation probed");
    check(gone_seen[i] == 1, "summary", "named cleanup probed");
    check(frame_gone(fork_frame[i]), "summary",
          "named fork frame inactive at report");
  }
  check(unnamed_init_seen == 1 && unnamed_branch_seen == 1, "summary",
        "unnamed declaration fork covered");
  check(unnamed_after_seen == 1 && unnamed_gone_seen == 1, "summary",
        "unnamed fork join probes covered");
  check(frame_gone(unnamed_frame), "summary", "unnamed fork inactive");
  check(control_before_seen == 1 && control_after_seen == 1, "summary",
        "empty anonymous fork control covered");
  check(frame_gone(control_frame), "summary", "control routine frame released");
  for (i = 0; i < 2; i++) {
    check(overlap_init_seen[i] == 1 && overlap_branch_seen[i] == 1, "summary",
          "overlap fork entry covered");
    check(overlap_restored_seen[i] == 1, "summary",
          "overlap restored frame checked");
    check(frame_gone(overlap_frame[i]), "summary",
          "overlap fork inactive at report");
  }
  check(overlap_last_id == 11, "summary", "overlap branch order values checked");
  check(overlap_mid_seen == 1 && overlap_gone_seen == 1, "summary",
        "overlap retention windows checked");
  check(disable_init_seen == 1 && disable_restored_seen == 1
        && disable_after_seen == 1, "summary", "disable fork cleanup covered");
  check(!disable_bad_seen, "summary", "detached disable branch did not run");
  check(frame_gone(disable_frame), "summary", "disabled fork frame inactive");
  check(frame_gone(disable_host_frame), "summary",
        "disable host frame released after block exit");
  if (fails) vpi_printf("FAILED (%d checks, %d failures)\n", checks, fails);
  else vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
  return 0;
}

static void reg(void) {
  s_vpi_systf_data d; memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4078probe"; d.calltf = probe_task;
  vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysFunc; d.sysfunctype = vpiIntFunc;
  d.tfname = "$vpi4078init"; d.calltf = probe_init;
  vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4078report"; d.calltf = report;
  vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = { reg, 0 };

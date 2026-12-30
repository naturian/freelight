// SPDX-License-Identifier: MIT
// Plays the user: mouse and keyboard, through KWin's fake input or wlroots' virtual pointer. Lines on stdin:
// move X Y | rel DX DY | down B | up B | click [B] | key CODE | wheel N | sleep MS | sweep X0 Y0 X1 Y1 MS HZ
#include <wayland-client.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include "fake-input.h"
#include "wlr-virtual-pointer-unstable-v1.h"
static org_kde_kwin_fake_input* fake;
static zwlr_virtual_pointer_manager_v1* vpm;
static zwlr_virtual_pointer_v1* vp;
static wl_display* d;
static double Now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void Global(void*, wl_registry* r, uint32_t n, const char* i, uint32_t v) {
  if (!strcmp(i, "org_kde_kwin_fake_input")) fake = (org_kde_kwin_fake_input*)wl_registry_bind(r, n, &org_kde_kwin_fake_input_interface, v < 4 ? v : 4);
  if (!strcmp(i, "zwlr_virtual_pointer_manager_v1")) vpm = (zwlr_virtual_pointer_manager_v1*)wl_registry_bind(r, n, &zwlr_virtual_pointer_manager_v1_interface, 1);
}
static void Gone(void*, wl_registry*, uint32_t) {}
static int W = 1920, H = 1080;
static void Move(double x, double y) {
  if (fake) org_kde_kwin_fake_input_pointer_motion_absolute(fake, wl_fixed_from_double(x), wl_fixed_from_double(y));
  else zwlr_virtual_pointer_v1_motion_absolute(vp, uint32_t(Now()), uint32_t(x * 100), uint32_t(y * 100), W * 100, H * 100), zwlr_virtual_pointer_v1_frame(vp);
  wl_display_flush(d);
}
static void Button(int b, int s) {
  if (fake) org_kde_kwin_fake_input_button(fake, b, s);
  else zwlr_virtual_pointer_v1_button(vp, uint32_t(Now()), b, s), zwlr_virtual_pointer_v1_frame(vp);
  wl_display_roundtrip(d);
}
int main(int argc, char** argv) {
  if (argc > 2) W = atoi(argv[1]), H = atoi(argv[2]);
  d = wl_display_connect(nullptr);
  if (!d) return puts("no display"), 1;
  static const wl_registry_listener l{Global, Gone};
  wl_registry* r = wl_display_get_registry(d);
  wl_registry_add_listener(r, &l, nullptr);
  wl_display_roundtrip(d);
  if (fake) org_kde_kwin_fake_input_authenticate(fake, "versuch", "test");
  else if (vpm) vp = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(vpm, nullptr);
  else return puts("NOT ALLOWED: no fake input, no virtual pointer"), 1;
  wl_display_roundtrip(d);
  char line[200];
  while (fgets(line, sizeof line, stdin)) {
    char c[20] = "";
    double a = 0, b = 0, e = 0, f = 0, ms = 0, hz = 0;
    const int n = sscanf(line, "%19s %lf %lf %lf %lf %lf %lf", c, &a, &b, &e, &f, &ms, &hz);
    if (n < 1) continue;
    if (c[0] != 's') printf("%.1f in %s", Now(), line), fflush(stdout);
    const std::string s = c;
    if (s == "move") Move(a, b);
    if (s == "rel" && fake) org_kde_kwin_fake_input_pointer_motion(fake, wl_fixed_from_double(a), wl_fixed_from_double(b));
    if (s == "down") Button(n > 1 ? int(a) : 272, 1);
    if (s == "up") Button(n > 1 ? int(a) : 272, 0);
    if (s == "click") Button(n > 1 ? int(a) : 272, 1), usleep(30000), Button(n > 1 ? int(a) : 272, 0);
    if (s == "key" && fake) org_kde_kwin_fake_input_keyboard_key(fake, uint32_t(a), 1), wl_display_roundtrip(d), usleep(30000), org_kde_kwin_fake_input_keyboard_key(fake, uint32_t(a), 0);
    if (s == "wheel" && fake) org_kde_kwin_fake_input_axis(fake, 0, wl_fixed_from_double(a * 15));
    if (s == "sleep") usleep(useconds_t(a * 1000));
    if (s == "sweep") {
      const double t0 = Now(), step = 1000 / hz;
      for (int i = 1; i * step <= ms; ++i) {
        const double t = i * step / ms;
        Move(a + (e - a) * t, b + (f - b) * t);
        const double wait = t0 + i * step - Now();
        if (wait > 0) usleep(useconds_t(wait * 1000));
      }
    }
    wl_display_roundtrip(d);
  }
  return 0;
}

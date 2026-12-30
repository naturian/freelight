# SPDX-License-Identifier: MIT
# starts kwin_wayland with an X socket :31 of our own (abstract only), because /tmp/.X11-unix belongs to WSLg
import os, socket, sys, subprocess
s = socket.socket(socket.AF_UNIX); s.bind("\0/tmp/.X11-unix/X31"); s.listen(16)
os.set_inheritable(s.fileno(), True)
x = os.environ["XDG_RUNTIME_DIR"] + "/xauth"
if os.path.exists(x): os.unlink(x)
subprocess.run(["xauth", "-q", "-f", x, "add", ":31", ".", os.urandom(16).hex()])
os.execvp("kwin_wayland", ["kwin_wayland", "--virtual", "--socket", "kde-31", "--xwayland", "--xwayland-fd", str(s.fileno()),
  "--xwayland-display", ":31", "--xwayland-xauthority", x, "--no-lockscreen", "--no-kactivities"] + sys.argv[1:])

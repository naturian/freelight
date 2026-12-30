# The surroundings of a nested desktop without a screen. To be sourced:  NEST=name . env.sh
# Everything of it is in ~/linux-bau/$NEST/nest: runtime folder, home, buses, logs. Nothing of the desktop you sit at is used.
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET PULSE_SERVER XDG_SESSION_ID DESKTOP_STARTUP_ID XDG_ACTIVATION_TOKEN XDG_CURRENT_DESKTOP
export NEST=${NEST:?a name of your own}
export N=$HOME/linux-bau/$NEST/nest
export XDG_RUNTIME_DIR=$N/run XDG_CONFIG_HOME=$N/config XDG_DATA_HOME=$N/data XDG_CACHE_HOME=$N/cache XDG_STATE_HOME=$N/state
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
export DBUS_SYSTEM_BUS_ADDRESS=$DBUS_SESSION_BUS_ADDRESS  # logind is played by desk.py, on the same bus
export LIBGL_ALWAYS_SOFTWARE=1 NO_AT_BRIDGE=1 GTK_A11Y=none
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/applications" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" "$N/log"
chmod 700 "$XDG_RUNTIME_DIR"
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

# bg NAME command...: in the background, with a log. nest_stop ends all of them, the last one first, and nothing else.
bg() {
  local name=$1; shift
  setsid "$@" >"$N/log/$name.log" 2>&1 </dev/null &
  echo "$! $name" >>"$N/pids"
}
pid() { awk -v n="$1" '$2 == n {p = $1} END {print p}' "$N/pids"; }
# Waits until a process has ended, 8 seconds at most.
gone() { for i in $(seq 80); do kill -0 "$1" 2>/dev/null || return 0; sleep 0.1; done; return 1; }
nest_stop() {
  [ -f "$N/pids" ] || return 0
  local p
  for p in $(tac "$N/pids" | cut -d' ' -f1); do kill -TERM "$p" 2>/dev/null; done
  for i in 1 2 3 4 5 6 7 8 9 10; do
    for p in $(cut -d' ' -f1 "$N/pids"); do kill -0 "$p" 2>/dev/null && { sleep 0.2; continue 2; }; done
    break
  done
  for p in $(cut -d' ' -f1 "$N/pids"); do kill -KILL -- "-$p" 2>/dev/null; done
  rm -f "$N/pids" "$XDG_RUNTIME_DIR/bus" "$N/desk"
  true
}
# The bus, and who plays tray, notifications and logind on it. desk 'command' tells them something, see desk.py.
nest_start() {
  nest_stop
  : >"$N/pids"
  bg bus dbus-daemon --session --address="$DBUS_SESSION_BUS_ADDRESS" --nofork --nopidfile
  for i in $(seq 50); do [ -S "$XDG_RUNTIME_DIR/bus" ] && break; sleep 0.05; done
  bg desk python3 -u "$HERE/desk.py" "$N/desk" "$@"
  for i in $(seq 50); do [ -p "$N/desk" ] && break; sleep 0.05; done
}
desk() { echo "$*" >"$N/desk"; sleep "${WAIT:-0.4}"; }

#!/bin/bash
B=$HOME/freelight-gnome
if [ -f $B/pids ]; then
for p in $(tac $B/pids); do kill $p 2>/dev/null; done; sleep 1; for p in $(tac $B/pids); do kill -9 $p 2>/dev/null; done; rm -f $B/pids; fi
[ -f $B/ns.pid ] && { sudo -n kill $(cat $B/ns.pid); rm -f $B/ns.pid; }
true

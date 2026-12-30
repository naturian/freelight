#!/bin/bash
# in.sh '<command>': runs it as you inside the session's namespace and environment
B=$HOME/freelight-gnome
exec sudo -n nsenter -t $(cat $B/ns.pid) -m setpriv --reuid=$(id -u) --regid=$(id -g) --init-groups env -i HOME=$HOME PATH=$PATH USER=$USER bash -c ". $B/env.sh; cd $B; $1"

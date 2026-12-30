#!/bin/bash
# start.sh <gnome-shell options...>: own bus, own /tmp (mount namespace), X displays from :41 on
B=$HOME/freelight-gnome
bash $B/stop.sh
rm -f $B/run/{bus,freelight-g*,pipewire-0*}
sudo -n setsid unshare -m --propagation private bash -c 'mount -t tmpfs -o mode=1777 tmpfs /tmp; mkdir -m 1777 /tmp/.X11-unix; for i in $(seq 0 40); do printf "%10d\n" $$ > /tmp/.X$i-lock; done; echo $$ > '$B'/ns.pid; exec sleep 100000' >/dev/null 2>&1 &
sleep .5
bash $B/in.sh "$B/inner.sh $*"

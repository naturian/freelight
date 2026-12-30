#!/bin/bash
# t.sh '<js>'
gdbus call --session -d org.gnome.Shell -o /test -m test.H.Do "$1" | python3 -c "import sys,ast; print(ast.literal_eval(sys.stdin.read())[0])"

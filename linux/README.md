# Freelight on Linux

Work in progress, see [PLAN.md](PLAN.md). So far there is the part that talks to the remotes, and `freelight-probe`, which
shows whether they are found and what their buttons send. There are no effects on the screen yet.

## Access to the remotes

Linux only lets root talk to them until this rule is installed:

```bash
sudo cp linux/70-freelight.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

Then unplug the receiver and plug it in again.

## Build and try

```bash
cmake -B build && cmake --build build -j
build/freelight-probe
```

Press the buttons of the remote; `Ctrl+C` ends it and gives all buttons back to the remote.

## Tests

`ctest --test-dir build` runs everything against a simulated remote. `sudo build/test_linux
build/virtual_remote` also plugs that remote into the kernel (needs the `uhid` module).

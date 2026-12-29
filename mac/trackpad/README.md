# Trackpad helper (macOS)

macOS has an option "Ignore built-in trackpad when mouse or wireless trackpad is present"
(System Settings, Accessibility, Pointer Control). It takes the receiver of a Spotlight for a mouse, so
the trackpad of the MacBook is dead as long as the receiver is plugged in.

`trackpad-helfer` keeps that option on only while there is a real mouse, and off otherwise. It runs in
the background, looks at which devices are there, and opens none of them: no permission is needed.
It is a program of its own and not part of `Freelight.app`. Freelight neither builds nor starts it.

    clang++ -std=c++17 -O2 trackpad-helfer.cpp -framework CoreFoundation -framework IOKit -o trackpad-helfer
    ./trackpad-helfer --check    # lists the mice it sees, changes nothing
    ./trackpad-helfer --set 1    # switches the option on once (0 = off), and ends
    ./trackpad-helfer            # keeps watching

To have it always, start it with a launch agent of your own. After removing it, set the option in
System Settings to what you want.

It owns the option while it runs: what you set by hand in System Settings lasts until the next device is
plugged in or out. Applying it uses `activateSettings`, a tool inside macOS that Apple does not
document.

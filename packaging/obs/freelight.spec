# Fedora and openSUSE, built by the openSUSE Build Service. The version is filled in there.
Name:           freelight
Version:        1.2.0
Release:        0
Summary:        Spotlight, magnifier and pen for the Logitech Spotlight remotes
License:        MIT AND MIT-CMU AND HPND-sell-variant
URL:            https://github.com/naturian/freelight
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  cmake >= 3.16
BuildRequires:  gcc-c++
BuildRequires:  gzip
BuildRequires:  hicolor-icon-theme
BuildRequires:  cmake(Qt6DBus) >= 6.4
BuildRequires:  cmake(Qt6Widgets) >= 6.4
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-cursor)
BuildRequires:  pkgconfig(wayland-scanner)
BuildRequires:  pkgconfig(x11)
BuildRequires:  pkgconfig(x11-xcb)
BuildRequires:  pkgconfig(xcb)
BuildRequires:  pkgconfig(xcb-present)
BuildRequires:  pkgconfig(xcb-xinput)
BuildRequires:  pkgconfig(xcomposite)
BuildRequires:  pkgconfig(xdamage)
BuildRequires:  pkgconfig(xext)
BuildRequires:  pkgconfig(xfixes)
BuildRequires:  pkgconfig(xi)
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  pkgconfig(xkbcommon-x11)
BuildRequires:  pkgconfig(xrandr)
BuildRequires:  pkgconfig(xrender)
%if 0%{?suse_version}
# Without it Qt has no Wayland.
Requires:       qt6-wayland
%else
Requires:       hicolor-icon-theme
%endif

%description
Freelight talks directly to the presenter remotes Logitech Spotlight and
Spotlight 2, without the software of the manufacturer and without a network.
It has a spotlight, a magnifier, a laser dot and a pen for the screen, an
action of your choice for every button, and a timer for your talk.

On GNOME log out and in again once after installing, then switch the
extension on in the settings of Freelight.

%prep
%autosetup

%build
# Not with the cmake macro: it means another build folder in every distribution.
export CXXFLAGS="%{?build_cxxflags}%{!?build_cxxflags:%{optflags}}" CFLAGS="%{?build_cflags}%{!?build_cflags:%{optflags}}" LDFLAGS="%{?build_ldflags}"
cmake -B build-package -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%{_prefix} -DFREELIGHT_PACKAGE=distro
cmake --build build-package %{?_smp_mflags} --target freelight

%install
DESTDIR=%{buildroot} cmake --install build-package

%post -f linux/package/postinst

%postun -f linux/package/postrm

%files
%license LICENSE linux/package/copyright
%{_bindir}/freelight
%{_prefix}/lib/udev/rules.d/70-freelight.rules
%{_datadir}/applications/freelight.desktop
%{_datadir}/metainfo/io.github.naturian.freelight.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/freelight.png
%{_mandir}/man1/freelight.1*
# GNOME may not be there, and then nobody else has these folders.
%dir %{_datadir}/gnome-shell
%dir %{_datadir}/gnome-shell/extensions
%{_datadir}/gnome-shell/extensions/freelight@naturian.github.io

%changelog

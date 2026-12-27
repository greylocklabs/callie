Name:           callie
Version:        0.7.18
Release:        1%{?dist}
Summary:        An elegant calendar for Linux

# The bundled Nunito and Fraunces fonts are OFL-1.1.
License:        MIT AND OFL-1.1
URL:            https://callieapp.org
Source0:        https://github.com/greylocklabs/callie/releases/download/v%{version}/%{name}-%{version}.tar.xz

BuildRequires:  cmake >= 3.28
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Qml)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6NetworkAuth)
BuildRequires:  cmake(Qt6Sql)
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6LinguistTools)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  cmake(KF6CalendarCore)
BuildRequires:  cmake(Qt6Keychain)
BuildRequires:  cmake(tomlplusplus)
BuildRequires:  cmake(ftxui)
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib

Requires:       hicolor-icon-theme

%description
Callie is a calendar for people who live in their calendar. It connects to
Google Calendar and any CalDAV server, and gives you day, week, month and
agenda views that are quick to read and quick to change. A companion
command-line interface is included for power users.

%prep
%autosetup

%build
%cmake -GNinja -DCALLIE_TUI=ON
%cmake_build

%install
%cmake_install

%check
%ctest
desktop-file-validate %{buildroot}%{_datadir}/applications/org.callieapp.Callie.desktop
appstream-util validate-relax --nonet \
    %{buildroot}%{_datadir}/metainfo/org.callieapp.Callie.metainfo.xml

%files
%license LICENSE core/fonts/Nunito-OFL.txt core/fonts/Fraunces-OFL.txt
%doc README.md
%{_bindir}/callie
%{_bindir}/callie-gui
%{_datadir}/bash-completion/completions/callie
%{_datadir}/zsh/site-functions/_callie
%{_datadir}/fish/vendor_completions.d/callie.fish
%{_datadir}/applications/org.callieapp.Callie.desktop
%{_datadir}/metainfo/org.callieapp.Callie.metainfo.xml
%{_datadir}/icons/hicolor/scalable/apps/org.callieapp.Callie.svg
%{_datadir}/callie/

%changelog
* Sat Dec 26 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.18-1
- Update to 0.7.18

* Tue Dec 22 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.17-1
- Update to 0.7.17

* Sun Dec 20 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.16-1
- Update to 0.7.16

* Sat Dec 19 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.15-1
- Update to 0.7.15

* Fri Dec 11 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.14-1
- Update to 0.7.14

* Tue Dec 08 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.13-1
- Update to 0.7.13

* Thu Dec 03 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.12-1
- Update to 0.7.12

* Wed Dec 02 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.11-1
- Update to 0.7.11

* Wed Dec 02 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.10-1
- Update to 0.7.10

* Tue Dec 01 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.9-1
- Update to 0.7.9

* Sun Nov 29 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.8-1
- Update to 0.7.8

* Fri Nov 27 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.7-1
- Update to 0.7.7

* Thu Nov 26 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.6-1
- Update to 0.7.6

* Fri Nov 13 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.5-1
- Update to 0.7.5

* Thu Nov 12 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.4-1
- Update to 0.7.4

* Sun Nov 08 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.3-1
- Update to 0.7.3

* Sat Nov 07 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.2-1
- Update to 0.7.2

* Sat Nov 07 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.1-1
- Update to 0.7.1

* Fri Nov 06 2026 Lara Kelley <hello@greylocklabs.org> - 0.7.0-1
- Update to 0.7.0

* Tue Nov 03 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.9-1
- Update to 0.6.9

* Tue Nov 03 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.8-1
- Update to 0.6.8

* Sun Nov 01 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.7-1
- Update to 0.6.7

* Sun Nov 01 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.6-1
- Update to 0.6.6

* Tue Oct 27 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.5-1
- Update to 0.6.5

* Tue Oct 27 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.4-1
- Update to 0.6.4

* Mon Oct 26 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.3-1
- Update to 0.6.3

* Sun Oct 25 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.2-1
- Update to 0.6.2

* Fri Oct 23 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.1-1
- Update to 0.6.1

* Mon Oct 19 2026 Lara Kelley <hello@greylocklabs.org> - 0.6.0-1
- Update to 0.6.0

* Sat Oct 17 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.8-1
- Update to 0.5.8

* Sat Oct 17 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.7-1
- Update to 0.5.7

* Fri Oct 16 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.6-1
- Update to 0.5.6

* Fri Oct 16 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.5-1
- Update to 0.5.5

* Fri Oct 16 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.4-1
- Update to 0.5.4

* Thu Oct 15 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.3-1
- Update to 0.5.3

* Thu Oct 15 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.2-1
- Update to 0.5.2

* Wed Oct 14 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.1-1
- Update to 0.5.1

* Wed Oct 14 2026 Lara Kelley <hello@greylocklabs.org> - 0.5.0-1
- Update to 0.5.0

* Tue Oct 13 2026 Lara Kelley <hello@greylocklabs.org> - 0.4.1-1
- Update to 0.4.1

* Mon Oct 12 2026 Lara Kelley <hello@greylocklabs.org> - 0.4.0-1
- Update to 0.4.0

* Mon Oct 12 2026 Lara Kelley <hello@greylocklabs.org> - 0.3.2-1
- Update to 0.3.2

* Mon Oct 12 2026 Lara Kelley <hello@greylocklabs.org> - 0.3.1-1
- Update to 0.3.1

* Sun Oct 11 2026 Lara Kelley <hello@greylocklabs.org> - 0.3.0-1
- Update to 0.3.0

* Sun Oct 11 2026 Lara Kelley <hello@greylocklabs.org> - 0.2.3-1
- Update to 0.2.3

* Sat Oct 10 2026 Lara Kelley <hello@greylocklabs.org> - 0.2.2-1
- Update to 0.2.2

* Fri Oct 09 2026 Lara Kelley <hello@greylocklabs.org> - 0.2.1-1
- Update to 0.2.1

* Fri Oct 09 2026 Lara Kelley <hello@greylocklabs.org> - 0.2.0-1
- Update to 0.2.0

* Sat Sep 05 2026 Lara Kelley <hello@greylocklabs.org> - 0.1.0-1
- Initial package

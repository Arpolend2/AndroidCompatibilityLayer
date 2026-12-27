Name:       ru.androidcompatibilitylayer.appmanager
Summary:    AndroidCompatibilityLayer for Aurora OS
Version:    0.5.0
Release:    20
License:    GPL-3.0-only AND GPL-3.0-or-later AND LGPL-2.1-or-later
URL:        https://github.com/Arpolend2/AndroidCompatibilityLayer
Source0:    %{name}-%{version}.tar.bz2

%global acl_native_runtime_abi 3

%global __provides_exclude_from ^%{_datadir}/(%{name}/fixtures|common/ru.androidcompatibilitylayer/appmanager/android-runtime)/.*$
%global __requires_exclude_from ^%{_datadir}/common/ru.androidcompatibilitylayer/appmanager/android-runtime/.*$
%global __provides_exclude ^(libav(codec|format|util)-acl[.]so[.]|libacl-runtime-abi[0-9]+[.]so|libacl-webview-bridge-abi1[.]so)
%global __requires_exclude ^(libav(codec|format|util)-acl[.]so[.]|libacl-runtime-abi[0-9]+[.]so)

Requires:       sailfishsilica-qt5 >= 0.10.9
Requires:       qt5-plugin-imageformat-jpeg
Requires:       qt5-plugin-sqldriver-sqlite
Requires:       nemo-qml-plugin-notifications-qt5
Requires:       ru.auroraos.webview
Requires:       /usr/share/fonts/sail-sans-pro/SailSansPro-ExtraLight.ttf
Requires:       /usr/share/fonts/sail-sans-pro/SailSansPro-Light.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSans-Oblique.ttf
Requires:       /usr/share/fonts/liberation/LiberationSans-Bold.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSans-BoldOblique.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSansCondensed.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSansCondensed-Oblique.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSansCondensed-Bold.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSansCondensed-BoldOblique.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSerif.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSerif-Italic.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSerif-BoldItalic.ttf
Requires:       /usr/share/fonts/dejavu/DejaVuSansMono.ttf
BuildRequires:  cmake
BuildRequires:  make
BuildRequires:  patch
BuildRequires:  qt5-qttools-linguist
BuildRequires:  python3
BuildRequires:  pkgconfig(auroraapp)
BuildRequires:  pkgconfig(aurorawebview)
BuildRequires:  pkgconfig(runtime-manager-qt5)
BuildRequires:  pkgconfig(sailfishsilica)
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(Qt5Multimedia)
BuildRequires:  pkgconfig(Qt5Sensors)
BuildRequires:  pkgconfig(Qt5Positioning)
BuildRequires:  pkgconfig(Qt5Sql)

%description
An experimental Megler port for Aurora OS. It can import and attempt to run
standalone Android APKs, but Android application isolation is not implemented.

%prep
%autosetup

%build
%cmake -DANDROID_COMPATIBILITY_LAYER_BUILD_TEST_TARGETS=OFF
# apptool --configure overrides these macros to /bin/true.
if [ -f build.ninja ]; then
    %{__ninja}
elif [ -f Makefile ]; then
    %{__make} %{?_smp_mflags}
else
    echo "Unsupported CMake build generator" >&2
    exit 1
fi

%install
DESTDIR=%{buildroot} cmake --build . --target install

%files
%{_bindir}/%{name}
%{_datadir}/%{name}
%{_datadir}/common/ru.androidcompatibilitylayer/appmanager
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png

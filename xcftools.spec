Name:           xcftools
Version:        1.0.7
Release:        1%{?dist}
Summary:        Command-line tools for GIMP XCF images
License:        Public Domain
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  perl
BuildRequires:  gettext
BuildRequires:  coreutils
BuildRequires:  pkgconfig(libpng)
BuildRequires:  pkgconfig(zlib)
Requires:       perl

%description
xcftools converts and inspects GIMP XCF image files without
requiring the GIMP application. It includes xcfinfo, xcf2pnm,
xcf2png, and the Perl-based xcfview wrapper.

%prep
%setup -q

%build
PREFIX=%{_prefix} LOCALEDIR=%{_datadir}/locale \
    ENABLE_NLS=1 GENERATE_TRANSLATIONS=1 ./build.sh build

%install
PREFIX=%{_prefix} LOCALEDIR=%{_datadir}/locale \
    DESTDIR=%{buildroot} ENABLE_NLS=1 GENERATE_TRANSLATIONS=1 \
    ./build.sh install

# RPM owns its installed files. Do not ship the checksum manifest from
# the standalone installer: RPM may strip binaries and compress manuals,
# invalidating the hashes after the package is assembled.
rm -f %{buildroot}%{_datadir}/xcftools2/installed-files.sha256
rmdir %{buildroot}%{_datadir}/xcftools2

%files
%doc README.md TRANSLATION ChangeLog
%{_bindir}/xcfinfo
%{_bindir}/xcf2pnm
%{_bindir}/xcf2png
%{_bindir}/xcfview
%{_mandir}/man1/xcfinfo.1*
%{_mandir}/man1/xcf2pnm.1*
%{_mandir}/man1/xcf2png.1*
%{_mandir}/man1/xcfview.1*
%{_mandir}/da/man1/xcfinfo.1*
%{_mandir}/da/man1/xcf2pnm.1*
%{_mandir}/da/man1/xcf2png.1*
%{_mandir}/da/man1/xcfview.1*
%{_datadir}/locale/da/LC_MESSAGES/xcftools.mo

# qtag.spec: RPM for Fedora, RHEL and derivatives, and for openSUSE / SUSE. Built by tools/make-rpm.pl (make rpm).
# The version comes from src/version.h through --define "qtag_version X".
%{!?qtag_version: %global qtag_version 1.11.0}

Name:           qtag
Version:        %{qtag_version}
Release:        1%{?dist}
Summary:        Quick photo tagger: view photos and videos and tag them
License:        MIT
URL:            https://github.com/
Source0:        qtag-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  pkgconfig(gtk+-3.0)
BuildRequires:  pkgconfig(libjpeg)
BuildRequires:  pkgconfig(gstreamer-1.0)
BuildRequires:  desktop-file-utils

# The libraries qtag links against are found by rpm itself. These are loaded at run time, so they are listed here.
%if 0%{?suse_version}
Recommends:     libjpeg-turbo
Recommends:     gstreamer-plugins-base
Recommends:     gstreamer-plugins-good
Recommends:     gstreamer-plugins-good-gtk
Recommends:     gstreamer-plugins-libav
Recommends:     webp-pixbuf-loader
Recommends:     gdk-pixbuf-loader-libheif
%else
Recommends:     libjpeg-turbo-utils
Recommends:     gstreamer1-plugins-base
Recommends:     gstreamer1-plugins-good
Recommends:     gstreamer1-plugins-good-gtk
Recommends:     gstreamer1-libav
Recommends:     webp-pixbuf-loader
Recommends:     heif-pixbuf-loader
%endif

%description
qtag shows the JPEG photos, other images, raw files and videos in a directory tree one at a time or as a
thumbnail grid, and adds and removes tags quickly with the keyboard and the mouse together. Tags are stored in
each JPEG's own XMP metadata (dc:subject), or in an XMP sidecar beside other files, so there is no database and
other photo software sees them. Includes lossless rotation, levels and white balance fixing, a tagging policy
file, file names and folders kept in step with photo dates, a read-only viewer mode and a lint command.

The rotate keys run jpegtran (libjpeg-turbo).

%prep
%autosetup -n qtag-%{version}

%build
%make_build CFLAGS="%{optflags}" LDFLAGS="%{?build_ldflags}"

%install
%make_install PREFIX=%{_prefix}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/qtag.desktop

%files
%license LICENSE
%doc README.md USER-GUIDE.md
%{_bindir}/qtag
%{_bindir}/qtag-cli
%{_mandir}/man1/qtag.1*
%{_mandir}/man1/qtag-cli.1*
%{_mandir}/man5/qtag.cfg.5*
%{_datadir}/applications/qtag.desktop
%{_datadir}/icons/hicolor/scalable/apps/qtag.svg

%changelog
* Mon Dec 07 2026 Uncle Spook <spook@localhost> - %{version}-1
- RPM of qtag %{version}. The full history is in README.md.

#!/usr/bin/perl
use strict;
use warnings;
use File::Path     qw(make_path remove_tree);
use File::Basename qw(dirname);
use File::Copy     qw(copy);
use Cwd            qw(abs_path);

=head1 NAME

make-deb.pl - build the qtag Debian package

=head1 SYNOPSIS

    perl tools/make-deb.pl        # or: make deb

Writes C<build/qtag_VERSION_ARCH.deb>.  Needs the tools in C<dpkg-dev>
(C<dpkg-shlibdeps>, C<dpkg-deb>), C<fakeroot>, C<gzip> and a built C<qtag>.

The C<Depends> line is not written by hand: C<dpkg-shlibdeps> reads the
libraries the binary is linked against and names the packages that supply them,
so the package manager pulls them in on install.  C<jpegtran> is run as a
program (the rotate keys), so its package is added as a C<Recommends>, and so
are the GStreamer plugins that decode and play videos and the WebP image loader (loaded at run time, so
C<dpkg-shlibdeps> cannot see them).

Set C<QTAG_MAINTAINER> to change the Maintainer line.

=cut

# Run a command (a list, no shell) and die if it fails.
sub run {
    my @cmd = @_;
    system(@cmd) == 0 or die "failed: @cmd\n";
}

# Run a command and return its output.
sub capture {
    my @cmd = @_;
    open(my $fh, '-|', @cmd) or die "cannot run @cmd: $!\n";
    local $/;
    my $out = <$fh>;
    close($fh) or die "failed: @cmd\n";
    return $out;
}

# Whole file as a string.
sub slurp {
    my ($path) = @_;
    open(my $fh, '<', $path) or die "$path: $!\n";
    local $/;
    return scalar <$fh>;
}

# Write a string to a file.
sub spew {
    my ($path, $text) = @_;
    open(my $fh, '>', $path) or die "$path: $!\n";
    print $fh $text;
    close($fh) or die "$path: $!\n";
}

# Install a file, making its directory.
sub put {
    my ($from, $to, $mode) = @_;
    make_path(dirname($to));
    copy($from, $to) or die "copy $from: $!\n";
    chmod($mode, $to);
}

umask(022);

my $root  = abs_path(dirname($0) . '/..');
my $build = "$root/build";
my $stage = "$build/deb/stage";
my $shl   = "$build/deb/shlibs";
my $date  = capture('date', '-R');

chdir($root) or die "$root: $!\n";

slurp('src/version.h') =~ /QTAG_VERSION\s+"([^"]+)"/ or die "no version in src/version.h\n";
my $version = $1;

chomp(my $arch = capture('dpkg', '--print-architecture'));
chomp($date);

my $maint = $ENV{QTAG_MAINTAINER} // 'Uncle Spook <spook@localhost>';

# The binary, built fresh.
run('make', 'qtag', 'qtag-cli');

remove_tree("$build/deb");
make_path($stage, $shl);

put('qtag', "$stage/usr/bin/qtag", 0755);
put('qtag-cli', "$stage/usr/bin/qtag-cli", 0755);
run('strip', '--strip-unneeded', "$stage/usr/bin/qtag", "$stage/usr/bin/qtag-cli");

# Man pages, gzipped as Debian policy wants.
for my $m (
    ['doc/qtag.1',     'man1', 'qtag.1'],
    ['doc/qtag-cli.1', 'man1', 'qtag-cli.1'],
    ['doc/qtag.cfg.5', 'man5', 'qtag.cfg.5']
) {
    my ($src, $dir, $name) = @$m;
    my $dest = "$stage/usr/share/man/$dir/$name";
    put($src, $dest, 0644);
    run('gzip', '-9n', $dest);
}

# Menu entry and icon (every freedesktop desktop: MATE, GNOME, KDE, Xfce ...).
put('data/qtag.desktop', "$stage/usr/share/applications/qtag.desktop",            0644);
put('data/qtag.svg',     "$stage/usr/share/icons/hicolor/scalable/apps/qtag.svg", 0644);

# Documentation: README, user's guide, copyright, changelog.
my $docdir = "$stage/usr/share/doc/qtag";
put('README.md', "$docdir/README.md", 0644);
run('gzip', '-9n', "$docdir/README.md");
put('USER-GUIDE.md', "$docdir/USER-GUIDE.md", 0644);
run('gzip', '-9n', "$docdir/USER-GUIDE.md");

spew("$docdir/copyright", <<"END");
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: qtag

Files: *
Copyright: 2026 Uncle Spook
License: MIT

License: MIT
END
my $license = slurp('LICENSE');
$license =~ s/\A.*?\n\n//s if $license =~ /\ACopyright/;
$license =~ s/^/ /mg;
$license =~ s/^ $/ ./mg;
open(my $cfh, '>>', "$docdir/copyright") or die "copyright: $!\n";
print $cfh $license;
close($cfh);
chmod(0644, "$docdir/copyright");

spew("$docdir/changelog", <<"END");
qtag ($version) unstable; urgency=low

  * Debian package of qtag $version.  The full history is in README.md.

 -- $maint  $date
END
run('gzip', '-9n', "$docdir/changelog");
chmod(0644, "$docdir/changelog.gz");

# Dependencies from the libraries the binary links against.
make_path("$shl/debian");
spew("$shl/debian/control", <<"END");
Source: qtag
Section: graphics
Priority: optional
Maintainer: $maint

Package: qtag
Architecture: any
Description: qtag
END
chdir($shl) or die "$shl: $!\n";
my $depends = capture('dpkg-shlibdeps', '-O', '--ignore-missing-info', "$stage/usr/bin/qtag",
    "$stage/usr/bin/qtag-cli");
chdir($root) or die "$root: $!\n";
$depends =~ s/\Ashlibs:Depends=//;
$depends =~ s/\s+\z//;
die "dpkg-shlibdeps found no dependencies\n" if $depends eq '';

# Installed size in KiB.
my $size = (split ' ', capture('du', '-sk', '--exclude=DEBIAN', $stage))[0];

make_path("$stage/DEBIAN");
spew("$stage/DEBIAN/control", <<"END");
Package: qtag
Version: $version
Section: graphics
Priority: optional
Architecture: $arch
Depends: $depends
Recommends: libjpeg-turbo-progs, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-libav, gstreamer1.0-gtk3, webp-pixbuf-loader, heif-gdk-pixbuf
Installed-Size: $size
Maintainer: $maint
Description: quick photo tagger: view JPEG photos and tag them
 qtag shows the JPEG photos in a directory tree one at a time or as a
 thumbnail grid, and adds and removes tags quickly with the keyboard and the
 mouse together.  Tags are stored in each photo's own XMP metadata
 (dc:subject), so there is no database and other photo software sees them.
 Includes lossless rotation, levels and white balance fixing, a tagging
 policy file, file names and folders kept in step with photo dates, a
 read-only viewer mode and a lint command.
 .
 The rotate keys run jpegtran, from libjpeg-turbo-progs.
END
chmod(0644, "$stage/DEBIAN/control");

my $deb = "$build/qtag_${version}_$arch.deb";
run('fakeroot', 'dpkg-deb', '--root-owner-group', '--build', $stage, $deb);

print "built $deb\n";
print "Depends: $depends\n";

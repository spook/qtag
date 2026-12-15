#!/usr/bin/perl
use strict;
use warnings;
use File::Path     qw(make_path remove_tree);
use File::Basename qw(dirname);
use File::Copy     qw(copy);
use Cwd            qw(abs_path);

=head1 NAME

make-rpm.pl - build the qtag RPM

=head1 SYNOPSIS

    perl tools/make-rpm.pl        # or: make rpm

Writes C<build/rpm/RPMS/ARCH/qtag-VERSION-1.ARCH.rpm> (and the source RPM with
C<--srpm>).  Needs C<rpmbuild>.  The same C<packaging/qtag.spec> builds on
Fedora, RHEL and its derivatives and on openSUSE (it tests C<suse_version>), so
run this on the system you are building for.

The source tarball is made from the files git tracks in the working tree, so
uncommitted edits to tracked files are included.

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

my $root = abs_path(dirname($0) . '/..');
my $top  = "$root/build/rpm";
my $srpm = grep {$_ eq '--srpm'} @ARGV;

chdir($root) or die "$root: $!\n";

slurp('src/version.h') =~ /QTAG_VERSION\s+"([^"]+)"/ or die "no version in src/version.h\n";
my $version = $1;

system('rpmbuild --version >/dev/null 2>&1') == 0
    or die
    "rpmbuild not found (Debian/Ubuntu: sudo apt install rpm; Fedora: dnf install rpm-build; openSUSE: zypper install rpm-build)\n";

remove_tree($top);
make_path(map {"$top/$_"} qw(SOURCES SPECS BUILD RPMS SRPMS BUILDROOT));

# The sources: every file git tracks, under qtag-VERSION/.
my $list = "$top/files.txt";
open(my $lf, '>', $list) or die "$list: $!\n";
print $lf capture('git', 'ls-files', '-z') =~ s/\0/\n/gr;
close($lf);
run('tar', '--transform', "s,^,qtag-$version/,", '-czf', "$top/SOURCES/qtag-$version.tar.gz",
    '-T', $list);

copy('packaging/qtag.spec', "$top/SPECS/qtag.spec") or die "spec: $!\n";

# On Debian and Ubuntu rpm cannot see the dev packages that satisfy BuildRequires (its database is empty), so skip that check there.
my @nodeps = -e '/etc/debian_version' ? ('--nodeps') : ();

run('rpmbuild', $srpm ? '-ba' : '-bb', @nodeps,
    '--define', "_topdir $top", '--define', "qtag_version $version",
    "$top/SPECS/qtag.spec"
);

print "built:\n";
print capture('find', "$top/RPMS", "$top/SRPMS", '-name', '*.rpm');

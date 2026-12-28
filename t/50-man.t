#!/usr/bin/perl
# Man pages: groff finds nothing to warn about, and every option in --help is documented.
use strict;
use warnings;
use Test::More;

plan skip_all => 'groff missing' unless system('which groff >/dev/null 2>&1') == 0;
for my $page (qw(doc/qtag.1 doc/qtag-cli.1 doc/qtag.cfg.5)) {
    my $warn = `groff -man -ww -z $page 2>&1`;
    is( $warn, '', "$page: no groff warnings" );
}
my $man  = `groff -man -Tascii -P-cbou doc/qtag.1 2>/dev/null`;
my $help = `./qtag --help`;
my @opts = $help =~ /^\s+(?:-\w, )?(--[\w-]+)/mg;
cmp_ok( scalar @opts, '>=', 8, 'found the options in --help' );
like( $man, qr/\Q$_\E/, "qtag.1 documents $_" ) for @opts;
my ($ver) = `./qtag --version` =~ /^qtag (\S+)/;
like( $man, qr/qtag \Q$ver\E/, "qtag.1 is for version $ver" );
my $cli = `groff -man -Tascii -P-cbou doc/qtag-cli.1 2>/dev/null`;
like( $cli, qr/\Q$_\E/, "qtag-cli.1 documents $_" ) for `./qtag-cli --help` =~ /^\s+(--[\w-]+)  /mg;
like( $cli, qr/qtag \Q$ver\E/, "qtag-cli.1 is for version $ver" );
done_testing;

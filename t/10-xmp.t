#!/usr/bin/perl
# XMP round trip via build/xmp_test, then cross-check with exiftool if present.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

my $dir = tempdir( CLEANUP => 1 );
my $jpg = "$dir/t.jpg";
my $out = `./build/xmp_test $jpg`;
is( $? >> 8, 0, 'xmp_test exits 0' ) or diag $out;
unlike( $out, qr/^not ok/m, 'no failing checks' );

SKIP: {
    skip 'exiftool not installed', 5 unless system('which exiftool >/dev/null 2>&1') == 0;
    my $kw = `exiftool -s3 -Subject $jpg`;
    chomp $kw;
    is( $kw, 'NOELLA, barn', 'exiftool reads the same dc:subject' );
    my $d = `exiftool -s3 -Description $jpg`;
    chomp $d;
    is( $d, 'keep me', 'exiftool reads dc:description' );
    my $dc = `exiftool -s3 -DateCreated $jpg`;
    chomp $dc;
    like( $dc, qr/^2001:02:03/, 'exiftool reads photoshop:DateCreated' );
    my @sc = `exiftool -s3 -Subject -Description -DateCreated $dir/keep.MOV.xmp`;
    chomp @sc;
    is_deeply( \@sc, [ 'Places/US/CO, Haunts/Haunted Mines', 'a & b', '2012:10:31' ], 'exiftool reads a sidecar qtag wrote' );
    my $rt = `exiftool -s3 -Rating $dir/rated.MOV.xmp`;
    chomp $rt;
    is( $rt, '-1', 'exiftool reads the xmp:Rating qtag wrote (rejected)' );
}
done_testing;

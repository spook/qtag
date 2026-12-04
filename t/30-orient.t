#!/usr/bin/perl
# Lossless rotation via build/orient_test (needs jpegtran and exiftool).
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'jpegtran or exiftool missing'
  unless system('which jpegtran exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $f   = "$dir/r.jpg";
my $t   = './build/orient_test';

sub dims { my $d = `$t dims $f`; chomp $d; return split ' ', $d }

is( system( $t, 'make', $f ), 0, 'make test jpeg' );
system(qq{exiftool -q -overwrite_original "-XMP-dc:Subject=keepme" $f});
my ( $w, $h ) = dims();
is( "$w x $h", '40 x 24', 'starts 40 x 24' );

is( system( $t, 'rot', $f, 1 ), 0, 'rotate right' );
( $w, $h ) = dims();
cmp_ok( $h, '>', $w, 'now taller than wide' );
my $kw = `exiftool -s3 -Subject $f`;
chomp $kw;
is( $kw, 'keepme', 'metadata kept' );
is( system( $t, 'rot', $f, -1 ), 0, 'rotate left' );
( $w, $h ) = dims();
cmp_ok( $w, '>', $h, 'wide again' );

# an EXIF orientation of 6 is applied to the pixels and reset to 1
system(qq{exiftool -q -overwrite_original -n -Orientation=6 $f});
my $o = `$t read $f`;
chomp $o;
is( $o, 6, 'orientation 6 set' );
is( system( $t, 'rot', $f, 1 ), 0, 'rotate right from orientation 6' );
$o = `$t read $f`;
chomp $o;
is( $o, 1, 'orientation back to 1' );
( $w, $h ) = dims();
cmp_ok( $w, '>', $h, '6 then right = upside down: still wide' );

# 8 then right = already upright: only the tag changes
system(qq{exiftool -q -overwrite_original -n -Orientation=8 $f});
is( system( $t, 'rot', $f, 1 ), 0, 'rotate right from orientation 8' );
$o = `$t read $f`;
chomp $o;
is( $o, 1, 'tag only: orientation 1' );
done_testing;

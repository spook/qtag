#!/usr/bin/perl
# Levels + white balance via build/fix_test (metadata checks need exiftool).
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $f   = "$dir/f.jpg";
my $t   = './build/fix_test';

sub range { my $r = `$t range $f`; chomp $r; return split ' ', $r }

is( system( $t, 'make', $f ), 0, 'make test jpeg' );
system(qq{exiftool -q -overwrite_original "-XMP-dc:Subject=keepme" "-EXIF:Artist=Somebody" $f});
my @r = range();
cmp_ok( $r[2], '>', 60, 'red starts compressed' );
cmp_ok( $r[7], '<', 130, 'blue starts low (yellow cast)' );
my $mt = ( stat $f )[9];

is( system( $t, 'fix', $f ), 0, 'fix' );
@r = range();
is( "$r[0] x $r[1]", '64 x 48', 'same size' );
cmp_ok( $r[2], '<', 15,  'red now reaches black' );
cmp_ok( $r[3], '>', 240, 'red now reaches white' );
cmp_ok( $r[6], '<', 15,  'blue stretched down' );
cmp_ok( $r[7], '>', 240, 'blue stretched up: cast removed' );
is( `exiftool -s3 -Subject $f`, "keepme\n", 'XMP kept' );
is( `exiftool -s3 -Artist $f`,  "Somebody\n", 'EXIF kept' );
like( `exiftool -s3 -Comment $f`, qr/levels \+ white balance/, 'comment says what was done' );
is( ( stat $f )[9], $mt, 'modification time kept' );
is( system("$t fix $f >/dev/null") >> 8, 3, 'fixing again: nothing to do' );
done_testing;

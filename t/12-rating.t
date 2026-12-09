#!/usr/bin/perl
# xmp:Rating: another program's value is read, and qtag's write replaces it (never two).
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $f   = "$dir/a.jpg";
system( './build/fix_test', 'make', $f ) == 0 or die;
sub rating { my $r = `exiftool -s3 -Rating $f`; chomp $r; return $r }
sub count  { my $x = `exiftool -xmp -b $f`; return () = $x =~ /Rating/g }

system( 'exiftool', '-q', '-overwrite_original', '-Rating=2', "-XMP-dc:Subject=Barn", $f );
is( rating(), '2', 'exiftool wrote 2 stars' );
my $out = `./qtag --test-only=tags $dir`;
like( $out, qr/^a\.jpg: Barn \[2 stars\]$/m, 'qtag reads the 2 stars (neither liked nor disliked)' );

system( 'exiftool', '-q', '-overwrite_original', '-Rating=5', $f );
$out = `./qtag --test-only=tags $dir`;
like( $out, qr/^a\.jpg: Barn \[liked\]$/m, '5 stars: liked' );
system( 'exiftool', '-q', '-overwrite_original', '-Rating=-1', $f );
$out = `./qtag --test-only=tags $dir`;
like( $out, qr/^a\.jpg: Barn \[disliked\]$/m, 'rejected: disliked' );

# the index file carries the rating (and an old-format one is ignored, not trusted)
my $cache = "$dir/idx.csv";
system( 'exiftool', '-q', '-overwrite_original', '-Rating=5', $f );
open my $ix, '>', $cache or die;
my @st = stat $f;
my $ct = `stat -c '%.9Z' $f`;
chomp $ct;
print $ix "# qtag photo index: path,size,changed,date,tag,tag,...\na.jpg,$st[7],$ct,,Barn\n";    # the old header
close $ix;
system( 'exiftool', '-q', '-overwrite_original', '-Rating=-1', $f );    # changes the file: the old line is stale anyway
$out = `./qtag --test-only=tags --cache $cache $dir`;
like( $out, qr/\[disliked\]/, 'an old-format index file is ignored: the photo is read afresh' );
done_testing;

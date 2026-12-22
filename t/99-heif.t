#!/usr/bin/perl
# HEIC, HEIF and AVIF: recognised, and converted to JPEG on import (always-convert), keeping date, GPS and colour.
use strict;
use warnings;
use File::Temp qw(tempdir);
use File::Path qw(make_path);
use Test::More;

plan skip_all => 'exiftool, jpegtran or heif-enc missing'
  unless system('which exiftool >/dev/null 2>&1') == 0
  and system('which jpegtran >/dev/null 2>&1') == 0
  and system('which heif-enc >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $lib = "$dir/lib";
my $in  = "$dir/in";
$ENV{XDG_CONFIG_HOME} = "$dir/config";
$ENV{XDG_STATE_HOME}  = "$dir/state";
$ENV{XDG_DATA_HOME}   = "$dir/data";
$ENV{HOME}            = $dir;    # its Trash is $dir/data/Trash, never the real one
make_path( "$dir/config/qtag", "$lib/2020/1225", $in, "$dir/data/Trash" );
my $cfg = "$dir/config/qtag/qtag.cfg";

sub write_cfg {
    my ($extra) = @_;
    open my $uc, '>', $cfg or die;
    print $uc "[naming]\npattern = %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}\n";
    print $uc $extra if defined $extra;
    close $uc;
}
write_cfg();

# a library photo (a library needs one), and an AVIF made from a JPEG with a date, GPS and a rotation
my $seed = "$lib/2020/1225/20201225-a.jpg";
system( './build/fix_test', 'make', $seed ) == 0 or die;
system( 'exiftool', '-q', '-overwrite_original', '-XMP-photoshop:DateCreated=2020-12-25', $seed ) == 0 or die;
my $base = "$dir/base.jpg";
system( './build/fix_test', 'make', $base ) == 0 or die;
system( 'exiftool', '-q', '-overwrite_original', '-DateTimeOriginal=2019:05:11 12:53:31', '-Make=TestCam',
    '-GPSLatitude=39.1', '-GPSLatitudeRef=N', '-Orientation#=6', $base ) == 0 or die;
my $enc = `heif-enc --avif -q 60 $base -o $in/pic.avif 2>&1`;
plan skip_all => 'heif-enc has no AVIF encoder' unless -s "$in/pic.avif";
plan skip_all => 'no AVIF loader for gdk-pixbuf'
  unless system( './build/dedupe_test', 'hash', "$in/pic.avif" ) == 0;

sub listing {
    my @f = map { s{^\Q$lib\E/}{}r } grep { !/qtag-|qtag\.cfg|\.qtag-import/ } split /\n/, `find $lib -type f | sort`;
    return join( ' ', @f );
}

my $out = `./qtag --import=$in --dry-run $lib 2>&1`;
like( $out, qr{pic\.avif -> 2019/0511/\S+\.jpg  \(would convert and copy\)}, 'dry run: an AVIF would be converted' ) or diag $out;
is( listing(), '2020/1225/20201225-a.jpg', 'dry run changed nothing' );
is( scalar( () = glob("$lib/.qtag-import-*") ), 0, 'dry run left no working folder' );

$out = `./qtag --import=$in $lib 2>&1`;
is( $? >> 8, 0, 'import succeeds' ) or diag $out;
like( $out, qr/1 copied in \(1 converted\), 0 already there, 0 failed/, 'summary' ) or diag $out;
my ($jpg) = glob("$lib/2019/0511/*.jpg");
ok( $jpg && -s $jpg, 'filed by the date in its EXIF, as a JPEG' ) or diag $out;
like( `exiftool -s3 -FileType $jpg`,         qr/^JPEG/,                'it is a JPEG' );
like( `exiftool -s3 -DateTimeOriginal $jpg`, qr/2019:05:11 12:53:31/, 'the date taken is kept' );
like( `exiftool -s3 -GPSLatitude $jpg`,      qr/39 deg 6'/,           'the GPS position is kept' );
like( `exiftool -s3 -Make $jpg`,             qr/TestCam/,              'the camera is kept' );
like( `exiftool -s3 -Orientation $jpg`,      qr/Horizontal \(normal\)/, 'the orientation is upright' );
like( `exiftool -s3 -ImageSize $jpg`,        qr/^64x48$/,              'the size is that of the picture' );
ok( -e "$in/pic.avif", 'a copy leaves the original' );
is( scalar( () = glob("$lib/.qtag-import-*") ), 0, 'no working folder is left behind' );

$out = `./qtag --import=$in $lib 2>&1`;
like( $out, qr/pic\.avif: already there/, 'again: the same picture is recognised, though it came as an AVIF' );
like( $out, qr/0 copied in, 1 already there, 0 failed/, 'again: nothing new' );
is( scalar( () = glob("$lib/2019/0511/*.jpg") ), 1, 'again: no second copy' );

# no extension: the contents say AVIF
system( 'cp', "$in/pic.avif", "$in/noext" );
unlink "$in/pic.avif";
$out = `./qtag --import=$in/noext --dry-run $lib 2>&1`;
like( $out, qr{noext: already there}, 'no extension: sniffed as AVIF, converted, and its picture is there already' ) or diag $out;
system( 'cp', "$in/noext", "$in/pic.avif" );
unlink "$in/noext";

# move: the original goes once the JPEG is in
make_path("$dir/in2");
system( 'jpegtran', '-copy', 'all', '-flip', 'horizontal', '-outfile', "$dir/base2.jpg", $base ) == 0 or die;
system( 'heif-enc', '--avif', '-q', '60', "$dir/base2.jpg", '-o', "$dir/in2/two.avif" );
$out = `./qtag --import=$dir/in2 --move $lib 2>&1`;
like( $out, qr/two\.avif -> 2019\/0511\/\S*two\.jpg  \(converted\)/, '--move: converted' ) or diag $out;
ok( !-e "$dir/in2/two.avif", '--move: the original is gone from where it was' );
like( $out, qr/\(converted\), moved to the Trash/, '--move: the original is said to be in the Trash' );
ok( -e "$dir/data/Trash/files/two.avif", '--move: the original is in the Trash' );

# a higher quality makes a bigger JPEG
my @size;
for my $q ( 50, 97 ) {
    my $l2 = "$dir/lib$q";
    make_path("$l2/2020/1225");
    system( 'cp', $seed, "$l2/2020/1225/" );
    write_cfg("heif-jpeg-quality = $q\n");
    `./qtag --import=$in/pic.avif $l2 2>&1`;
    my ($f) = glob("$l2/2019/0511/*.jpg");
    push @size, $f ? -s $f : 0;
}
cmp_ok( $size[1], '>', $size[0], 'heif-jpeg-quality: a higher value gives a bigger file' );

# always-convert off: kept as an AVIF, with its tags in a sidecar when written
my $l3 = "$dir/lib3";
make_path("$l3/2020/1225");
system( 'cp', $seed, "$l3/2020/1225/" );
write_cfg("always-convert =\n");
$out = `./qtag --import=$in/pic.avif $l3 2>&1`;
like( $out, qr{pic\.avif -> 2019/0511/\S+\.avif$}m, 'always-convert empty: the AVIF comes in as it is' ) or diag $out;
$out = `./qtag --import=$in/pic.avif --convert $l3 2>&1`;
like( $out, qr{already there|\(converted\)}, '--convert with an empty always-convert converts it' ) or diag $out;

# Check and Fix see an AVIF in the library as one to convert, without --convert
write_cfg();
make_path("$dir/lib4/2020/1225");
system( 'cp', $seed, "$dir/lib4/2020/1225/" );
system( 'cp', "$in/pic.avif", "$dir/lib4/2019_05_11_pic.avif" );
$out = `./qtag --check-paths $dir/lib4 2>&1`;
like( $out, qr/convert avif to jpg|1 to convert/, '--check-paths: an AVIF is to be converted' ) or diag $out;

# an import path that does not exist is an error, with a hint for a literal ~
$out = `./qtag --import=~/no-such-dir-qtag --dry-run $lib 2>&1`;
is( $? >> 8, 2, 'a missing import path exits 2' );
like( $out, qr/no such file or folder.*shell expands ~/, '... and explains a literal ~' ) or diag $out;
$out = `./qtag --import $dir/nonesuch --dry-run $lib 2>&1`;
like( $out, qr/nonesuch: no such file or folder/, 'a missing path is named' );
open my $tx, '>', "$dir/note.txt" or die; print $tx "x\n"; close $tx;
$out = `./qtag --import $dir/note.txt --dry-run $lib 2>&1`;
like( $out, qr/note\.txt: not a photo or video/, 'a named file that is not a photo is reported, not dropped silently' );

# config errors
write_cfg("always-convert = jpg\n");
$out = `./qtag --import=$in/pic.avif --dry-run $lib 2>&1`;
is( $? >> 8, 1, 'always-convert = jpg is an error' );
like( $out, qr/always-convert/, '... that names the key' );
write_cfg("heif-jpeg-quality = 500\n");
$out = `./qtag --import=$in/pic.avif --dry-run $lib 2>&1`;
is( $? >> 8, 1, 'heif-jpeg-quality out of range is an error' );
done_testing;

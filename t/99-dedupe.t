#!/usr/bin/perl
# qtag --import --dedupe: a photo whose picture is already in the library is merged into it, not brought in again.
use strict;
use warnings;
use File::Temp qw(tempdir);
use File::Path qw(make_path);
use Test::More;

plan skip_all => 'exiftool or jpegtran missing'
  unless system('which exiftool >/dev/null 2>&1') == 0 and system('which jpegtran >/dev/null 2>&1') == 0;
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

sub meta {
    my ($f) = @_;
    my $t = `exiftool -s3 -sep ', ' -XMP-dc:Subject -XMP-dc:Description -XMP-photoshop:DateCreated -XMP-xmp:Rating $f`;
    $t =~ s/\n/ | /g;
    return $t;
}
sub tags { my ($f) = @_; my $t = `exiftool -s3 -sep ',' -XMP-dc:Subject $f`; chomp $t; return $t }

my $a = "$lib/2020/1225/20201225-sunset.jpg";
system( './build/fix_test', 'make', $a ) == 0 or die;
system( 'exiftool', '-q', '-overwrite_original', '-XMP-photoshop:DateCreated=2020-12-25',
    '-XMP-dc:Subject=beach', '-XMP-dc:Description=orig', $a ) == 0 or die;

# IMG_001: the same picture under another name, other tags, comment, date, rating and an EXIF field
system( 'cp', $a, "$in/IMG_001.jpg" );
system( 'exiftool', '-q', '-overwrite_original', '-XMP-dc:Subject+=dog', '-XMP-dc:Subject+=beach', '-XMP-dc:Description=from phone',
    '-XMP-photoshop:DateCreated=2020-12-26', '-XMP-xmp:Rating=4', '-EXIF:Artist=zed', "$in/IMG_001.jpg" ) == 0 or die;
# other: a different picture
system( 'jpegtran', '-flip', 'horizontal', '-outfile', "$in/other.jpg", $a ) == 0 or die;
isnt( `cmp $a $in/IMG_001.jpg 2>&1`, '', 'test setup: the copy differs in bytes' );

my $before = meta($a);
my $out    = `./qtag --import=$in --dedupe --dry-run $lib 2>&1`;
is( $? >> 8, 0, 'dry run succeeds' ) or diag $out;
like( $out, qr/IMG_001\.jpg: same picture as 2020\/1225\/20201225-sunset\.jpg: would merge \+1 tag \(dog\), comment added, date kept 2020-12-25 \(the new copy has 2020-12-26\), rating set to 4/, 'dry run says what it would merge' );
like( $out, qr/other\.jpg -> undated\/other\.jpg  \(would copy\)/, 'dry run: the other picture would be copied' );
like( $out, qr/1 would be copied in, 1 merged, 0 already there, 0 failed/, 'dry run summary' );
is( meta($a), $before, 'dry run changed nothing' );

# without --dedupe: both copied in as photos of their own
$out = `./qtag --import=$in/IMG_001.jpg --dry-run $lib 2>&1`;
like( $out, qr/IMG_001\.jpg -> .*\(would copy\)/, 'without --dedupe the copy would come in as another photo' );

$out = `./qtag --import=$in --dedupe $lib 2>&1`;
is( $? >> 8, 0, 'dedupe import succeeds' ) or diag $out;
like( $out, qr/1 copied in, 1 merged, 0 already there, 0 failed/, 'summary' );
is( tags($a), 'beach,dog', 'tags merged, none twice' );
like( meta($a), qr/beach, dog \| orig \| from phone \| 2020:12:25 \| 4 \|/, 'comment appended, date kept, rating taken' );
like( `exiftool -s3 -EXIF:Artist $a`, qr/^$/, 'the existing photo gets no EXIF from the copy' );
ok( -e "$in/IMG_001.jpg", 'a copy leaves the original' );
ok( -s "$lib/qtag-content.csv", 'the hash cache was written' );
my @files = split /\n/, `cd $lib && find . -name '*.jpg' | sort`;
is( scalar(@files), 2, 'the merged copy did not become a photo of its own' );

# again: nothing more to merge, comment not repeated
$out = `./qtag --import=$in/IMG_001.jpg --dedupe $lib 2>&1`;
like( $out, qr/same picture as/, 'again: still recognised' );
like( meta($a), qr/\| orig \| from phone \| /, 'again: comment not added twice' );
is( tags($a), 'beach,dog', 'again: tags unchanged' );

# the imported copy wins a disagreement
$out = `./qtag --import=$in/IMG_001.jpg --dedupe=new $lib 2>&1`;
like( $out, qr/date changed to 2020-12-26 \(was 2020-12-25\)/, '--dedupe=new: the copy\'s date wins' );
like( meta($a), qr/2020:12:26/, 'the date was written' );
$out = `./qtag --import=$in/IMG_001.jpg --dedupe=bogus $lib 2>&1`;
is( $? >> 8, 2, 'a bad --dedupe value is a usage error' );

# --move removes the original once merged
system( 'cp', "$in/IMG_001.jpg", "$in/IMG_002.jpg" );
$out = `./qtag --import=$in/IMG_002.jpg --dedupe --move $lib 2>&1`;
like( $out, qr/same picture as .*, moved to the Trash/, '--move: the merged original goes to the Trash' );
ok( !-e "$in/IMG_002.jpg", '--move: it is gone from where it was' );
ok( -e "$dir/data/Trash/files/IMG_002.jpg", '--move: it is in the Trash' );

# the config file turns it on; --no-dedupe turns it off again
make_path("$dir/in2");
system( 'cp', "$in/IMG_001.jpg", "$dir/in2/IMG_003.jpg" );
$out = `./qtag --import=$dir/in2 --dry-run $lib 2>&1`;
like( $out, qr/IMG_003\.jpg -> /, 'default: dedupe is off' );
write_cfg("[import]\ndedupe = yes\nprefer = new\n");
$out = `./qtag --import=$dir/in2 --dry-run $lib 2>&1`;
like( $out, qr/IMG_003\.jpg: same picture as/, '[import] dedupe = yes turns it on' );
$out = `./qtag --import=$dir/in2 --dry-run --no-dedupe $lib 2>&1`;
like( $out, qr/IMG_003\.jpg -> /, '--no-dedupe wins over the config file' );
write_cfg("[import]\ndedupe = maybe\n");
$out = `./qtag --import=$dir/in2 --dry-run $lib 2>&1`;
is( $? >> 8, 1, 'a bad [import] value is an error' );
like( $out, qr/\[import\] dedupe/, '... that names it' );
write_cfg();

# a video: the file's bytes are the picture, the tags are in the sidecar and merge
for my $n ( 'one', 'two' ) {
    open my $v, '>', ( $n eq 'one' ? "$lib/clip-one.mp4" : "$in/clip-two.mp4" ) or die;
    print $v "pretend video bytes";
    close $v;
}
open my $s1, '>', "$lib/clip-one.mp4.xmp" or die;
print $s1 qq{<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:subject><rdf:Bag><rdf:li>alpha</rdf:li></rdf:Bag></dc:subject></rdf:Description></rdf:RDF></x:xmpmeta>};
close $s1;
open my $s2, '>', "$in/clip-two.mp4.xmp" or die;
print $s2 qq{<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:subject><rdf:Bag><rdf:li>bravo</rdf:li></rdf:Bag></dc:subject></rdf:Description></rdf:RDF></x:xmpmeta>};
close $s2;
$out = `./qtag --import=$in/clip-two.mp4 --dedupe $lib 2>&1`;
like( $out, qr/clip-two\.mp4: same picture as clip-one\.mp4: \+1 tag \(bravo\)/, 'a video: sidecar tags merge' ) or diag $out;
my $sc = do { local ( @ARGV, $/ ) = "$lib/clip-one.mp4.xmp"; <> };
like( $sc, qr/alpha.*bravo|bravo.*alpha/s, 'both tags are in the existing sidecar' );

# the key and hash ignore tags: a JPEG tagged differently has the same hash
my $h1 = `./build/dedupe_test hash $a`;
my $h2 = `./build/dedupe_test hash $in/IMG_001.jpg`;
is( $h1, $h2, 'hash: tags and EXIF are not the picture' );
my $h3 = `./build/dedupe_test hash $in/other.jpg`;
isnt( $h1, $h3, 'hash: another picture differs' );

# two new copies of one picture in the same batch: one comes in, the other is merged into it
make_path("$dir/in3");
system( 'jpegtran', '-flip', 'vertical', '-outfile', "$dir/in3/c1.jpg", $a ) == 0 or die;
system( 'cp', "$dir/in3/c1.jpg", "$dir/in3/c2.jpg" );
system( 'exiftool', '-q', '-overwrite_original', '-XMP-dc:Subject=one', "$dir/in3/c1.jpg" ) == 0 or die;
system( 'exiftool', '-q', '-overwrite_original', '-XMP-dc:Subject=two', "$dir/in3/c2.jpg" ) == 0 or die;
$out = `./qtag --import=$dir/in3 --dedupe --dry-run $lib 2>&1`;
like( $out, qr/1 would be copied in, 1 merged/, 'a batch with a repeat: dry run' ) or diag $out;
$out = `./qtag --import=$dir/in3 --dedupe $lib 2>&1`;
like( $out, qr/1 copied in, 1 merged, 0 already there, 0 failed/, 'a batch with a repeat: one in, one merged' ) or diag $out;
is( tags("$lib/undated/c1.jpg"), 'one,two', 'the repeat\'s tags are on the one that came in' );
done_testing;

#!/usr/bin/perl
# Several files and folders as arguments, the library's top folder, the smart reader, case and extension
# spellings, format conversion; --test-only.
use strict;
use warnings;
use File::Temp qw(tempdir);
use File::Path qw(make_path);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $lib = "$dir/lib";
$ENV{XDG_CONFIG_HOME} = "$dir/config";    # never the real config, state or Trash
$ENV{XDG_STATE_HOME}  = "$dir/state";
$ENV{XDG_DATA_HOME}   = "$dir/data";
$ENV{HOME}            = $dir;

# A JPEG at rel (in $lib), with its Date field set to date (none when undef).
sub photo {
    my ( $rel, $date ) = @_;
    my $f = "$lib/$rel";
    ( my $d = $f ) =~ s{/[^/]+$}{};
    make_path($d);
    system( './build/fix_test', 'make', $f ) == 0 or die;
    system( 'exiftool', '-q', '-overwrite_original', "-XMP-photoshop:DateCreated=$date", $f ) if defined $date;
    return $f;
}

# A small image in another format, made with ImageMagick (frames > 1: an animated GIF).
sub image {
    my ( $rel, $frames ) = @_;
    my $f = "$lib/$rel";
    ( my $d = $f ) =~ s{/[^/]+$}{};
    make_path($d);
    my @c = $frames ? ( '-delay', '10', map { "xc:" . ( $_ % 2 ? 'red' : 'blue' ) } 1 .. $frames ) : ('xc:orange');
    system( 'convert', '-size', '32x24', @c, $f ) == 0 or die "convert $f";
    return $f;
}

# The default pattern: %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}
photo( '2020/1225/20201225-a.jpg', '2020-12-25' );
photo( '2020/1225/20201225-b.jpg', '2020-12-25' );
photo( '2019/20190511/20190511-125331-img.jpg', '2019-05-11' );    # the old day-folder layout
photo( 'undated/IMG_20180102_030405.JPG', undef );                  # a camera name: the date is in it
photo( 'undated/Party Time.JPEG', '2017-06-07' );
photo( 'misc/screen.jpg', '2016-01-01' );
open my $ix, '>', "$lib/qtag-index.csv" or die;    # marks the library's top
close $ix;
make_path("$dir/other");
system( './build/fix_test', 'make', "$dir/other/z.jpg" ) == 0 or die;

# --test-only=args: what the arguments come to
my $out = `./qtag --test-only=args $lib/2020/1225/20201225-a.jpg $lib/2020/1225/20201225-b.jpg`;
is( $? >> 8, 0, 'args: exit 0' );
like( $out, qr{^library: \Q$lib\E$}m, 'two files: the library found above them (the pattern fits)' );
like( $out, qr{^whole: no$}m,                         'two files: part of the library' );
like( $out, qr{^index: \Q$lib\E/qtag-index\.csv$}m, 'its index file' );
like( $out, qr{^photos: 2$}m,                         'only those two photos' );
like( $out, qr{^start: \Q$lib\E/2020/1225/20201225-a\.jpg$}m, 'starts on the first' );
$out = `./qtag --test-only=args $lib/undated`;
like( $out, qr{^library: \Q$lib\E$}m, 'undated folder: the library above' );
$out = `./qtag --test-only=args $lib/misc`;
like( $out, qr{^library: \Q$lib\E$}m, 'other folder: the library with the index file' );
$out = `./qtag --test-only=args $lib`;
like( $out, qr{^whole: yes$}m, 'the library itself: whole' );
like( $out, qr{^photos: 6$}m,  'all its photos' );
$out = `./qtag --test-only=args $lib/2020 $lib/undated/IMG_20180102_030405.JPG`;
like( $out, qr{^photos: 3$}m, 'a folder and a file together' );
$out = `./qtag --test-only=args $lib/2020 $dir/other 2>&1`;
is( $? >> 8, 2, 'two libraries: exit 2' );
like( $out, qr/different libraries/, 'two libraries: says so' );
$out = `./qtag --test-only=args $lib/qtag-index.csv 2>&1`;
like( $out, qr/not a photo, video or folder/, 'not a photo: refused' );
$out = `./qtag --test-only=CONFIG $lib`;
like( $out, qr{^\[naming\]\npattern = %Y/%m%d/%Y%m%d-\{serial\}-\{slug\}\.\{ext\}$}m, 'CONFIG: the naming pattern' );
like( $out, qr{^jpeg-quality = 92$}m,                       'CONFIG: built-in values filled in' );
like( $out, qr{^\[places\]  \(}m,                           'CONFIG: places' );
system( 'exiftool', '-q', '-overwrite_original', '-XMP-dc:Subject=Barn', '-XMP-dc:Subject=People/Jane Doe',
    "$lib/2020/1225/20201225-a.jpg" );
$out = `./qtag --test-only=Tags $lib/2020`;
like( $out, qr{^2020/1225/20201225-a\.jpg: Barn, People/Jane Doe$}m, 'TAGS: the tags, any case of WHAT' );
like( $out, qr{^2020/1225/20201225-b\.jpg:$}m,                       'TAGS: none' );
system("./qtag --test-only=what $lib 2>/dev/null");
is( $? >> 8, 2, 'unknown --test-only: exit 2' );

# --test-only=names: how paths read
$out = `./qtag --test-only=names $lib`;
like( $out, qr{^undated/IMG_20180102_030405\.JPG \| - \| 2018-01-02 \| - \| 030405 \| IMG \| JPG \| fix \| 2018/0102/20180102-030405-img\.jpg \|}m,
    'camera name: date read, undelimited 030405 is a serial, slug and extension tidied' );
like( $out, qr{^2019/20190511/20190511-125331-img\.jpg \| 2019-05-11 \| 2019-05-11 \| 2019-05-11 \| 125331 \| img \| jpg \| fix \| 2019/0511/}m,
    'old layout: read, serial kept, moved to the new folder' );
like( $out, qr{^misc/screen\.jpg \| .* \| unknown \|}m, 'misc: not read' );

# --check-paths: case and extension spelling
$out = `./qtag --check-paths $lib`;
like( $out, qr{^undated/Party Time\.JPEG -> 2017/0607/20170607-party time\.jpg  \(file name, extension and folder\)$}m,
    'lower case slug, .jpg, date' );
unlike( $out, qr{convert}, 'no conversion unless asked' );

# --convert: other formats to JPEG; animations kept
image( '2021/0304/20210304-chart.png', 0 );
open my $sc, '>', "$lib/2021/0304/20210304-chart.png.xmp" or die;
print $sc '<?xpacket begin="" id="W5M0MpCehiHzreSzNTczkc9d"?><x:xmpmeta xmlns:x="adobe:ns:meta/">'
  . '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description rdf:about="" '
  . 'xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/" '
  . 'xmlns:xmp="http://ns.adobe.com/xap/1.0/" photoshop:DateCreated="2021-03-04" xmp:Rating="4">'
  . '<dc:subject><rdf:Bag><rdf:li>Charts</rdf:li></rdf:Bag></dc:subject>'
  . '</rdf:Description></rdf:RDF></x:xmpmeta><?xpacket end="w"?>';
close $sc;
image( '2021/0304/20210304-spin.gif', 3 );
$out = `./qtag --check-paths --convert $lib`;
like( $out, qr{^2021/0304/20210304-chart\.png -> 2021/0304/20210304-chart\.jpg  \(convert png to jpg\)$}m, 'png: convert' );
like( $out, qr{^2021/0304/20210304-spin\.gif: animated, kept as gif$}m, 'animated gif: kept' );
like( $out, qr{1 to convert, 1 animated kept}, 'convert counts' );
$out = `./qtag --fix-paths --convert $lib`;
ok( -f "$lib/2021/0304/20210304-chart.jpg", 'converted JPEG written' );
ok( !-e "$lib/2021/0304/20210304-chart.png" && !-e "$lib/2021/0304/20210304-chart.png.xmp",
    'original and sidecar gone from the library' );
ok( -f "$dir/data/Trash/files/20210304-chart.png" && -f "$dir/data/Trash/files/20210304-chart.png.xmp",
    'both in the Trash' );
my $tags = `exiftool -s3 -XMP-dc:Subject -XMP-photoshop:DateCreated -XMP-xmp:Rating $lib/2021/0304/20210304-chart.jpg`;
like( $tags, qr/^Charts\n2021[-:]03[-:]04\n4\n$/, 'every XMP field moved into the JPEG (tags, date, rating)' );
ok( -f "$lib/2021/0304/20210304-spin.gif", 'animated gif left' );
ok( -f "$lib/2017/0607/20170607-party time.jpg",            'renamed: case and extension' );
ok( -f "$lib/2018/0102/20180102-030405-img.jpg",            'camera name filed by its date' );
ok( -f "$lib/2019/0511/20190511-125331-img.jpg" && !-d "$lib/2019/20190511", 'old layout moved; empty folder gone' );
ok( -f "$lib/misc/screen.jpg", 'misc untouched' );
$out = `./qtag --check-paths --convert $lib`;
like( $out, qr{^\d+ photos: \d+ fine, 0 to fix, 0 to date from their paths, 0 to convert, 1 animated kept, 0 date conflicts}m, 'all done' );

# preferred-format = png: other stills become PNGs, losslessly; the sidecar comes along
open my $pc, '>', "$dir/png.cfg" or die;
print $pc "[naming]\npreferred-format = png\nallowed-formats = jpg, png\n";
close $pc;
image( '2022/0101/20220101-map.bmp', 0 );
open my $bs, '>', "$lib/2022/0101/20220101-map.bmp.xmp" or die;
print $bs '<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
  . '<rdf:Description rdf:about="" xmlns:dc="http://purl.org/dc/elements/1.1/" '
  . 'xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/" photoshop:DateCreated="2022-01-01">'
  . '<dc:subject><rdf:Bag><rdf:li>Maps</rdf:li></rdf:Bag></dc:subject></rdf:Description></rdf:RDF></x:xmpmeta>';
close $bs;
image( '2023/0405/20230405-scan.tif', 0 );    # no sidecar: its date is only in its own EXIF
system( 'exiftool', '-q', '-overwrite_original', '-DateTimeOriginal=2023:04:05 06:07:08',
    "$lib/2023/0405/20230405-scan.tif" );
$out = `./qtag --check-paths --convert --config $dir/png.cfg $lib`;
like( $out, qr{^2022/0101/20220101-map\.bmp -> 2022/0101/20220101-map\.png  \(convert bmp to png\)$}m, 'bmp: to png' );
like( $out, qr{^2023/0405/20230405-scan\.tif -> 2023/0405/20230405-scan\.png  }m,                    'tif: to png' );
unlike( $out, qr{\.jpg -> .*convert}, 'JPEGs are never converted' );
$out = `./qtag --fix-paths --convert --config $dir/png.cfg $lib`;
ok( -f "$lib/2022/0101/20220101-map.png" && -f "$lib/2022/0101/20220101-map.png.xmp", 'png and its sidecar written' );
ok( !-e "$lib/2022/0101/20220101-map.bmp" && -f "$dir/data/Trash/files/20220101-map.bmp.xmp", 'old ones in the Trash' );
like( `cat $lib/2022/0101/20220101-map.png.xmp`, qr{Maps}, 'tags carried in the sidecar' );
like( `cat $lib/2023/0405/20230405-scan.png.xmp`, qr{2023-04-05}, "the TIFF's own EXIF date kept as the Date field" );
open $pc, '>', "$dir/bad2.cfg" or die;
print $pc "[naming]\npreferred-format = png\nallowed-formats = png\n";
close $pc;
$out = `./qtag --check-paths --config $dir/bad2.cfg $lib 2>&1`;
like( $out, qr/must include jpg/, 'a config that would convert JPEGs is refused' );

# leave-alone
open my $c, '>', "$dir/la.cfg" or die;
print $c "[naming]\nleave-alone = undated, 2021\n";
close $c;
photo( 'undated/c.jpg', '2015-05-05' );
$out = `./qtag --check-paths --config $dir/la.cfg $lib`;
unlike( $out, qr{undated/c\.jpg ->}, 'leave-alone folder not touched' );
like( $out, qr{, 3 left alone$}m, 'counted as left alone' );
done_testing;

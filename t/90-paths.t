#!/usr/bin/perl
# qtag --check-paths / --fix-paths: names and folders against the [naming] pattern.
use strict;
use warnings;
use File::Temp qw(tempdir);
use File::Path qw(make_path);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $lib = "$dir/lib";
$ENV{XDG_CONFIG_HOME} = "$dir/config";    # never the real config or state
$ENV{XDG_STATE_HOME}  = "$dir/state";
$ENV{XDG_DATA_HOME}   = "$dir/data";      # its Trash
make_path("$dir/config/qtag");
open my $uc, '>', "$dir/config/qtag/qtag.cfg" or die;    # the day-folder layout these photos use
print $uc "[naming]\npattern = %Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}\n";
close $uc;

# A photo at rel, with its Date field set to date (none when undef).
sub photo {
    my ( $rel, $date ) = @_;
    my $f = "$lib/$rel";
    ( my $d = $f ) =~ s{/[^/]+$}{};
    make_path($d);
    system( './build/fix_test', 'make', $f ) == 0 or die;
    system( 'exiftool', '-q', '-overwrite_original', "-XMP-photoshop:DateCreated=$date", $f ) if defined $date;
    return $f;
}

# Every file under the library, relative.
sub listing {
    my @f = map { s{^\Q$lib\E/}{}r } split /\n/, `find $lib -type f | sort`;
    return join( "\n", @f ) . "\n";
}
photo( '2020/20201225/20201225-a.jpg', '2020-12-25' );               # fine
photo( 'undated/b.jpg',                '2021-03-04' );               # to fix
photo( '2019/20190511/20190511-c.jpg', '2012-03-21' );               # date conflict
photo( 'misc/d.jpg',                   '2020-01-01' );               # not in the pattern
photo( 'undated/e.jpg',                '2020-12-25' );               # its new name is taken:
photo( '2020/20201225/20201225-e.jpg', '2020-12-25' );
photo( '2018/2018-undated/201805-f.jpg', '2018-05-06' );             # more precise now; its folder empties
photo( '2017/20170102/20170102-0042-g.jpg', undef );                 # date from the path: fine
make_path("$lib/undated");
open my $v, '>', "$lib/undated/clip.mp4" or die;                     # a video with a sidecar
close $v;
open my $x, '>', "$lib/undated/clip.mp4.xmp" or die;
print $x '<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
  . '<rdf:Description rdf:about="" xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/" '
  . 'photoshop:DateCreated="2022-06-07T10:11:12"/></rdf:RDF></x:xmpmeta>';
close $x;

my $before = listing();
my $sums   = `cd $lib && find . -type f | sort | xargs md5sum`;
my $out    = `./qtag --check-paths --no-cache $lib`;
is( $? >> 8, 1, 'check: things to fix, exit 1' );
like( $out, qr{^undated/b\.jpg -> 2021/20210304/20210304-b\.jpg  \(file name and folder\)$}m, 'undated photo: name and folder' );
like( $out, qr{^2018/2018-undated/201805-f\.jpg -> 2018/20180506/20180506-f\.jpg  \(file name and folder\)$}m, 'month-only path, day date' );
like( $out, qr{^undated/clip\.mp4 -> 2022/20220607/20220607-clip\.mp4 }m, 'video dated by its sidecar' );
like( $out, qr{^2019/20190511/20190511-c\.jpg -> 2012/20120321/20120321-c\.jpg  \(CONFLICT: .*2019-05-11.*2012-03-21}m, 'date conflict' );
like( $out, qr{^undated/e\.jpg -> 2020/20201225/20201225-e\.jpg  \(TAKEN}m, 'name taken' );
like( $out, qr{^misc/d\.jpg: does not fit the naming pattern$}m, 'not in the pattern' );
unlike( $out, qr{20201225-a\.jpg|0042-g}, 'conforming photos are not listed' );
like( $out, qr{^9 photos: 3 fine, 3 to fix, 1 date conflicts, 1 names taken, 1 not in the pattern$}m, 'summary' );
is( listing(), $before, 'check moves nothing' );
is( `cd $lib && find . -type f | sort | xargs md5sum`, $sums, 'check changes nothing' );

system("./qtag --fix-paths -r --no-cache $lib 2>/dev/null");
is( $? >> 8, 2, '--fix-paths with --read-only: exit 2' );
system("./qtag --fix-paths --check-paths --no-cache $lib 2>/dev/null");
is( $? >> 8, 2, 'two modes: exit 2' );

$out = `./qtag --fix-paths --no-cache $lib`;
is( $? >> 8, 1, 'fix: conflicts and taken names left, exit 1' );
like( $out, qr{^9 photos: 3 fine, 3 moved, 1 date conflicts, 1 names taken, 1 not in the pattern$}m, 'fix summary' );
ok( -f "$lib/2021/20210304/20210304-b.jpg" && !-e "$lib/undated/b.jpg", 'photo moved' );
ok( -f "$lib/2022/20220607/20220607-clip.mp4" && -f "$lib/2022/20220607/20220607-clip.mp4.xmp", 'video moved with its sidecar' );
ok( !-e "$lib/undated/clip.mp4.xmp", 'no sidecar left behind' );
ok( !-d "$lib/2018/2018-undated" && -d "$lib/2018", 'emptied folder removed, up to one still in use' );
ok( -f "$lib/2019/20190511/20190511-c.jpg" && -f "$lib/undated/e.jpg" && -f "$lib/misc/d.jpg", 'the rest left alone' );
$out = `./qtag --check-paths --no-cache $lib`;
like( $out, qr{^9 photos: 6 fine, 0 to fix, 1 date conflicts, 1 names taken, 1 not in the pattern$}m, 'checked again: fixed' );

# The index file follows the moves (dates read from it when current).
$out = `./qtag --check-paths $lib`;    # no index yet: reads the photos
ok( !-e "$lib/qtag-index.csv", 'check writes no index file' );
photo( 'undated/h.jpg', '2023-01-02' );
my $st = `stat -c '%s %.9Z' $lib/undated/h.jpg`;
my ( $size, $ct ) = split ' ', $st;
open my $ix, '>', "$lib/qtag-index.csv" or die;
print $ix "# qtag photo index: path,size,changed,date,rating,tag,...\nundated/h.jpg,$size,$ct,2024-05-06,4,tagA\n";    # the index says 2024 (and is current)
close $ix;
$out = `./qtag --check-paths $lib`;
like( $out, qr{^undated/h\.jpg -> 2024/20240506/20240506-h\.jpg}m, 'date taken from a current index line' );
$out = `./qtag --fix-paths $lib`;
like( `cat $lib/qtag-index.csv`, qr{^2024/20240506/20240506-h\.jpg,\d+,\d+\.\d+,2024-05-06,4,tagA$}m, 'index line moved with the photo (rating kept)' );

# A pattern of one's own, and a bad one.
open my $c, '>', "$dir/own.cfg" or die;
print $c "[naming]\npattern = by-year/%Y/{slug}-%Y%m%d.{ext}\nundated-string = no-date\n";
close $c;
$out = `./qtag --check-paths --no-cache --config $dir/own.cfg $lib`;
like( $out, qr{^2021/20210304/20210304-b\.jpg -> by-year/2021/b-20210304\.jpg  }m, 'own pattern: old names read and renamed' );
open $c, '>', "$dir/bad.cfg" or die;
print $c "[naming]\npattern = %Y/%H%M-{slug}.{ext}\n";
close $c;
$out = `./qtag --check-paths --no-cache --config $dir/bad.cfg $lib 2>&1`;
is( $? >> 8, 1, 'bad pattern: exit 1' );
like( $out, qr/\[naming\]: pattern .*separator/, 'bad pattern: says why' );
done_testing;

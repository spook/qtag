#!/usr/bin/perl
# qtag --import / --move: photos from outside brought into the library, filed by the [naming] pattern.
use strict;
use warnings;
use File::Temp qw(tempdir);
use File::Path qw(make_path);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $lib = "$dir/lib";
my $in  = "$dir/in";
$ENV{XDG_CONFIG_HOME} = "$dir/config";
$ENV{XDG_STATE_HOME}  = "$dir/state";
$ENV{XDG_DATA_HOME}   = "$dir/data";
$ENV{HOME}            = $dir;    # its Trash is $dir/data/Trash, never the real one
make_path( "$dir/config/qtag", "$lib/2020/1225", "$in/sub", "$dir/data/Trash" );
open my $uc, '>', "$dir/config/qtag/qtag.cfg" or die;
print $uc "[naming]\npattern = %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}\n";
close $uc;

sub photo {
    my ( $f, $date ) = @_;
    system( './build/fix_test', 'make', $f ) == 0 or die;
    system( 'exiftool', '-q', '-overwrite_original', "-XMP-photoshop:DateCreated=$date", $f ) if defined $date;
}

sub listing {
    my @f = map { s{^\Q$lib\E/}{}r } grep { !/qtag-index|qtag\.cfg/ } split /\n/, `find $lib -type f | sort`;
    return join( ' ', @f );
}
photo( "$lib/2020/1225/20201225-a.jpg", '2020-12-25' );
photo( "$in/IMG_20190511_125331.JPG", undef );    # the date is in its name
photo( "$in/sub/dated.jpg",           '2021-03-04' );    # its own date wins
open my $v, '>', "$in/sub/clip.mp4" or die;               # a video with a sidecar: both go
close $v;
open my $s, '>', "$in/sub/clip.mp4.xmp" or die;
print $s '<x:xmpmeta xmlns:x="adobe:ns:meta/"/>';
close $s;
open my $t, '>', "$in/notes.txt" or die;                 # not a photo: ignored
close $t;
system( 'cp', "$lib/2020/1225/20201225-a.jpg", "$in/20201225-a.jpg" );

my $out = `./qtag --import=$in $lib 2>&1`;
is( $? >> 8, 0, 'import succeeds' ) or diag $out;
like( $out, qr/4 copied in, 0 already there, 0 failed|3 copied in, 1 already there, 0 failed/, 'summary' );
is( listing(),
    '2019/0511/20190511-125331-img.jpg 2020/1225/20201225-a.jpg 2021/0304/20210304-dated.jpg '
      . 'undated/clip.mp4 undated/clip.mp4.xmp',
    'filed by date, sidecar along' );
ok( -e "$in/IMG_20190511_125331.JPG", 'copy leaves the originals' );

$out = `./qtag --import=$in $lib 2>&1`;
like( $out, qr/0 copied in, \d already there, 0 failed/, 'again: nothing new' );

# same name, different contents: numbered, never overwritten
open my $x, '>>', "$in/sub/dated.jpg" or die;
print $x "more";
close $x;
$out = `./qtag --import=$in/sub/dated.jpg $lib 2>&1`;
like( $out, qr{-> 2021/0304/20210304-dated-2\.jpg}, 'a name in use gets -2' );

# no extension: the contents say it is a JPEG, so it is brought in as one, filed by its date
photo( "$in/sub/noext", '2022-02-03' );
$out = `./qtag --import=$in/sub/noext $lib 2>&1`;
like( $out, qr{-> 2022/0203/20220203-noext\.jpg}, 'no extension: sniffed as a JPEG, named by the pattern' );

# move
$out = `./qtag --import=$in --move $lib 2>&1`;
is( $? >> 8, 0, 'move succeeds' ) or diag $out;
ok( !-e "$in/sub/clip.mp4" && !-e "$in/sub/clip.mp4.xmp", 'moved: originals and sidecars gone' );
ok( -e "$in/notes.txt", 'moved: a non-photo stays' );

$out = `./qtag --move $lib 2>&1`;
is( $? >> 8, 2, '--move alone is a usage error' );
done_testing;

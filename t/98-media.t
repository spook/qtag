#!/usr/bin/perl
# A video's resolution from its container's headers, via build/media_test (needs ffmpeg).
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'ffmpeg missing' unless system('which ffmpeg >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my @in  = qw(-loglevel error -y -f lavfi -i testsrc=size=320x240:rate=5 -t 1);

# Make one sample video.
sub make { my ( $name, @opt ) = @_; system( 'ffmpeg', @in, @opt, "$dir/$name" ) == 0 or die "ffmpeg $name"; }

make('a.mp4');
make('a.mov');
make('a.mkv');
make( 'a.avi', '-c:v', 'mjpeg' );
make( 'a.3gp', '-c:v', 'h263', '-s', '352x288' );
make( 'a.mpg', '-c:v', 'mpeg1video', '-r', '25' );
make('a.flv');
make('a.wmv');
system( 'ffmpeg', qw(-loglevel error -y -display_rotation 90 -i), "$dir/a.mp4", qw(-c copy), "$dir/r.mp4" ) == 0
  or die 'rotate';
my %want = ( 'a.mp4' => '320 240', 'a.mov' => '320 240', 'a.mkv' => '320 240', 'a.avi' => '320 240',
    'a.3gp' => '352 288', 'r.mp4' => '240 320',
    'a.mpg' => '320 240', 'a.flv' => '320 240', 'a.wmv' => '320 240' );
for my $f ( sort keys %want ) {
    my $got = `./build/media_test $dir/$f`;
    chomp $got;
    is( $got, $want{$f}, "$f: $want{$f}" );
}
# An older QuickTime movie: no ftyp box at the start, a pnot preview box instead.
{
    open my $in, '<:raw', "$dir/a.mov" or die;
    local $/;
    my $d = <$in>;
    close $in;
    my $fl = unpack( 'N', substr( $d, 0, 4 ) );
    substr( $d, 0, $fl ) = pack( 'N', 20 ) . 'pnot' . ( "\0" x 12 );    # the ftyp box becomes a pnot box
    open my $out, '>:raw', "$dir/old.mov" or die;
    print $out $d;
    close $out;
}
is( `./build/media_test $dir/old.mov`, "320 240\n", 'older QuickTime (pnot first): 320 240' );
isnt( system("./build/media_test t/media_test.c 2>/dev/null"), 0, 'not a video: no size' );
done_testing;

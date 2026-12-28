#!/usr/bin/perl
# qtag --reindex[=auto|all]: the index file brought up to date without a window.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $lib = "$dir/lib";
mkdir $lib;
$ENV{XDG_CONFIG_HOME} = "$dir/config";
$ENV{XDG_STATE_HOME}  = "$dir/state";
$ENV{XDG_DATA_HOME}   = "$dir/data";
$ENV{HOME}            = $dir;
system( './build/fix_test', 'make', "$lib/$_.jpg" ) == 0 or die for qw(a b c);
my $ix = "$lib/qtag-index.csv";

sub run { my $o = `./qtag @_ 2>&1`; return ( $? >> 8, $o ) }

my ( $rc, $out ) = run( '--reindex', $lib );
is( $rc, 0, 'plain --reindex succeeds' );
like( $out, qr/3 photos, 3 read, 0 unchanged/, 'first run reads everything' );
ok( -s $ix, 'the index file was written' );

( $rc, $out ) = run( '--reindex=auto', $lib );
like( $out, qr/3 photos, 0 read, 3 unchanged/, 'auto: nothing changed, nothing read' );

system( 'exiftool', '-q', '-overwrite_original', '-XMP-dc:Subject=dogs', "$lib/b.jpg" );
( $rc, $out ) = run( '--reindex', $lib );
like( $out, qr/3 photos, 1 read, 2 unchanged/, 'auto: only the changed photo is read' );
open my $f, '<', $ix or die;
my $txt = do { local $/; <$f> };
close $f;
like( $txt, qr/^b\.jpg,.*,dogs/m, 'its tag is in the file' );

( $rc, $out ) = run( '--reindex=all', $lib );
like( $out, qr/3 photos, 3 read, 0 unchanged/, 'all: everything read again' );
( $rc, $out ) = run( '--reindex=force', $lib );
like( $out, qr/3 read/, 'force is a synonym for all' );

( $rc, $out ) = run( '--reindex=bogus', $lib );
is( $rc, 2, 'a bad value is a usage error' );
( $rc, $out ) = run( '--reindex', '-r', $lib );
is( $rc, 2, 'not with --read-only' );
( $rc, $out ) = run( '--reindex', '--no-cache', $lib );
is( $rc, 2, 'not with --no-cache' );
( $rc, $out ) = run( '--reindex', '--check', $lib );
is( $rc, 2, 'not with another mode' );

# a part of the library keeps the lines of the rest
( $rc, $out ) = run( '--reindex', "$lib/a.jpg" );
open $f, '<', $ix or die;
$txt = do { local $/; <$f> };
close $f;
like( $txt, qr/^c\.jpg,/m, 'a partial run keeps the other lines' );

# the type column (up to 1.8.0 every run emptied it)
sub types {
    open my $fh, '<', $ix or die;
    chomp( my @line = grep { !/^#/ } <$fh> );
    return join " ", map { ( split /,/ )[5] // "none" } @line;
}
is( types(), 'jpg jpg jpg', 'every line says what the file is, also after a partial run' );
run( '--reindex', $lib );
is( types(), 'jpg jpg jpg', 'and still does when nothing has changed' );
$txt =~ s/^([^#,]+(?:,[^,]*){4}),jpg/$1,/mg;
open $f, '>', $ix or die;
print $f $txt;
close $f;
is( types() =~ /jpg/, '', 'with the types gone' );
( $rc, $out ) = run( '--reindex', $lib );
like( $out, qr/0 read, 3 unchanged/, 'no photo has to be read for its tags' );
is( types(), 'jpg jpg jpg', 'but the types are back' );
done_testing;

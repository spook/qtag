#!/usr/bin/perl
# qtag -r / --read-only: the options are accepted, conflicts are refused, and nothing is written.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

my $dir = tempdir(CLEANUP => 1);
mkdir "$dir/photos";
my $f = "$dir/photos/a.jpg";
system('./build/fix_test', 'make', $f) == 0 or die;
my $before = `md5sum $f`;

my $out = `./qtag -r --split-commas $dir/photos 2>&1`;
is($? >> 8, 2, '-r with --split-commas: exit 2');
like($out, qr/cannot be used with --read-only/, '... and says why');
is(`md5sum $f`, $before, 'the photo is untouched');

$out = `./qtag --read-only --split-commas $dir/photos 2>&1`;
is($? >> 8, 2, 'long form too');

$out = `./qtag -r --check --no-policy $dir/photos 2>&1`;
is($? >> 8, 0, '-r --check works');
ok(!-e "$dir/photos/qtag-index.csv", '--check writes no index file');

like(`./qtag --help`, qr/^\s+-r, --read-only\s/m, 'documented in --help');
done_testing;

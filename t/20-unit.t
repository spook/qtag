#!/usr/bin/perl
# Tag-name, vocabulary and cache-file unit tests via build/unit_test.
use strict;
use warnings;
use Test::More;

my $out = `./build/unit_test`;
is( $? >> 8, 0, 'unit_test exits 0' ) or diag $out;
unlike( $out, qr/^not ok/m, 'no failing checks' ) or diag $out;
done_testing;

#!/usr/bin/perl
# Smoke test: the binary exists and reports its version.
use strict;
use warnings;
use Test::More tests => 2;

ok( -x './qtag', 'qtag binary built (run make first)' );
like( scalar `./qtag --version`, qr/^qtag \d+\.\d+\.\d+$/m, '--version output' );

#!/usr/bin/perl
# tools/tidy-c.pl splits string literals after embedded newlines, aligned by clang-format, and is idempotent.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'clang-format missing' unless system('which clang-format >/dev/null 2>&1') == 0;
my $dir = tempdir(CLEANUP => 1);
my $f   = "$dir/s.c";
open my $fh, '>', "$dir/.clang-format" or die;
print $fh "BasedOnStyle: Google\nColumnLimit: 120\nIndentWidth: 4\n";
close $fh;
open $fh, '>', $f or die;
print $fh <<'C';
void f(void) {
    printf("qtag %s\nCopyright (c) 2026\nLicense MIT.\n", V);
    char c = '\n'; /* "not\nsplit" */
    puts("escaped \\n stays, one\n tail");
    puts("one line only\n");
}
// clang-format off
static const char *k = "keep\nas is";
// clang-format on
C
close $fh;
my $tool = './tools/tidy-c.pl';

is(system($tool, '--check', $f) >> 8, 1, '--check: would change');
is(system($tool, $f) >> 8, 0, 'tidy runs');
my $out = do {local (@ARGV, $/) = $f; <>};
my @q   = $out =~ /^( +)"(?:qtag|Copyright|License)/mg;
is(scalar @q,                     3, 'three fragments of the first string');
is(scalar(grep {$_ eq $q[0]} @q), 3, 'their opening quotes are in the same column');
like($out, qr/'\\n'; \/\* "not\\nsplit" \*\//,          'character literal and comment untouched');
like($out, qr/"escaped \\\\n stays, one\\n"\s+" tail"/, 'escaped backslash-n is not a newline');
like($out, qr/puts\("one line only\\n"\)/,              'a newline only at the end: left whole');
like($out, qr/"keep\\nas is"/,                          'clang-format off region untouched');
my $again = do {system($tool, $f); local (@ARGV, $/) = $f; <>};
is($again,                            $out, 'second run changes nothing');
is(system($tool, '--check', $f) >> 8, 0,    '--check: clean');
done_testing;

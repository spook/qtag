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
print $fh "BasedOnStyle: Google\nColumnLimit: 120\nIndentWidth: 4\nPointerAlignment: Left\n"
    . "DerivePointerAlignment: false\nAlignConsecutiveAssignments: true\nAlignConsecutiveDeclarations: true\n";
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

# multi-variable declarations and numeric alignment
my $d = "$dir/d.c";
open $fh, '>', $d or die;
print $fh <<'C';
struct App {
    GtkWidget *a, *b; /* two widgets */
    int *m_lev, m_sel;
};

static int f(int a, int b) {
    int a1 = 0, b1 = 1, c1 = 333;
    char *s = "x", *t = foo(1, 2);
    for (int i = 0, n = 3; i < n; i++) g(a, b);
    x = 1, y = 2;
    return a, b;
}
C
close $fh;
is(system($tool, $d) >> 8, 0, 'tidy: declarations');
$out = do {local (@ARGV, $/) = $d; <>};
like(
    $out,
    qr{/\* two widgets \*/\n\s+GtkWidget\* a;\n\s+GtkWidget\* b;},
    'one pointer per line, star on the type, comment above'
);
like($out, qr/int\*\s+m_lev;\n\s+int\s+m_sel;/,        'mixed pointer and plain variables');
like($out, qr/a1\s+=   0;/,                            'numbers are right aligned');
like($out, qr/b1\s+=   1;/,                            '... all of them');
like($out, qr/c1\s+= 333;/,                            '... to the widest');
like($out, qr/\bs\s+= "x";/,                           'strings stay left aligned');
like($out, qr/\bt\s+= foo\(1, 2\);/,                   'a call with commas is one initializer');
like($out, qr/for \(int i = 0, n = 3; i < n; i\+\+\)/, 'for header untouched');
like($out, qr/x = 1, y = 2;/,                          'comma expression untouched');

my $d1 = $out;
system($tool, $d);
is(do {local (@ARGV, $/) = $d; <>}, $d1, 'declarations: second run changes nothing');

# a blank line between a multi-line comment and a single-line comment after it
my $c = "$dir/c.c";
open $fh, '>', $c or die;
print $fh
    "/*\n *  -- Section --\n */\n/* First function. */\nint f(void);\n\n/*\n * Doc\n */\nint g(void);\n/* a */\n/* b */\nint h(void);\n";
close $fh;
is(system($tool, $c) >> 8, 0, 'tidy: comments');
$out = do {local (@ARGV, $/) = $c; <>};
like(
    $out,
    qr{ \*/\n\n/\* First function\. \*/\nint f},
    'blank line between the section comment and the next comment'
);
like($out, qr{ \*/\nint g},          'a multi-line comment before code is left attached');
like($out, qr{/\* a \*/\n/\* b \*/}, 'two single-line comments stay together');
my $c1 = $out;
system($tool, $c);
is(do {local (@ARGV, $/) = $c; <>}, $c1, 'comments: second run changes nothing');
done_testing;

#!/usr/bin/perl
# Tidy qtag's C sources: split string literals after each embedded newline, then run clang-format
use strict;
use warnings;
use Getopt::Long qw(GetOptions);
use Pod::Usage   qw(pod2usage);

my %opt = (format => 1);

# Split one string literal's body after every \n that is not at its end; returns the literals
# joined by a space, ready for clang-format to put one per line
sub split_one {
    my ($body) = @_;
    my @frag   = ('');
    my @tok    = $body =~ m{(\\.|[^\\])}gs;    # escape pairs and plain characters

    for my $i (0 .. $#tok) {
        $frag[-1] .= $tok[$i];
        push @frag, '' if $tok[$i] eq '\n' && $i < $#tok;
    }
    return join ' ', map {qq{"$_"}} @frag;
}

# Split the string literals in C source text; comments, character literals and regions fenced
# off with "clang-format off" / "clang-format on" are left alone. Returns the new text.
sub split_literals {
    my ($src) = @_;
    my $out   = '';
    my $off   = 0;

    pos($src) = 0;
    while (pos($src) < length $src) {
        if ($src =~ m{\G(//[^\n]*)}gc) {
            my $comment = $1;
            $off = 1 if $comment =~ m{^//\s*clang-format\s+off\b};
            $off = 0 if $comment =~ m{^//\s*clang-format\s+on\b};
            $out .= $comment;
        }
        elsif ($src =~ m{\G(/\*.*?\*/)}gcs) {
            $out .= $1;
        }
        elsif ($src =~ m{\G('(?:\\.|[^'\\\n])*')}gc) {
            $out .= $1;
        }
        elsif ($src =~ m{\G"((?:\\.|[^"\\\n])*)"}gc) {
            $out .= $off ? qq{"$1"} : split_one($1);
        }
        elsif ($src =~ m{\G([^/'"]+)}gc) {
            $out .= $1;
        }
        else {
            $src =~ m{\G(.)}gcs;
            $out .= $1;
        }
    }
    return $out;
}

# Read a whole file
# Args: path
sub slurp {
    my ($path) = @_;
    open my $fh, '<:raw', $path or die "$path: $!\n";
    local $/;
    return scalar <$fh>;
}

# Write a whole file
# Args: path, text
sub spew {
    my ($path, $text) = @_;
    open my $fh, '>:raw', $path or die "$path: $!\n";
    print {$fh} $text or die "$path: $!\n";
    close $fh         or die "$path: $!\n";
}

#
# --- Main ---
#
GetOptions(
    'check'   => \$opt{check},
    'format!' => \$opt{format},
    'h|help'  => \$opt{help},
) or pod2usage(2);
pod2usage(-verbose => 1, -exitval => 0) if $opt{help};

my @files = @ARGV ? @ARGV : (glob('src/*.c'), glob('src/*.h'), glob('t/*.c'));
my @changed;

die "no C files to tidy (name them, or run from the qtag directory)\n" unless @files;

for my $f (@files) {
    my $old = slurp($f);
    my $new = split_literals($old);
    next if $new eq $old;
    push @changed, $f;
    spew($f, $new) unless $opt{check};
}

if ($opt{check}) {
    print "would split strings in: @changed\n" if @changed;
    my $bad = $opt{format} && system('clang-format', '--dry-run', '--Werror', @files) != 0;
    exit(@changed || $bad ? 1 : 0);
}

if ($opt{format}) {
    system('clang-format', '-i', @files) == 0
        or die "clang-format failed (is it installed?)\n";
}
print scalar(@changed) ? "split strings in: @changed\n" : "no strings to split\n";

__END__

=head1 NAME

tidy-c.pl - tidy qtag's C sources

=head1 SYNOPSIS

tools/tidy-c.pl [--check] [--no-format] [FILE]...

=head1 DESCRIPTION

Splits every C string literal after each embedded C<\n> that is not at its end, so that

    printf("a %s\nb\nc\n", x);

becomes three literals that clang-format then puts on separate lines with their opening quotes
aligned. Then runs clang-format B<-i> (which uses ~/.clang-format) on the files. Comments,
character literals and regions between C<// clang-format off> and C<// clang-format on> are left
alone. Running it twice changes nothing more.

With no FILE it does src/*.c, src/*.h and t/*.c. B<make tidy> runs it.

=head1 OPTIONS

=over 4

=item B<--check>

Change nothing; list the files whose strings would be split, run clang-format as a dry run, and
exit 1 if anything would change.

=item B<--no-format>

Only split the strings; do not run clang-format.

=item B<-h>, B<--help>

Show this help.

=back

=cut

#!/usr/bin/perl
# Tidy qtag's C sources: split strings after embedded newlines, split multi-variable declarations,
# run clang-format, then right-align numeric initializers
use strict;
use warnings;
use Getopt::Long qw(GetOptions);
use Pod::Usage   qw(pod2usage);
use File::Temp   qw(tempfile);

my %opt = (format => 1);

# Words that begin a statement but never a declaration
my %NOT_DECL = map {$_ => 1} qw(
    return goto case else do if for while switch break continue default typedef sizeof throw
);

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

# Cut C source into tokens {type, text}: ws, comment, pre (a preprocessor line), str, chr, word,
# num or punct (one character). Joining the texts gives the source back exactly.
sub tokenize {
    my ($src)      = @_;
    my @tok        = ();
    my $line_start = 1;

    pos($src) = 0;
    while (pos($src) < length $src) {
        my $type;
        my $text;
        if ($src =~ m{\G(\s+)}gc) {
            ($type, $text) = ('ws', $1);
        }
        elsif ($src =~ m{\G(//[^\n]*|/\*.*?\*/)}gcs) {
            ($type, $text) = ('comment', $1);
        }
        elsif ($line_start && $src =~ m{\G(\#(?:\\\n|[^\n])*)}gc) {
            ($type, $text) = ('pre', $1);
        }
        elsif ($src =~ m{\G("(?:\\.|[^"\\\n])*")}gc) {
            ($type, $text) = ('str', $1);
        }
        elsif ($src =~ m{\G('(?:\\.|[^'\\\n])*')}gc) {
            ($type, $text) = ('chr', $1);
        }
        elsif ($src =~ m{\G([A-Za-z_]\w*)}gc) {
            ($type, $text) = ('word', $1);
        }
        elsif ($src =~ m{\G(\.?\d[\w.]*)}gc) {
            ($type, $text) = ('num', $1);
        }
        else {
            $src =~ m{\G(.)}gcs;
            ($type, $text) = ('punct', $1);
        }
        $line_start = $type eq 'ws' ? ($text =~ /\n/ ? 1 : $line_start) : 0;
        push @tok, {type => $type, text => $text};
    }
    return @tok;
}

# The tokens' text
sub texts {
    return join '', map {$_->{text}} @_;
}

# Is this a declaration with several variables, such as "char *a, *b = x;"? If so return it as
# separate declarations, one per variable, any comment after the ';' moved above them; if not
# return the chunk unchanged.
# Args: the chunk's tokens (ending with the ';'), all tokens, index of the ';' in them
# Returns: the new text, and how many tokens after the ';' were used (the comment)
sub decl_chunk {
    my ($chunk, $all, $i) = @_;
    my $plain = texts(@$chunk);
    my @c     = @$chunk;
    my @prefix;

    push @prefix, shift @c while @c && $c[0]{type} =~ /^(?:ws|comment)$/;
    return ($plain, 0) if grep {$_->{type} eq 'comment' || $_->{text} eq '{'} @c;

    # the statement must start its own line
    my $indent
        = @prefix && $prefix[-1]{type} eq 'ws' && $prefix[-1]{text} =~ /\n([ \t]*)$/ ? $1 : undef;
    return ($plain, 0) unless defined $indent;

    # split the body at commas outside any brackets
    pop @c;    # the ;
    my @part = ();
    my @cur  = ();
    my $d    = 0;
    for my $t (@c) {
        if ($t->{type} eq 'punct') {
            $d++ if $t->{text} =~ /^[(\[]$/;
            $d-- if $t->{text} =~ /^[)\]]$/;
            if ($t->{text} eq ',' && $d == 0) {
                push @part, [@cur];
                @cur = ();
                next;
            }
        }
        push @cur, $t;
    }
    push @part, [@cur];
    return ($plain, 0) if @part < 2;

    my @text = map {
        my $s = join '', map {$_->{type} eq 'ws' ? ' ' : $_->{text}} @$_;
        $s =~ s/^ +| +$//g;
        $s
    } @part;

    #<<<
    my $first = qr/^(?<type>[A-Za-z_]\w*(?:\ [A-Za-z_]\w*)*?)   # type words
        (?:\ ?(?<stars>\*+)\ ?|\ )                              # pointer stars or a space
        (?<name>[A-Za-z_]\w*)\ ?                                # the variable
        (?<arr>(?:\[[^\]]*\]\ ?)*)                              # array sizes
        (?:=\ ?(?<init>.+))?$/x;                                # initializer
    my $more  = qr/^(?<stars>\*+\ ?)?(?<name>[A-Za-z_]\w*)\ ?(?<arr>(?:\[[^\]]*\]\ ?)*)(?:=\ ?(?<init>.+))?$/;
    #>>>

    my $type = '';
    my @decl = ();
    for my $k (0 .. $#text) {
        return ($plain, 0) unless $text[$k] =~ ($k ? $more : $first);
        my %m     = %+;
        my $stars = ($m{stars} // '') =~ s/ //gr;
        my $arr   = ($m{arr}   // '') =~ s/ //gr;
        if ($k == 0) {
            $type = $m{type};
            return ($plain, 0) if $NOT_DECL{(split ' ', $type)[0]};
        }
        push @decl, "$type $stars$m{name}$arr" . (defined $m{init} ? " = $m{init}" : '') . ';';
    }

    # a comment after the ; moves above the declarations
    my $tail = '';
    my $used = 0;
    my ($w, $cm) = @{$all}[$i + 1, $i + 2];
    if ($w && $w->{type} eq 'ws' && $w->{text} !~ /\n/ && $cm && $cm->{type} eq 'comment') {
        ($tail, $used) = ($cm->{text}, 2);
    }
    elsif ($w && $w->{type} eq 'comment') {
        ($tail, $used) = ($w->{text}, 1);
    }
    return (texts(@prefix) . ($tail ne '' ? "$tail\n$indent" : '') . join("\n$indent", @decl),
        $used);
}

# Split declarations that declare several variables (int a = 0, b = 1; char *s, *t;) into one
# declaration per variable. Returns the new text.
sub split_decls {
    my ($src) = @_;
    my @tok   = tokenize($src);
    my @out   = ();
    my @chunk = ();
    my $depth = 0;
    my $init  = 0;
    my $prev  = '';               # the last token that was neither whitespace nor a comment
    my $i     = 0;

    while ($i < @tok) {
        my $t = $tok[$i];
        if ($t->{type} eq 'pre') {
            push @out, texts(@chunk), $t->{text};
            @chunk = ();
            $depth = $init = 0;
            $i++;
            next;
        }
        push @chunk, $t;
        my $x = $t->{text};
        if ($t->{type} eq 'punct') {
            if ($init) {
                $init++ if $x eq '{';
                $init-- if $x eq '}';
            }
            elsif ($x =~ /^[(\[]$/) {
                $depth++;
            }
            elsif ($x =~ /^[)\]]$/) {
                $depth-- if $depth;
            }
            elsif ($depth == 0) {
                if ($x eq ';') {
                    my ($text, $skip) = decl_chunk(\@chunk, \@tok, $i);
                    push @out, $text;
                    @chunk = ();
                    $i += $skip;
                }
                elsif ($x eq '{' && $prev eq '=') {
                    $init = 1;
                }
                elsif ($x eq '{' || $x eq '}') {
                    push @out, texts(@chunk);
                    @chunk = ();
                }
            }
        }
        $prev = $x unless $t->{type} =~ /^(?:ws|comment)$/;
        $i++;
    }
    push @out, texts(@chunk);
    return join '', @out;
}

# Parse a one-line declaration with an initializer ("  int a = 0;  /* c */"), or return nothing
# Args: the line
# Returns: indent, left-hand side, spaces before '=', value, rest of the line (comment)
sub parse_decl {
    my ($line) = @_;

    #<<<
    return unless $line =~ m{^([ ]*)((?:[A-Za-z_]\w*[ *]+)+[A-Za-z_]\w*(?:\[[^\]]*\])*)    # indent, type and name
        ([ ]+)=[ ](.*?);([ ]*(?:/\*.*?\*/|//.*)?)$}x;                                       # = value ; comment
    #>>>
    my @got = ($1, $2, $3, $4, $5);
    return if $NOT_DECL{(split ' ', $got[1])[0]};
    return @got;
}

# Right-align the numeric initializers in runs of consecutive one-line declarations whose '=' line up,
# so "int a = 0;" over "int c = 333;" becomes "int a =   0;" (strings and other values stay left aligned)
sub align_numbers {
    my ($src) = @_;
    my @line  = split /\n/, $src, -1;
    my $num   = qr/[-+]?(?:0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][-+]?\d+)?|\.\d+)[uUlLfF]*/;
    my $i     = 0;

    while ($i < @line) {
        my @run = ();    # indexes of the consecutive lines that line up
        my $col;
        while ($i + @run < @line) {
            my ($ind, $lhs, $sp) = parse_decl($line[$i + @run]) or last;
            my $eq = length($ind) + length($lhs) + length($sp);
            last if @run && ($eq != $col || $ind ne (parse_decl($line[$i]))[0]);
            $col = $eq;
            push @run, $i + @run;
        }
        my @nums = grep {(parse_decl($line[$_]))[3] =~ /^$num$/} @run;
        my $w    = 0;
        for my $n (@nums) {
            my $len = length((parse_decl($line[$n]))[3]);
            $w = $len if $len > $w;
        }
        for my $n (@nums) {
            my ($ind, $lhs, $sp, $val, $rest) = parse_decl($line[$n]);
            my $pad = $w - length $val;
            next unless $pad;
            my $gap = length($rest =~ /^( *)/ ? $1 : '');    # keep a trailing comment where it was
            $rest = (' ' x ($gap > $pad ? $gap - $pad : 1)) . $rest =~ s/^ +//r if $rest ne '';
            $line[$n] = "$ind$lhs$sp= " . (' ' x $pad) . "$val;$rest";
        }
        $i += @run ? @run : 1;
    }
    return join "\n", @line;
}

# Run clang-format over text as if it were the file at path (so ~/.clang-format and any local
# .clang-format apply)
# Args: text, path
sub clang_format {
    my ($text, $path) = @_;
    my ($fh,   $name) = tempfile(UNLINK => 1);

    print {$fh} $text or die "tempfile: $!\n";
    close $fh         or die "tempfile: $!\n";
    my $pid = open(my $from, '-|') // die "fork: $!\n";
    if (!$pid) {
        open STDIN, '<', $name or die "$name: $!\n";
        exec 'clang-format', "--assume-filename=$path" or die "clang-format: $!\n";
    }
    local $/;
    my $out = <$from>;
    close $from or die "clang-format failed on $path (is it installed?)\n";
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

# Put a blank line between a multi-line comment (one that ends with a line holding only */) and a
# single-line comment right after it, as in the section comments:
#     /*
#      *  -- Section --
#      */
#
#     /* Description of the first function. */
# Returns the new text.
sub space_comments {
    my ($src) = @_;
    my @line  = split /\n/, $src, -1;
    my @out   = ();

    for my $i (0 .. $#line) {
        push @out, $line[$i];
        push @out, ''
            if $line[$i] =~ m{^\s*\*/\s*$} && ($line[$i + 1] // '') =~ m{^\s*(?:/\*.*\*/|//.*)\s*$};
    }
    return join "\n", @out;
}

# The tidy text of a source file
# Args: path, text
sub tidy {
    my ($path, $text) = @_;

    $text = split_decls(split_literals($text));
    $text = align_numbers(clang_format($text, $path)) if $opt{format};
    return space_comments($text);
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
    my $new = tidy($f, $old);
    next if $new eq $old;
    push @changed, $f;
    spew($f, $new) unless $opt{check};
}

if ($opt{check}) {
    print "would change: @changed\n" if @changed;
    exit(@changed ? 1 : 0);
}
print scalar(@changed) ? "tidied: @changed\n" : "nothing to tidy\n";

__END__

=head1 NAME

tidy-c.pl - tidy qtag's C sources

=head1 SYNOPSIS

tools/tidy-c.pl [--check] [--no-format] [FILE]...

=head1 DESCRIPTION

The author's C/C++ layout rules that clang-format cannot do, then clang-format itself:

=over 4

=item 1.

A string literal with an embedded C<\n> is split after each C<\n> that is not at its end; clang-format
then puts the pieces one per line with their opening quotes aligned.

=item 2.

A declaration of several variables (C<int a = 0, b = 1;>, C<char *s, *t;>) becomes one declaration
per variable, each with its own pointer stars. A comment after the C<;> moves above them.

=item 3.

clang-format runs (using ~/.clang-format), which puts the pointer star on the type (C<char* s>) and
aligns the C<=> of consecutive declarations.

=item 4.

In a run of consecutive declarations whose C<=> line up, the numeric initializers are right aligned
(C<int a =   0;> over C<int c = 333;>); strings and other values stay left aligned.

=item 5.

A multi-line comment that ends with a line holding only C<*/> and is immediately followed by a
single-line comment gets a blank line between the two.

=back

Comments, character literals and regions between C<// clang-format off> and C<// clang-format on>
are left alone by rule 1. Running it twice changes nothing more. With no FILE it does src/*.c,
src/*.h and t/*.c. B<make tidy> runs it.

=head1 OPTIONS

=over 4

=item B<--check>

Change nothing; list the files that would change, and exit 1 if there are any.

=item B<--no-format>

Only rules 1 and 2: no clang-format, no alignment.

=item B<-h>, B<--help>

Show this help.

=back

=cut

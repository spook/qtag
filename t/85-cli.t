#!/usr/bin/perl
# qtag-cli: other programs read and write tags, dates and comments through it; all of an edit happens or nothing.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

my $dir = tempdir(CLEANUP => 1);
mkdir "$dir/lib";
mkdir "$dir/lib/sub";
my $f = "$dir/lib/sub/a b.jpg";
system('./build/fix_test', 'make', $f) == 0 or die;

# Give edits to qtag-cli. Args: the edits, more options. Returns what it said, and its exit status.
sub apply {
    my ($edits, @more) = @_;
    open my $fh, '>', "$dir/in" or die;
    print $fh $edits;
    close $fh;
    my $out = `./qtag-cli --root $dir/lib --apply @more < $dir/in 2>$dir/err`;
    return ($out, $? >> 8);
}

# What a photo says, as qtag-cli shows it
sub show {
    my ($name) = @_;
    open my $fh, '-|', './qtag-cli', '--root', "$dir/lib", '--show', $name or die;
    local $/;
    return scalar <$fh>;
}

my $name = 'sub/a b.jpg';
my $id   = "photo $name\n";
my ($out, $rc)
    = apply(
    "${id}add Family/Ann\nadd Places/Pond\ndate 1950-06\ncomment one\\ntwo \\\\ three\nend\n");
is($out, "changed\t$name\n", 'an edit is done');
is($rc,  0,                  '... exit 0');
my $said = show($name);
like($said, qr/^tag Family\/Ann\ntag Places\/Pond\n/m, 'the tags are there');
like($said, qr/^date 1950-06$/m,                       'the date');
like($said, qr/^comment one\\ntwo \\\\ three$/m, 'the comment, with its newline and backslash');
my $sum = `md5sum "$f"`;
($out, $rc) = apply("${id}add family/ann\nremove Not/There\ndate 1950-06\nend\n");
is($out,          "same\t$name\n", 'nothing to do: said so');
is(`md5sum "$f"`, $sum,            '... and the file is untouched');

($out, $rc) = apply("${id}add X\nend\n", '--dry-run');
like($out, qr/^changed\t.*dry-run/, '--dry-run says what it would do');
is(`md5sum "$f"`, $sum, '... and writes nothing');

# somebody else changed it
($out, $rc) = apply("${id}add X\nwas-date 1949\ndate 1951\nend\n");
like($out, qr/^conflict\t.*date/, 'a date that is not what it was thought to be: conflict');
is($rc,           1,    '... exit 1');
is(`md5sum "$f"`, $sum, '... and nothing of that edit is done');
($out, $rc) = apply("${id}was-date 1949\nwas-date 1950-06\ndate 1951\nend\n");
is($out, "changed\t$name\n", 'one of several dates it may have been');
($out, $rc) = apply("${id}was-comment other\ncomment mine\nend\n");
like($out, qr/^conflict\t.*comment/, 'the same for a comment');
($out, $rc) = apply("${id}remove places/pond\ndate \ncomment \nend\n");
is( show($name),
    "photo $name\ntag Family/Ann\nend\n",
    'a tag, the date and the comment are taken away'
);

# the tags kinfolk writes to hide a photo and to say who may see it are taken as they are, Hide alone too
my $hide = join q{}, map { "add $_\n" } qw(Hide Hide/PoorQuality View/Tagged View/Kin View/I0071);
($out, $rc) = apply("${id}${hide}end\n");
is($out, "changed\t$name\n", "Hide and View tags are written");
like(show($name), qr/^tag $_$/m, "... $_") for qw(Hide Hide/PoorQuality View/Tagged View/Kin View/I0071);
($out, $rc) = apply("${id}" . ($hide =~ s/^add/remove/gmr) . "end\n");
is($out, "changed\t$name\n", "... and taken off again");

# what makes no sense
$sum = `md5sum "$f"`;
my %bad = (
    'a tag with a comma'     => "${id}add a,b\nend\n",
    'an empty tag'           => "${id}add \nend\n",
    'no date'                => "${id}date yesterday\nend\n",
    'an unknown line'        => "${id}add X\ntitle X\nend\n",
    'a bad escape'           => "${id}comment a\\q\nend\n",
    'not UTF-8'              => "${id}add caf\xe9\nend\n",
    'cut short'              => "${id}add X\n",
    'outside of the library' => "photo ../in.jpg\nadd X\nend\n",
    'a full path'            => "photo $f\nadd X\nend\n",
    'no such photo'          => "photo sub/none.jpg\nadd X\nend\n",
    'a folder'               => "photo sub\nadd X\nend\n",
);
for my $what (sort keys %bad) {
    ($out, $rc) = apply($bad{$what});
    like($out, qr/\Aerror\t[^\n]+\n\z/, "$what: an error");
    is($rc, 1, '... exit 1');
}
is(`md5sum "$f"`, $sum, 'none of them wrote anything');
($out, $rc) = apply("add X\n");
is($rc, 2, 'a line without a photo: exit 2');

# a link out of the library
system('./build/fix_test', 'make', "$dir/out.jpg") == 0 or die;
symlink "$dir/out.jpg", "$dir/lib/link.jpg" or die;
($out, $rc) = apply("photo link.jpg\nadd X\nend\n");
like($out, qr/^error\t/, 'a link that leads out of the library is not followed');

# one bad edit does not stop the others
($out, $rc) = apply("photo none.jpg\nadd X\nend\n${id}add X\nend\n");
like($out, qr/\Aerror\tnone.jpg\t.*\nchanged\t\Q$name\E\n\z/, 'the next edit is still done');

# a file that keeps its tags beside it
open my $png, '>', "$dir/lib/p.png" or die;
print $png "\x89PNG\r\n\x1a\nnot much of a picture";
close $png;
my $before = `md5sum $dir/lib/p.png`;
($out, $rc) = apply("photo p.png\nadd Places/Pond\nend\n");
is($out,                    "changed\tp.png\n", 'a PNG is tagged');
is(`md5sum $dir/lib/p.png`, $before,            '... beside it, not in it');
ok(-s "$dir/lib/p.png.xmp", '... in its sidecar');

like(`./qtag --version`, qr/^qtag (\S+)/, 'qtag has a version');
my ($ver) = `./qtag --version` =~ /^qtag (\S+)/;
is(`./qtag-cli --version`, "qtag-cli $ver\n", 'and qtag-cli has the same');
unlike(`ldd ./qtag-cli`, qr/gtk|gdk|gst|X11/, 'it needs no window system');
done_testing;

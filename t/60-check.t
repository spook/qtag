#!/usr/bin/perl
# qtag --check: problems reported, nothing changed, exit status.
use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

plan skip_all => 'exiftool missing' unless system('which exiftool >/dev/null 2>&1') == 0;
my $dir = tempdir( CLEANUP => 1 );
my $cfg = "$dir/policy.cfg";
open my $fh, '>', $cfg or die;
print $fh "[groups]\nPeople =\nAnimals =\n[synonyms]\nCritters = Animals\n"
  . "[rewrite]\nEvents/Christmas = Events/Holidays/Christmas/YYYY\n";
close $fh;
mkdir "$dir/photos";
sub photo {
    my ( $name, @tags ) = @_;
    my $f = "$dir/photos/$name";
    system( './build/fix_test', 'make', $f ) == 0 or die;
    system( 'exiftool', '-q', '-overwrite_original', ( map { "-XMP-dc:Subject+=$_" } @tags ), '-XMP-photoshop:DateCreated=2020-12-25', $f );
    return $f;
}
photo( 'a.jpg', 'People', 'Critters/Dogs', 'Events/Christmas', 'Barn' );
photo( 'b.jpg', 'Dogs, Cats', 'barn', 'Big  Red', 'People/Jane Doe' );
photo( 'c.jpg', 'barn' );
my $before = `md5sum $dir/photos/*.jpg`;

my $out = `./qtag --check --config $cfg $dir/photos`;
my $rc  = $? >> 8;
is( $rc, 1, 'problems: exit 1' );
like( $out, qr/^a\.jpg: "People": a group on its own/m,                  'bare group' );
like( $out, qr/^a\.jpg: "Critters\/Dogs": the policy writes "Animals\/Dogs"/m, 'synonym' );
like( $out, qr/^a\.jpg: "Events\/Christmas": the policy writes "Events\/Holidays\/Christmas\/2020"/m,
    'rewrite with the photo year' );
like( $out, qr/^b\.jpg: "Dogs, Cats": several tags in one/m, 'comma tag' );
like( $out, qr/^b\.jpg: "Big  Red": untidy; would be "Big Red"/m, 'untidy tag' );
unlike( $out, qr/People\/Jane Doe/, 'a proper tag is fine' );
like( $out, qr/^spelled 2 ways: "barn" \(2\), "Barn" \(1\)/m, 'case variants across photos' );
like( $out, qr/^checked 3 photos: \d+ problems in 2 photos$/m, 'summary' );
is( `md5sum $dir/photos/*.jpg`, $before, 'nothing changed' );

unlink "$dir/photos/a.jpg", "$dir/photos/b.jpg";
$out = `./qtag --check --config $cfg $dir/photos`;
is( $? >> 8, 0, 'clean: exit 0' );
like( $out, qr/^checked 1 photos: 0 problems in 0 photos$/m, 'clean summary' );
$out = `./qtag --check --no-policy $dir/photos`;
like( $out, qr/tagging policy not checked/, '--no-policy noted' );
done_testing;

use strict;
use warnings;
use utf8;

use Test::More;
use Prima::sys::Test;
use Prima::noX11;
use Prima qw(Config);

my $noX11 = defined Prima::XOpenDisplay();

if ( $^O !~ /win32/i && 0 == grep { $_ eq 'freetype' } @{ $Prima::Config::Config{ldlibs} } ) {
	plan skip_all => 'not compiled with freetype';
}

my $i = Prima::Image->new( size => [50,50], type => im::BW );

my $x = scalar @{ $i->fonts // [] };
plan skip_all => "no image text services" unless $x;

is( $i-> get_paint_state, ps::Disabled, 'get_paint_state == ps::Disabled');
$i->get_font;
is( $i-> get_paint_state, ps::Disabled, 'get_paint_state == ps::Disabled');

unless ( $noX11 ) {
	ok( $i->begin_paint_info, 'begin paint info');
	is( $i-> get_paint_state, ps::Information, 'get_paint_state == ps::Information');
	$i->end_paint_info;
	is( $i-> get_paint_state, ps::Disabled, 'end_font_query == ps::Disabled');
}

cmp_ok( $x, '>=', 1, "$x direct access fonts are reported");

$x = $i->font_mapper->count;
cmp_ok($x, '>=', 1, "$x fonts for shaping are reported");

$x = scalar @{ $i->font_encodings // [] };
cmp_ok($x, '>=', 1, "$x font encodings reported");

$i->clear;
is( $i->clone(type => im::Byte)->sum, $i->width * $i->height * 255, 'white background');
$i->text_out( '123', 10, 10);
my $textsum = $i->clone(type => im::Byte)->sum;
SKIP: {

if ($textsum == $i->width * $i->height * 255) {
	my $msg = "skipped text rendering for " . $i->font->_debug(1);
	diag($msg);
	skip $msg, 1;
}

isnt( $textsum, $i->width * $i->height * 255, 'black text');

if (my $s = $i->text_shape("f\x{444}\x{555}")) {
	is( scalar @{$s->glyphs}, 3, "text shape");
	$i->clear;
	$i->text_out( $s, 10, 10);
	isnt( $i->clone(type => im::Byte)->sum, $i->width * $i->height * 255, 'shaped text');
}

for my $str (qw(im::bpp4 im::Byte im::RGB im::Short)) {
	my $type = eval $str;
	$i = Prima::Image->new( size => [50,50], type => $type);
	$i->clear;
	$i->text_out('123', 10, 10);
	cmp_ok( $i->clone(type => im::Byte)-> sum / $i->width / $i->height, '<', 255, "mono text on $str");
}

$i = Prima::Image->new( size => [50,50], type => im::Byte);
$i->clear;
$i->antialias(1);
$i->text_out('123', 10, 10);
cmp_ok( $i->sum / $i->width / $i->height, '<', 255, "blended black text on graybyte image");

$i = Prima::Image->new( size => [50,50], type => im::RGB);
$i->clear;
$i->antialias(1);
$i->color(cl::Black);
$i->text_out('123', 10, 10);
my $black = $i->clone(type => im::Byte)->sum / $i->width / $i->height;
cmp_ok( $black, '<', 255, "blended black text on RGB image");
$i->clear;
$i->color(0x808080);
$i->text_out('123', 10, 10);
my $gray = $i->clone(type => im::Byte)->sum / $i->width / $i->height;
cmp_ok($gray, '>', $black, 'blended gray text on RGB image is brighter than black');
cmp_ok($gray, '<', 255, 'blended gray text on RGB image is darker than white');
$i->clear;
$i->color(cl::Black);
$i->alpha(0x80);
$i->text_out('123', 10, 10);
my $alpha = $i->clone(type => im::Byte)->sum / $i->width / $i->height;
cmp_ok(abs($alpha-$gray), '<', 0.5, "gray(a=1) and black(a=0.5) are basically the same");

}

# a family that has no bold or italic face can still be asked for these styles;
# when the style is reported as granted, the glyphs must be different from the regular ones
sub glyphs
{
	my ( $name, $style ) = @_;
	my $i = Prima::Image->new( size => [200,50], type => im::Byte);
	$i->clear;
	$i->font({ name => $name, height => 30, style => $style });
	$i->text_out('Hag', 10, 10);
	my $bits = '' . $i->data;
	return $i->font, $bits, $i->get_text_width('Hag');
}

{
	my $i = Prima::Image->new( size => [1,1], type => im::Byte);
	my @families = grep { $_->{vector} > fv::Bitmap } @{ $i->fonts };
	for ( [ fs::Bold, 'bold' ], [ fs::Italic, 'italic' ] ) {
		my ( $style, $title ) = @$_;
		my $found;
		for my $name ( map { $_->{name} } @families ) {
			next if grep { $_->{style} & $style } @{ $i->fonts($name) };
			my ( $f1, $regular, $w1 ) = glyphs( $name, fs::Normal );
			next if $f1->name ne $name || $regular !~ /[^\xff]/;
			my ( $f2, $styled,  $w2 ) = glyphs( $name, $style );
			next if $f2->name ne $name || !( $f2->style & $style );
			$found = 1;
			ok( $styled ne $regular, "$name: synthesized $title glyphs are different");
			cmp_ok( $w2, '>=', $w1, "$name: synthesized $title text is not narrower");
			my ( undef, $again, $w3 ) = glyphs( $name, fs::Normal );
			ok( $again eq $regular, "$name: regular glyphs are not affected");
			is( $w3, $w1, "$name: regular text width is not affected");

			$i->font({ name => $name, height => 30, style => $style });
			my $passive = grep {
				my $f = $i->font_mapper->get($_);
				$f && ($f->{name} // '') eq $name && ($f->{style} // 0) == $i->font->style
			} 0 .. $i->font_mapper->count - 1;
			ok( $passive, "$name: synthesized $title style is registered for text shaping")
				if $^O !~ /win32/i; # done by fontconfig only
			last;
		}
		SKIP: {
			skip "no fonts with synthesized $title style", 1 unless $found;
			pass("synthesized $title style is tested");
		}
	}
}

done_testing;

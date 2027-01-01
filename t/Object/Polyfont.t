use strict;
use warnings;
use Test::More;
use Prima::sys::Test qw(noX11);
       
my $w = Prima::Image-> create( type => dbt::Pixmap, width => 132, height => 32);

SKIP: {
	$w->font->vector(1);
	my $z = $w->text_shape(123, skip_if_simple => 1);
	skip("no vector fonts", 2) unless $z;
	$z = $w->text_shape("A\x{924}\x{627}\x{5d0}\x{c27}", polyfont => 1);
	skip("cannot polyfont", 2) unless $z->fonts;

	ok( 1, "got polyfont");
	my %f = map { $_ => 1 } @{$z->fonts};
	delete $f{0};
	skip("no such font", 1) unless keys %f;
}

# fontconfig can synthesize a bold font that is not listed
SKIP: {
	skip("not fontconfig", 1) unless Prima::Application->get_system_info->{apc} == apc::Unix;

	my $mapper = Prima::Application->font_mapper;
	my %listed;
	for ( my $i = 1; $i < $mapper->count; $i++) {
		my $f = $mapper->get($i);
		$listed{ $f->{name} }->{ $f->{style} } = 1;
	}

	my $is_same_font = sub {
		my ( $name, $style ) = @_;
		$w->font({ name => $name, size => 12, style => $style });
		return undef if $w->font->name ne $name || $w->font->style != $style;
		my $z = $w->text_shape("A", polyfont => 1) or return undef;
		return !grep { $_ } @{ $z->fonts // [] };
	};

	my ( $name ) = grep {
		$listed{$_}->{fs::Normal()} && !$listed{$_}->{fs::Bold()} && $is_same_font->($_, fs::Normal)
	} sort keys %listed;
	skip("no fonts without bold", 1) unless defined $name;
	my $ok = $is_same_font->($name, fs::Bold);
	skip("no synthetic bold", 1) unless defined $ok;
	ok( $ok, "synthetic bold of '$name' is not replaced by another font");
}

done_testing;

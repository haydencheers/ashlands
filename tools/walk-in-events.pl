#!/usr/bin/perl
# Lists the events that fire when the player walks up to something or enters a place, and which of them no test waits for.
#   perl tools/walk-in-events.pl            journal steps under such a condition, and those that only share a script with one
#   perl tools/walk-in-events.pl all        every such journal step, with whether a test waits for it
#   perl tools/walk-in-events.pl other      scripts that greet, attack, place or show something when one comes near, without a journal step
# Run it from the root of the repository. The data's folder: ASH_DATA, or the place below. Nothing is written.
#
# How it judges: a step is a walk-in event when an "if" around it asks for the distance to the player, for the player's cell or for a
# change of cell. "same script" means that the script asks for these somewhere else, so most likely it is something else (a death, a hit).
# "a test waits for it" means that some case compares that journal with just that number (== or >=); not that the case walks there. Where a greeting
# moves the journal on at once, a case can only see the next number, and waits with >=. Read the script first.
use strict;
use warnings;

my $Mode = $ARGV[0] // '';
my $Data = $ENV{ASH_DATA} // 'D:/SteamLibrary/steamapps/common/Morrowind/Data Files';
my $Near = qr/getdistance[\s,"]+player|player"?\s*->\s*getdistance/i;
my $Enter = qr/cellchanged|getpccell/i;

# The scripts, the last file's version of each, without comments.
my %Script;
for my $Master (qw(Morrowind Tribunal Bloodmoon)) {
	open(my $F, "<:raw", "$Data/$Master.esm") or die "$Data/$Master.esm: $!\n";
	while (read($F, my $Head, 16) == 16) {
		my ($Type, $Size) = unpack 'a4V', $Head;
		read($F, my $Record, $Size);
		next unless $Type eq 'SCPT';
		my ($At, $Id, $Text) = (0, '', '');
		while ($At < $Size) {
			my ($Part, $Length) = unpack 'a4V', substr($Record, $At, 8);
			my $Value = substr $Record, $At + 8, $Length;
			$At += 8 + $Length;
			$Id = lc unpack('Z32', $Value) if $Part eq 'SCHD';
			$Text = $Value if $Part eq 'SCTX';
		}
		$Text =~ s/;[^\r\n]*//g;
		$Script{$Id} = $Text;
	}
}

# What the cases wait for or expect.
my %Tested;
my $Cases = '';
for my $File (glob 'tests/cases/*.txt') { open(my $F, "<", $File) or next; local $/; $Cases .= lc <$F>; }
$Tested{$1}{$2} = 1 while $Cases =~ /journal\s+"?([a-z0-9_']+)"?\s*[=>]=\s*(\d+)/g;

my %Kinds;    # quest -> index -> script -> near, enter, near and enter, same script
my %Other;    # script -> what it does when one comes near
for my $Id (sort keys %Script) {
	my $Text = $Script{$Id};
	next unless $Text =~ $Near || $Text =~ $Enter;
	my @Around;    # the conditions of the "if"s one is in
	for my $Line (split /[\r\n]+/, $Text) {
		if ($Line =~ /^\s*if\b(.*)/i) { push @Around, $1; next; }
		if ($Line =~ /^\s*elseif\b(.*)/i) { $Around[-1] = $1 if @Around; next; }
		if ($Line =~ /^\s*else\b/i) { $Around[-1] = '' if @Around; next; }
		if ($Line =~ /^\s*endif\b/i) { pop @Around; next; }
		next if $Line =~ /^\s*set\s/i;    # "set journal to 1": a variable of that name
		my $All = join "\n", @Around;
		my $Kind = join ' and ', ($All =~ $Near ? 'near' : ()), ($All =~ $Enter ? 'enter' : ());
		if ($Line =~ /(?<![a-z])journal[\s,]+"?([a-z0-9_']+)"?[\s,]+(\d+)/i) { $Kinds{lc $1}{$2}{$Id} = $Kind || 'same script'; }
		elsif ($Kind =~ /near/ && $Line =~ /\b(forcegreeting|startcombat|placeatpc|enable|disable|messagebox|say|unlock|playgroup|cast|sethealth|hurtstandingactor|activate)\b/i) { $Other{$Id}{lc $1} = 1; }
	}
}

if ($Mode eq 'other') {
	my %Moves = map { $_ => 1 } map { map { keys %$_ } values %$_ } values %Kinds;
	print "$_: ", join(', ', sort keys %{$Other{$_}}), "\n" for grep { !$Moves{$_} } sort keys %Other;
	exit;
}

my ($Events, $Waited, @Open, @Loose) = (0, 0);
for my $Quest (sort keys %Kinds) {
	for my $Index (sort { $a <=> $b } keys %{$Kinds{$Quest}}) {
		my $By = $Kinds{$Quest}{$Index};
		my @Real = grep { $By->{$_} ne 'same script' } sort keys %$By;
		my $Has = $Tested{$Quest}{$Index};
		my $Row = "  $Quest $Index: " . join(', ', map { "$_ ($By->{$_})" } @Real ? @Real : sort keys %$By);
		if (@Real) { $Events++; $Waited++ if $Has; }
		if ($Mode eq 'all') { print $Row, $Has ? '  tested' : '', "\n" if @Real; next; }
		next if $Has;
		push @{@Real ? \@Open : \@Loose}, $Row;
	}
}
print "journal steps on walking up or in: $Events; a test waits for $Waited of them\n";
print "no test waits for:\n", map({ "$_\n" } @Open), "no test waits for, but the step itself hangs on something else in the script:\n", map({ "$_\n" } @Loose) if $Mode ne 'all';

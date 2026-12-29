#!/usr/bin/perl
# Lists the journal entries that a line of dialogue or a script sets and that no test case waits for or expects.
#   perl tools/untested-journal.pl            the entries, a quest to a line, and the sums
#   perl tools/untested-journal.pl why [re]   the same, one entry to a line, with who sets it (only quests that match re)
#   perl tools/untested-journal.pl show <re>  every setter of these quests: speaker, topic, conditions, result; tested or not
#   perl tools/untested-journal.pl never      entries that stand in the data and that nothing sets
# Run it from the root of the repository. The data's folder: ASH_DATA, or the place below. Nothing is written.
#
# How it judges: "tested" means that some case compares that journal with just that number (== or >=). An entry that a case only passes on
# the way, or begins from ("run Journal"), is listed. Left out: an entry that every line which sets it overtakes at once with a later one of the
# same quest (nobody can see it alone). A script counts only if something in the data carries or starts it; a line of dialogue counts even
# if its conditions can never all be met, so read them ("show") before writing a case.
use strict;
use warnings;

my $Mode = $ARGV[0] // '';
my $Want = $ARGV[1] // '.';
my $Data = $ENV{ASH_DATA} // 'D:/SteamLibrary/steamapps/common/Morrowind/Data Files';
my %Rank = (0 => '=', 1 => '!=', 2 => '>', 3 => '>=', 4 => '<', 5 => '<=');
my %Kind = (1 => 'fn', 2 => 'global', 3 => 'local', 4 => 'journal', 5 => 'item', 6 => 'dead', 7 => 'not id', 8 => 'not faction', 9 => 'not class', A => 'not race', B => 'not cell', C => 'not local');

my (%Script, %Info, %Entry, %Named, %Carried, %Type);
for my $Master (qw(Morrowind Tribunal Bloodmoon)) {
	open(my $F, "<:raw", "$Data/$Master.esm") or die "$Data/$Master.esm: $!\n";
	my ($Topic, $Sort) = ('', -1);
	while (read($F, my $Head, 16) == 16) {
		my ($Tag, $Size) = unpack 'a4V', $Head;
		read($F, my $Record, $Size);
		next if $Tag eq 'LAND' || $Tag eq 'PGRD';
		my ($At, @Parts) = (0);
		while ($At + 8 <= $Size) {
			my ($Part, $Length) = unpack 'a4V', substr($Record, $At, 8);
			push @Parts, [$Part, substr($Record, $At + 8, $Length)];
			$At += 8 + $Length;
		}
		if ($Tag eq 'SCPT') {
			my ($Id, $Text) = ('', '');
			for (@Parts) { $Id = lc unpack('Z32', $_->[1]) if $_->[0] eq 'SCHD'; $Text = $_->[1] if $_->[0] eq 'SCTX'; }
			$Text =~ s/;[^\r\n]*//g;
			$Script{$Id} = $Text;
		} elsif ($Tag eq 'DIAL') {
			for (@Parts) { $Topic = unpack('Z*', $_->[1]) if $_->[0] eq 'NAME'; $Sort = ord $_->[1] if $_->[0] eq 'DATA'; }
		} elsif ($Tag eq 'INFO') {
			my %I = (topic => $Topic, sort => $Sort, if => [], result => '', text => '', gone => 0);
			for (@Parts) {
				my ($Part, $V) = @$_;
				(my $S = $V) =~ s/\0.*//s;
				if ($Part eq 'INAM') { $I{id} = $S }
				elsif ($Part eq 'DATA') { my (undef, $D, $R, $G, $P) = unpack 'VVccc', $V; $I{index} = $D; push @{$I{if}}, "disposition >= $D" if $D && $Sort != 4; push @{$I{if}}, "rank >= $R" if $R >= 0; push @{$I{if}}, "player rank >= $P" if $P >= 0; push @{$I{if}}, $G ? 'female' : 'male' if $G >= 0; }
				elsif ($Part eq 'ONAM') { $I{who} = lc $S }
				elsif ($Part =~ /^([RCFAD])NAM$/ && length $S) { push @{$I{if}}, {R => 'race', C => 'class', F => 'faction', A => 'cell', D => 'player in'}->{$1} . " $S" }
				elsif ($Part eq 'SCVR') { my ($K, $Fn, $Op, $Name) = $S =~ /^.(.)(..)(.)(.*)$/s; push @{$I{if}}, ($Kind{$K} // $K) . ' ' . ($K eq '1' ? $Fn + 0 : $Name) . ' ' . ($Rank{$Op} // $Op); }
				elsif ($Part eq 'INTV' && @{$I{if}}) { $I{if}[-1] .= ' ' . unpack 'l', $V }
				elsif ($Part eq 'FLTV' && @{$I{if}}) { $I{if}[-1] .= ' ' . unpack 'f', $V }
				elsif ($Part eq 'NAME') { $I{text} = $S }
				elsif ($Part eq 'BNAM') { $I{result} = $S }
				elsif ($Part eq 'DELE') { $I{gone} = 1 }
			}
			$I{result} =~ s/;[^\r\n]*//g;
			if ($Sort == 4) { $Entry{lc $Topic}{$I{index}} = $I{text} if !grep { $_->[0] eq 'QSTN' } @Parts; next; }
			$Info{lc($Topic) . '|' . $I{id}} = \%I;
		} else {
			for (@Parts) { $Carried{lc unpack 'Z*', $_->[1]} = 1 if $_->[0] eq 'SCRI'; }
			my $Name = '';
			for (@Parts) { $Name = lc unpack 'Z*', $_->[1] if $_->[0] eq 'NAME' && !$Name; }
			$Carried{$Name} = 1 if $Tag eq 'SSCR';
			for (@Parts) { $Carried{lc unpack 'Z*', $_->[1]} = 1 if $Tag eq 'SSCR'; }
		}
	}
}
while (my ($Key, $I) = each %Info) { delete $Info{$Key} if $I->{gone}; }
my $Starts = join "\n", values %Script, map { $_->{result} } values %Info;
$Carried{lc $1} = 1 while $Starts =~ /startscript[\s,]+"?([a-z0-9_']+)/gi;
$Carried{$_} = 1 for qw(main startup);

my $Cases = '';
for my $File (glob 'tests/cases/*.txt') { open(my $F, "<", $File) or next; local $/; $Cases .= lc <$F>; }
my %Tested;
$Tested{$1}{$2} = 1 while $Cases =~ /^\s*(?:expect|wait|until|hold)\s+journal\s+"?([a-z0-9_']+)"?\s*[=>]=\s*(\d+)/gm;

# quest -> index -> who sets it
my (%Set, %Alone);    # %Alone: at least one setter leaves the journal there
my $Step = qr/(?<![a-z_>])(?:player\s*->\s*)?journal[\s,]+"?([a-z0-9_']+)"?[\s,]+(\d+)/i;
for my $I (values %Info) {
	my $By = sprintf '%s: "%s" [%s]', $I->{who} // 'anyone', $I->{topic}, join('; ', @{$I->{if}});
	my ($R, @Steps) = $I->{result};
	push @Steps, [lc $1, $2 + 0] while $R =~ /$Step/g;
	for my $At (0 .. $#Steps) {
		my ($Quest, $Index) = @{$Steps[$At]};
		push @{$Set{$Quest}{$Index}}, [$By, $R, $I->{text}];
		$Alone{$Quest}{$Index} = 1 if !grep { $_->[0] eq $Quest && $_->[1] > $Index } @Steps[$At + 1 .. $#Steps];
	}
}
my %Idle;
for my $Id (sort keys %Script) {
	while ($Script{$Id} =~ /^(?!\s*set\s).*?$Step/gim) {
		my ($Quest, $Index) = (lc $1, $2 + 0);
		if ($Carried{$Id}) { push @{$Set{$Quest}{$Index}}, ["script $Id", '', '']; $Alone{$Quest}{$Index} = 1; } else { $Idle{$Quest}{$Index} = $Id; }
	}
}

if ($Mode eq 'show') {
	for my $Quest (sort grep { /$Want/i } keys %Set) {
		for my $Index (sort { $a <=> $b } keys %{$Set{$Quest}}) {
			print "\n== $Quest $Index", ($Tested{$Quest}{$Index} ? ' (tested)' : ' (NO TEST)'), ' ', $Entry{$Quest}{$Index} // '(no such entry)', "\n";
			for (@{$Set{$Quest}{$Index}}) { (my $R = $_->[1]) =~ s/\s*[\r\n]+\s*/ | /g; print "  $_->[0]\n", length $_->[2] ? "     says: $_->[2]\n     does: $R\n" : ''; }
		}
	}
	exit;
}
if ($Mode eq 'never') {
	for my $Quest (sort keys %Entry) {
		my @None = grep { !$Set{$Quest}{$_} } sort { $a <=> $b } keys %{$Entry{$Quest}};
		print "$Quest: ", join(' ', map { $_ . ($Idle{$Quest}{$_} ? " (only $Idle{$Quest}{$_}, which nothing runs)" : '') } @None), "\n" if @None;
	}
	exit;
}
my ($All, $Has, $Overtaken, @Rows) = (0, 0, 0);
for my $Quest (sort keys %Set) {
	my @Open;
	for my $Index (sort { $a <=> $b } keys %{$Set{$Quest}}) {
		next if !$Entry{$Quest}{$Index};    # sets a number with no words: nothing the player sees
		if (!$Alone{$Quest}{$Index}) { $Overtaken++; next; }
		$All++;
		if ($Tested{$Quest}{$Index}) { $Has++; next; }
		push @Open, $Index;
	}
	next if !@Open || $Quest !~ /$Want/i;
	if ($Mode eq 'why') { for my $Index (@Open) { my %Seen; print "$Quest $Index: ", join(' / ', grep { !$Seen{$_}++ } map { $_->[0] } @{$Set{$Quest}{$Index}}), "\n"; } }
	else { push @Rows, "  $Quest: @Open\n"; }
}
print @Rows, "journal entries that something sets: $All; a case waits for $Has, none for ", $All - $Has, "\novertaken at once by the next, so not counted: $Overtaken\n";

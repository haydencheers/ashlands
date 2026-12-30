# Which scripts of the masters count days (Day, Month, Year, DaysPassed), and which of them no test comes near: neither the thing that carries the
# script, nor a journal it sets or asks, nor the script by name stands in tests/cases.
#   perl tools/dated-scripts.pl <Data Files>
use strict; my $dir = shift // 'D:/SteamLibrary/steamapps/common/Morrowind/Data Files'; my (%src, %who, %starts);
for my $f ('Morrowind', 'Tribunal', 'Bloodmoon') {
    open my $h, '<:raw', "$dir/$f.esm" or die "$f: $!"; local $/; my $t = <$h>; my $p = 0;
    while ($p + 16 <= length $t) {
        my ($type, $len) = unpack 'a4V', substr $t, $p, 8; my $d = substr $t, $p + 16, $len; $p += 16 + $len; my ($q, $name, $script, $text) = (0, '', '', '');
        next if $type =~ /CELL|LAND|PGRD/;
        while ($q + 8 <= length $d) { my ($s, $l) = unpack 'a4V', substr $d, $q, 8; my $v = substr $d, $q + 8, $l; $q += 8 + $l;
            $name = lc unpack 'Z*', $v if $s =~ /^NAME|INAM$/ && !$name; $name = lc unpack 'Z*', $v if $s eq 'SCHD'; $script = lc unpack 'Z*', $v if $s eq 'SCRI'; $text = $v if $s eq 'SCTX'; $text = $v if $s eq 'BNAM' && $type eq 'INFO' }
        if ($type eq 'SCPT') { $text =~ s/;[^\r\n]*//g; $src{$name} = $text } elsif ($script) { $who{$script}{$name} = 1 }
        while ($type eq 'INFO' && $text =~ /startscript[\s,"]+([\w-]+)/ig) { $starts{lc $1} = 1 }
    }
}
my $tests = ''; for my $f (glob 'tests/cases/*.txt tests/scenarios/*.txt') { open my $h, '<', $f; local $/; $tests .= lc <$h> }
my ($all, $near) = (0, 0);
for my $s (sort keys %src) {
    next unless $src{$s} =~ /(?<![\w"])(dayspassed|day|month|year)(?!\w)/i && $src{$s} !~ /\b(short|float|long)\s+(day|month|year)\b/i; ++$all;
    my %j = map { lc $_ => 1 } $src{$s} =~ /(?:journal|getjournalindex)[\s,"]+([\w-]+)/ig;
    my @hit = grep { index($tests, $_) >= 0 } $s, keys %j, keys %{$who{$s} // {}};
    if (@hit) { ++$near; next }
    printf "%-24s on: %s  journals: %s%s\n", $s, join(', ', sort keys %{$who{$s} // {}}) || '-', join(', ', sort keys %j) || '-', $starts{$s} ? '  (started by talk)' : '';
}
print "$all scripts count days; tests come near $near of them\n";

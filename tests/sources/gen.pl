# gen.pl < x.src > ../cases/x.txt. T <id>: talk; A <topic>: hear of it and ask; B: goodbye; J <quest> <n>: expect that entry; D <id>: they like you;
# V <cell> | <id>: go there and talk to them; Y <x> <y> <z> | <id>: the same outdoors, where the data puts them (both: "| like" at the end, and they like you);
# R <line>: run a script line; K <id>: end them; S <id>: end every one of them here; I <item> [n]: into the bag; F <id> <cm>: stand before them;
# REST <n>: n days pass; MIDNIGHT <n>: the same without sleep, for the wilds, where a sleeper may be woken; DRESS: a shirt and trousers on, or people say "Cover yourself!"; GUILD <name>|<rank>;
# X quest | giver | their cell | topic | first entry | whom to kill | where | last entry
my $talking=0; # a conversation is open: V, K, S, REST and go end it first
sub bye { my $b=$talking?"do Ash.Goodbye\n":""; $talking=0; return $b }
sub talk { my $w=shift; $talking=1; return "do Ash.Talk $w\nwait speaker == \L$w\E within 5\n" }
while(<STDIN>){ s/\r?\n//;
 if(/^X (.+)/){ my($q,$g,$gc,$t,$a,$w,$wc,$z)=map{s/^\s+|\s+$//gr}split /\|/,$1; my $l=lc $g; my $lt=lc $t;
  print "# $q\ngo $gc\ndo Ash.Talk $g\nwait speaker == $l within 5\nrun AddTopic \"$t\"\nask $lt\nexpect journal $q == $a\ndo Ash.Goodbye\ngo $wc\nrun Player->SetHealth 9000\nrun \@$w: SetHealth 0\nwait dead $w == 1 within 5\ngo $gc\ndo Ash.Talk $g\nwait speaker == $l within 5\nask $lt\nexpect journal $q == $z\ndo Ash.Goodbye\n"; next }
# W quest | topic | whom | where: a writ from Eno Hlaalu, done and reported
 if(/^W (.+)/){ my($q,$t,$w,$wc)=map{s/^\s+|\s+$//gr}split /\|/,$1; my $lt=lc $t; my $e="Vivec, Arena Hidden Area";
  print "# $q\ngo $e\ndo Ash.Talk eno hlaalu\nwait speaker == eno hlaalu within 5\nrun AddTopic \"$t\"\nask $lt\nexpect journal $q == 10\ndo Ash.Goodbye\ngo $wc\nrun Player->SetHealth 9000\nrun \@$w: SetHealth 0\nwait journal $q >= 80 within 5\ngo $e\ndo Ash.Talk eno hlaalu\nwait speaker == eno hlaalu within 5\nask $lt\nexpect journal $q >= 100\ndo Ash.Goodbye\n"; next }
 if(/^O (\S+) (\S+) (\S+)/){printf "do Ash.Goto %.0f %.0f %.0f\npause 2\n",$1*1.32,-$2*1.32,$3*1.32+130}
 elsif(/^T (.+)/){print bye().talk($1)}
 elsif(/^V (.+)/){my($c,$w,$l)=map{s/^\s+|\s+$//gr}split /\|/,$1; print bye()."go $c\n".talk($w).($l?"run \@$w: SetDisposition 100\n":"")}
 elsif(/^Y (\S+) (\S+) (\S+) \| *([^|]+?) *(\| *like)?$/){print bye()."go outdoors by $1 ".($2+100)." $3\nrun Player->SetHealth 9000\ndo Ash.Face $4 120\n".talk($4).($5?"run \@$4: SetDisposition 100\n":"")}
 elsif(/^S (.+)/){print bye()."do Ash.Slay $1\npause 1\n"}
 elsif(/^I (.+?)( \d+)?$/){print "run Player->AddItem \"$1\" ".($2?$2+0:1)."\n"}
 elsif(/^F (.+) (\d+)$/){print bye()."do Ash.Face $1 $2\n"}
 elsif(/^DRESS/){print "run Player->AddItem \"$_\" 1\ndo Ash.UseItem $_\n" for qw(common_shirt_01 common_pants_01)}
 elsif(/^REST (\d+)/){print bye(); print "let h = hours\ndo Ash.Service rest\ndo Ash.Count 24\nwait hours >= \$h + 24 within 10\npause 1\n" for 1..$1}
 elsif(/^MIDNIGHT (\d+)/){print bye(); print "let d = day\ndo Ash.Time 23.99\nwait day != \$d within 10\npause 0.5\n" for 1..$1}
 elsif(/^A (.+)/){print "run AddTopic \"$1\"\nask \L$1\E\n"}
 elsif(/^D (.+)/){print "run \@$1: SetDisposition 100\n"}
 elsif(/^B$/){print "do Ash.Goodbye\n"; $talking=0}
 elsif(/^J (\S+) (\S+)/){print "expect journal $1 == $2\n"}
 elsif(/^R (.+)/){print "run $1\n"}
 elsif(/^K (.+)/){print bye()."run Player->SetHealth 9000\nrun \@$1: SetHealth 0\nwait dead $1 == 1 within 5\n"}
 elsif(/^GUILD (.+)\|(\d+)/){ print "run PCJoinFaction \"$1\"\n"; print "run PCRaiseRank \"$1\"\n" for 1..$2 }
 else{$talking=0 if /^case:/; $talking=1 if /^wait speaker == (?!nobody)/; print bye() if /^go /; print "$_\n"} }

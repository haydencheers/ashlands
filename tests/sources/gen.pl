# gen.pl < x.src > ../cases/x.txt. T <id>: talk; A <topic>: hear of it and ask; B: goodbye; J <quest> <n>: expect that entry; D <id>: they like you;
# R <line>: run a script line; K <id>: end them; GUILD <name>|<rank>; X quest | giver | their cell | topic | first entry | whom to kill | where | last entry
while(<STDIN>){ s/\r?\n//;
 if(/^X (.+)/){ my($q,$g,$gc,$t,$a,$w,$wc,$z)=map{s/^\s+|\s+$//gr}split /\|/,$1; my $l=lc $g; my $lt=lc $t;
  print "# $q\ngo $gc\ndo Ash.Talk $g\nwait speaker == $l within 5\nrun AddTopic \"$t\"\nask $lt\nexpect journal $q == $a\ndo Ash.Goodbye\ngo $wc\nrun Player->SetHealth 9000\nrun \@$w: SetHealth 0\nwait dead $w == 1 within 5\ngo $gc\ndo Ash.Talk $g\nwait speaker == $l within 5\nask $lt\nexpect journal $q == $z\ndo Ash.Goodbye\n"; next }
# W quest | topic | whom | where: a writ from Eno Hlaalu, done and reported
 if(/^W (.+)/){ my($q,$t,$w,$wc)=map{s/^\s+|\s+$//gr}split /\|/,$1; my $lt=lc $t; my $e="Vivec, Arena Hidden Area";
  print "# $q\ngo $e\ndo Ash.Talk eno hlaalu\nwait speaker == eno hlaalu within 5\nrun AddTopic \"$t\"\nask $lt\nexpect journal $q == 10\ndo Ash.Goodbye\ngo $wc\nrun Player->SetHealth 9000\nrun \@$w: SetHealth 0\nwait journal $q >= 80 within 5\ngo $e\ndo Ash.Talk eno hlaalu\nwait speaker == eno hlaalu within 5\nask $lt\nexpect journal $q >= 100\ndo Ash.Goodbye\n"; next }
 if(/^O (\S+) (\S+) (\S+)/){printf "do Ash.Goto %.0f %.0f %.0f\npause 2\n",$1*1.32,-$2*1.32,$3*1.32+130}
 elsif(/^T (.+)/){print "do Ash.Talk $1\nwait speaker == \L$1\E within 5\n"}
 elsif(/^A (.+)/){print "run AddTopic \"$1\"\nask \L$1\E\n"}
 elsif(/^D (.+)/){print "run \@$1: SetDisposition 100\n"}
 elsif(/^B$/){print "do Ash.Goodbye\n"}
 elsif(/^J (\S+) (\S+)/){print "expect journal $1 == $2\n"}
 elsif(/^R (.+)/){print "run $1\n"}
 elsif(/^K (.+)/){print "run Player->SetHealth 9000\nrun \@$1: SetHealth 0\nwait dead $1 == 1 within 5\n"}
 elsif(/^GUILD (.+)\|(\d+)/){ print "run PCJoinFaction \"$1\"\n"; print "run PCRaiseRank \"$1\"\n" for 1..$2 }
 else{print "$_\n"} }

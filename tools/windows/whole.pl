# HOST WIN: folders with the host's Blood and with the bridge's. An object made in Blood has to have every method of its interfaces, or
# the app ends at its start, on Windows only: `KIND.done()` of win/state.blood says "lacks method 3 of PanelCalls". This says it on the
# Mac. Between `KIND.begin()` and `KIND.done()` each `let x: Foo = KIND.face()` needs one `Foo_on.method(x, …)` for each method, or `x`
# has to go to a function that sets the others: `win.like`, `win.rest`, or one of the host's own.
use strict; use warnings; use File::Find;
my ($host, $win) = @ARGV; my (@files, %has); my $bad = 0;
sub file { local $/; open my $h, '<', $_[0] or die "$_[0]: $!\n"; <$h> }
find({ no_chdir => 1, wanted => sub { push @files, $_ if /\.blood$/ } }, "$host/win", $win);
for my $f (grep { m{/api(?:/\w+)?\.blood$} } @files) { my $s = file($f); push @{$has{$1}}, $2 while $s =~ /^\@inline pub fn (\w+)_on\.(?!last\()(\w+)\(/mg }
%has or die "whole.pl: no interfaces in $host and $win\n";
my $seen = 0;
for my $f (sort grep { !m{/api(?:/\w+)?\.blood$} } @files) {
  my $s = file($f);
  $s =~ s{(//[^\n]*)|"(?:\\.|[^"\\]++)*+"}{ $& =~ s/[^\n]/ /gr }ge;
  while ($s =~ /\b(\w+)\.begin\(\)(.*?)\b\1\.done\(\)/sg) {
    my ($kind, $in, $line) = ($1, $2, 1 + (substr($s, 0, $-[0]) =~ tr/\n//));
    my @faces;
    push @faces, [$1, $2] while $in =~ /\blet (\w+): ([\w.]+) = \Q$kind\E\.face\(\)/g;
    while ($in =~ /\blet \(([^)]*)\): \(([^)]*)\) = \((?:\s*\Q$kind\E\.face\(\),?)+\s*\)/g) { my @n = split /\s*,\s*/, $1; my @t = split /\s*,\s*/, $2; push @faces, map { [$n[$_], $t[$_]] } 0 .. $#n }
    # `Foo_on.Invoke(KIND.face(), …)`, for one that has no other method; `methods(KIND.face())` leaves it to a function.
    $in =~ s/\b(\w+)_on\.(\w+)\(\s*\Q$kind\E\.face\(\)/$1_on.$2($1__here/g; push @faces, ["${_}__here", $_] for $in =~ /(\w+)__here/g;
    for (@faces) {
      my ($x, $t) = ($_->[0], $_->[1] =~ s/^.*\.//r); $seen++; next if $t eq 'IUnknown';
      my %set = map { $_ => 1 } $in =~ /\b\Q$t\E_on\.(\w+)\(\s*\Q$x\E\b/g;
      my $rest = $in =~ s/_on\.\w+\(\s*\Q$x\E\b//gr =~ s/\blet [^=]*=//gr; next if $rest =~ /[(,]\s*\Q$x\E\s*[,)]/;
      my @none = grep { !$set{$_} } @{$has{$t} // next} or next; # not there: it has no methods
      print STDERR "vein: $f:$line: `$kind` lacks ", join(', ', map { "`$_`" } @none), " of `$t`: the app would end at its start\n"; $bad = 1;
    }
  }
}
$seen or die "whole.pl: no objects in $host and $win\n";
if ($ENV{VEIN_SAY}) { print "$seen interfaces looked at\n" }
exit $bad;

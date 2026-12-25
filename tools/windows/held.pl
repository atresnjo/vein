# FOLDER…: finds objects of Blood's that are released before the state they go to has counted them. `win.strong(x.it())` counts
# nothing by itself: only a state does, when it is stored. Between the two `x` has to stay, so
#     let kept = win.strong(x.it()); x.release(); KEPT.set(kept)
# stores what is gone, and the compiler cannot tell. This follows, in each function, where a `win.strong` of an `Own` that the function
# releases goes: into a call (a `set`, an `edit`, a `later`) before the release is right; after it, or out of the function, is not.
# It reads the text, not the types: what goes through a `Vec` of another name, or into another function that gives it back, it does not see.
use strict; use warnings;

my $bad = 0;
die "held.pl: no folder to look in\n" unless @ARGV;
-d or die "held.pl: there is no folder $_\n" for @ARGV; # or it would find nothing wrong there
open my $found, "-|", "find", @ARGV, qw(-name *.blood ! -name api.blood ! -path */api/*) or die "find: $!\n";
for my $file (sort map { chomp; $_ } <$found>) {
  open my $h, "<", $file or die "$file: $!\n"; local $/; my $all = <$h>; close $h;
  next unless $all =~ /\bstrong\(/ && $all =~ /\.release\(/;
  # Comments and texts become spaces, so that brackets and names in them count for nothing and every place stays where it is.
  $all =~ s{(//[^\n]*)|"(?:\\.|[^"\\])*"}{ my $t = $&; $t =~ s/[^\n]/ /g; defined $1 ? $t : '"' . substr($t, 1, -1) . '"' }ge;
  my ($at, $line) = (0, 1);
  for my $part (split /^(?=(?:\@|pub |priv |fn |impl |const |\/))/m, $all) {
    check($file, $line, $part) if $part =~ /\bstrong\(/ && $part =~ /\.release\(/;
    $line += ($part =~ tr/\n//);
  }
}
exit($bad ? 1 : 0);

our ($s, @up, @end); # a function's text, the bracket each place is in, and where a bracket closes
sub check {
  my ($file, $line, $text) = @_;
  $s = $text; @up = (); @end = ();
  my @in = (-1);
  for my $i (0 .. length($s) - 1) {
    my $c = substr($s, $i, 1);
    if ($c =~ /[)\]}]/) { $end[$in[-1]] = $i if $in[-1] >= 0; pop @in if @in > 1 }
    $up[$i] = $in[-1];
    push @in, $i if $c =~ /[(\[{]/;
  }
  my %told;
  while ($s =~ /\bstrong\(\s*([a-z_]\w*)((?:\.it\(\))?)\s*\)/g) {
    my ($p, $x, $q) = ($-[0], $1, $+[0]);
    if (!$2) { # `let i = x.it()`, then `win.strong(i)`
      my $l = declared($x, $p); next if !defined $l;
      next unless substr($s, $l) =~ /^let \Q$x\E\s*(?::[^=\n]*)?=\s*([a-z_]\w*)\.it\(\)\s*(?:;|\n|\/)/; $x = $1;
    }
    my $from = declared($x, $p); next if !defined $from;
    my $stored = stored($p, 0); next if !defined $stored;
    my $scope = $up[$from] >= 0 ? $end[$up[$from]] : length $s;
    pos($s) = $p; my $gone;
    while ($s =~ /\b(defer\s+)?\Q$x\E\.release\(\)/g) { gone($-[0], defined $1, $scope, $p, $stored, \$gone) }
    pos($s) = $from;
    while ($s =~ /\bdefer\s+\Q$x\E\.release\(\)/g) { gone($-[0], 1, $scope, $p, $stored, \$gone) }
    pos($s) = $q;
    next if !defined $gone || $told{$x . $from}++;
    my $n = $line + (substr($s, 0, $p) =~ tr/\n//);
    print STDERR "$file:$n: `$x` is released before a state has counted this `win.strong` of it", $stored >= length $s ? ", which leaves the function" : "",
      ". Store it first; see \"A state holds objects\" in docs/windows-blood-host.md\n";
    $bad = 1;
  }
}
# A release at R, a `defer` when its block ends: whether it comes between the `win.strong` and the state.
sub gone {
  my ($r, $defer, $scope, $p, $stored, $gone) = @_;
  return if $r > $scope;
  my $b = $up[$r]; my $e = $b >= 0 ? $end[$b] : length $s;
  my $when = $defer ? $e : $r;
  return if $when < $p || $when > $stored;
  # A block that leaves the function or the loop does not come to the state.
  return if !$defer && $stored > $e && !($b < $p && $p < $e) && substr($s, $r, $e - $r) =~ /\b(?:return|break|continue|fail|halt)\b/;
  $$gone = $when if !defined $$gone || $when < $$gone;
}
# Where the name's `let` is that counts at a place, 0 for an argument.
sub declared {
  my ($x, $p) = @_;
  my $found = $s =~ /^[^\n]*?\bfn [\w.]+(?:<[^\n(]*>)?\([^\n{]*?\bmove \Q$x\E\s*:/ ? 0 : undef; # what the caller handed over
  my $keep = pos($s); pos($s) = 0;
  while ($s =~ /\blet\s+(?:\([^)=]*\b\Q$x\E\b[^)=]*\)|\Q$x\E\b)/g) {
    my $l = $-[0]; last if $l >= $p;
    my $b = $up[$l]; $found = $l if $b < 0 || $end[$b] > $p;
  }
  pos($s) = $keep; $found
}
# Where the value at a place is stored: the end of the call it goes to, the end of the text when it leaves the function, undef when
# nothing comes of it.
sub stored {
  my ($p, $deep) = @_;
  return undef if $deep > 8;
  my $i = $p;
  while (1) {
    my $b = $up[$i];
    return length $s if $b < 0;
    my ($c, $before) = (substr($s, $b, 1), substr($s, 0, $b));
    if ($c eq '(' && $before =~ /([\w.]+)(?:<[^<>()]*>)?$/) {
      my $callee = $1;
      if ($callee =~ /^([a-z]\w*)\.(?:push|insert|set)$/ && defined(my $l = declared($1, $b))) { # a list of the function's own
        return $end[$b] if substr($s, $l, 200) =~ /^let \w+\s*(?::[^=\n]*\bwin\.(?:List|Table)\b|=\s*win\.)/;
        return followed($1, $end[$b], $l, $deep);
      }
      return $end[$b] unless $callee =~ /(?:^|\.)(?:[A-Z]\w*|if|in|return|match|while)$/;
    }
    if ($c eq '{' && !($before =~ /\b[A-Z]\w*(?:<[^<>{}]*>)?\s*$/ && $before !~ /->\s*[\w.<>,\s\[\]\(\)]*$/
        && substr($s, $b, 300) =~ /^\{\s*(?:\w+\s*[:,}]|\})/)) {
      # A block: what does the statement do with it?
      my $start = $b + 1;
      for (my $k = $i - 1; $k > $b; $k--) { next if $up[$k] != $b; my $d = substr($s, $k, 1); if ($d =~ /[;\n]/ || ($d eq '>' && substr($s, $k - 1, 1) eq '=')) { $start = $k + 1; last } }
      my $does = substr($s, $start, $i - $start);
      my $after = $i; # past the whole statement
      $after++ while $after < $end[$b] && !($up[$after] == $b && substr($s, $after, 1) =~ /[;\n]/);
      if ($does =~ /^\s*let\s+\(([^)]*)\)\s*(?::[^=]*)?=/) {
        my @names = split /\s*,\s*/, $1; my $n = 0;
        if ($up[$p] != $b) { my $t = $up[$p]; $t = $up[$t] while $t >= 0 && $up[$t] != $b; $n = grep { $up[$_] == $t && substr($s, $_, 1) eq ',' } $t + 1 .. $p if $t >= 0 && substr($s, $t, 1) eq '(' }
        return undef if !$names[$n]; $names[$n] =~ s/^mut\s+|\s*:.*//g;
        return followed($names[$n], $after, $start, $deep);
      }
      return followed($1, $after, $start, $deep) if $does =~ /^\s*let\s+(?:mut\s+)?(\w+)\s*(?::[^=]*)?=/;
      if ($does =~ /^\s*(?:if [^{}]*\{\s*)?([a-z_]\w*)((?:\.\w+|\[[^\]]*\])*)\s*=(?![=>])/) {
        my $to = $1; my $l = declared($to, $p);
        # The state that a closure of `edit` got: stored when `edit` is done. The innermost of that name counts.
        for (my $o = $b; $o >= 0 && (!defined $l || $o > $l); $o = $up[$o]) {
          next unless substr($s, $o, 1) eq '{' && substr($s, $o, 200) =~ /^\{\s*[^{}=]*\b\Q$to\E\b[^{}=]*=>/;
          return $up[$o] >= 0 ? $end[$up[$o]] : length $s;
        }
        return followed($to, $after, $l, $deep) if defined $l;
        # One that the caller gave this function.
        return length $s;
      }
      if ($does =~ /^\s*(?:return\b|break\b)/) { return length $s }
      # The last of its block, so what the block is; anything else comes to nothing.
      return undef if substr($s, $after, $end[$b] - $after) =~ /\S/;
      return length $s if $up[$b] < 0;
      $i = $b; next;
    }
    $i = $b;
  }
}
# The first place where what is in a name now is stored.
sub followed {
  my ($name, $from, $let, $deep) = @_;
  my $b = $up[$let]; my $to = $b >= 0 ? $end[$b] : length $s;
  my $keep = pos($s); pos($s) = $from; my $first;
  while ($s =~ /(?<![\w.])\Q$name\E\b(?!\s*:)((?:\.\w+)*)/g) {
    my ($m, $rest) = ($-[0], $1); last if $m > $to;
    next if $rest =~ /\.(?:get|empty)$/ || substr($s, $m + length($name) + length($rest)) =~ /^\s*=(?!=)/;
    my $q = stored($m, $deep + 1); next if !defined $q;
    $first = $q if !defined $first || $q < $first;
  }
  pos($s) = $keep; $first
}

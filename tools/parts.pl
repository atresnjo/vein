# DIR SIDE [MAP [OUT]]: the parts of the host, files with `pub fn part()`, that an app needs, by the names of their namespaces with `_`
# for `.`. DIR is the host as bin/vein put it together for SIDE (mac or ios). Without MAP all of them; with MAP, the linker's map of
# the app's Blood alone, those that register a name the app's code still has (a native, a service, a source), and every part that
# code which is in names. OUT gets each with what brought it in.
# DIR SIDE --left MAP PICKED: after the app is linked, whether code of a part that is not in PICKED is still in it; it would run before
# that part's `part()`.
use strict; use warnings; use File::Find;
my ($dir, $side, @rest) = @ARGV;
sub file { local $/; open my $h, '<', $_[0] or die "$_[0]: $!\n"; <$h> }
my (@files, %text, %ns, %space);
find({ no_chdir => 1, wanted => sub { push @files, $_ =~ s{^\Q$dir\E/}{}r if /\.blood$/ && !/_tests\.blood$/ } }, map { "$dir/host/$_" } 'shared', $side);
@files = sort @files;
for my $f (@files) {
  $text{$f} = file("$dir/$f");
  ($ns{$f}) = $text{$f} =~ /^namespace ([a-z0-9_.]+)/m or next;
  $space{$ns{$f}} = $f;
}
my @parts = grep { $text{$_} =~ /^pub fn part\(\)/m } @files;
my %part = map { $_ => 1 } @parts;
sub export { $ns{$_[0]} =~ tr/./_/r }

if (@rest && $rest[0] eq '--left') {
  my (undef, $map, $picked) = @rest;
  my %in = map { chomp; $_ => 1 } split /\n/, file($picked);
  my %left;
  for (split /\n/, file($map)) {
    last if /^# Dead Stripped/;
    next unless /^0x\S+\s+0x\S+\s+\[\s*\d+\] .*?blood\$host_(host\.[a-z0-9_.]+)/;
    my @n = split /\./, $1;
    while (@n) { my $f = $space{join '.', @n}; if ($f) { $left{$f} = 1 if $part{$f} && !$in{export($f)}; last } pop @n }
  }
  exit 0 unless %left;
  print STDERR "vein: code of these parts of the host is in the app, but nothing has them load: $_\n" for sort keys %left;
  print STDERR "vein: find who names it in a way tools/parts.pl does not see, and make that a call by its namespace\n";
  exit 1;
}

# What a file names of other files: their namespaces, their exports, their classes.
my (%exports, %classes);
for my $f (@files) {
  $exports{$1} = $f while $text{$f} =~ /\@export\("(\w+)"\)/g;
  $classes{$1} = $f while $text{$f} =~ /\.begin\(c"(Vein\w+)"/g;
}
sub names {
  my $f = shift; my %to;
  while ($text{$f} =~ /\bhost\.((?:shared|ios|mac|side)(?:\.[a-z_0-9]+)+)/g) {
    my @n = split /\./, $1;
    while (@n) { my $g = $space{join '.', 'host', @n}; if ($g) { $to{$g} = 1; last } pop @n }
  }
  while ($text{$f} =~ /\bC\.(\w+)\(/g) { $to{$exports{$1}} = 1 if $exports{$1} }
  # objc.cls(c"VeinBox"), host.C.VeinClass(c"VeinSVG") and every other way a class is named.
  while ($text{$f} =~ /(?<!begin\()c"(Vein\w+)"/g) { $to{$classes{$1}} = 1 if $classes{$1} }
  delete $to{$f};
  keys %to;
}

# The names a part registers.
my %registers;
my $REGISTERS = qr/VeinOn(?:Native|Call|Source|State|Mail)\(/;
for my $f (@parts) {
  my $t = $text{$f}; my $line = 0; my %list;
  for (split /\n/, $t) {
    $line++;
    # `for name in [c"a", c"b"] { … objc.lit(name) … }`, on the same line or before it.
    while (/for (\w+) in \[((?:c"[^"]*",?\s*)+)\]/g) { my ($name, $all) = ($1, $2); $list{$name} = [$all =~ /c"([^"]*)"/g] }
    # One that registers a name it is given, as VeinOnState does, is not a registration itself.
    next unless /$REGISTERS/ && !/${REGISTERS}[a-z_]+,/;
    my @found = /${REGISTERS}objc\.lit\(c"([^"]+)"\)/g;
    if (!@found && /${REGISTERS}objc\.lit\((\w+)\)/ && $list{$1}) { @found = @{$list{$1}} }
    die "vein: $f:$line registers a name that tools/parts.pl cannot read; write it as objc.lit(c\"name\")\n" unless @found;
    push @{$registers{$_}}, $f for @found;
  }
}

my %why;
if (!@rest) { $why{$_} = 'all' for @parts }
else {
  my ($map) = @rest;
  my %kept;
  for (split /\n/, file($map)) { last if /^# Dead Stripped/; $kept{$1} = 1 if /^0x\S+\s+0x\S+\s+\[\s*\d+\] literal string: (.*)$/ }
  # Every app has some; none means Blood or the linker writes them otherwise now, and every part would seem unused.
  die "vein: the linker's map of the app has no texts, which tools/parts.pl reads to find the parts it needs\n" unless %kept;
  # A part that is guarded, in a use/ folder, is only there when the app names it in USES.
  my @guarded;
  find({ no_chdir => 1, wanted => sub { push @guarded, $_ if m{/use/[^/]+\.blood$} && !/_tests\.blood$/ && !$text{$_} } }, map { "host/$_" } 'shared', $side) if -d 'host';
  for my $g (@guarded) {
    my ($use) = $g =~ m{/use/([a-z]+)}; my $t = file($g);
    # bin/vein names these two itself.
    my $how = { group => 'which only an app with GROUP in its vein.conf has: set it', swift => 'which only an app with Swift files in a folder `swift` has: add them' }->{$use}
      // 'which its vein.conf does not name in USES: name it there';
    while ($t =~ /${REGISTERS}objc\.lit\(c"([^"]+)"\)/g) { warn "vein: the app has the name \"$1\" of the part $use, $how if the app uses it\n" if $kept{$1} }
  }
  for my $name (sort keys %registers) { next unless $kept{$name}; $why{$_} //= "\"$name\"" for @{$registers{$name}} }
  # What those name, and what that names, of files that load: core files are in anyway, but what they name is needed as well.
  my @todo = ((grep { $why{$_} } @parts), grep { !$part{$_} && $text{$_} =~ /^pub fn load\(\)/m } @files);
  my %seen = map { $_ => 1 } @todo;
  while (my $f = shift @todo) {
    for my $g (names($f)) {
      next if $seen{$g}++;
      $why{$g} //= "named by $f" if $part{$g};
      push @todo, $g;
    }
  }
}
my $out = $rest[1] ? do { open my $h, '>', $rest[1] or die "$rest[1]: $!\n"; $h } : undef;
for my $f (grep { $why{$_} } @parts) {
  print export($f), "\n";
  print $out "$f\t$why{$f}\n" if $out;
}

# HOST WIN: folders with the host's Blood and with the bridge's. A few functions go by their names in C: what crash.cpp has, what the
# package `win` and an app's Blood ask of the host, and what only an entry can do. No compiler sees both ends of these, and what
# differs may go well on one processor and break on the other. So each `@export("VeinName")` is held against each
# `fn name(…) = "VeinName"`, and both against host/win/core/crash.h.
use strict; use warnings; use File::Find;
my ($host, $win) = @ARGV;
sub file { local $/; open my $h, '<', $_[0] or die "$_[0]: $!\n"; <$h> }
my (@blood, @c);
find({ no_chdir => 1, wanted => sub { push @blood, $_ if /\.blood$/ && !/_tests\.blood$/ } }, "$host/win", $win, 'vein');
find({ no_chdir => 1, wanted => sub { push @c, $_ if /\.h$/ } }, 'host/win');

# The arguments of a list, at its outer commas.
sub parts { my ($d, @p) = (0, ''); for (split //, $_[0]) { $d++ if /[(\[<{]/; $d-- if /[)\]}]/ || $_ eq '>' && $p[-1] !~ /-$/; if ($_ eq ',' && !$d) { push @p, '' } else { $p[-1] .= $_ } } grep { /\S/ } @p }

# A type as it is passed: a number by its size, all addresses and handles as `u64`, a list as its address and its length.
my %text = map { $_ => file($_) } @blood;
my %address = map { $_ => 1 } map { /\bstruct (\w+) \{ pub raw: u64 \}/g } values %text;
my %num = (map({ $_ => $_ =~ s/^i/u/r } qw(u8 i8 u16 i16 u32 i32 u64 i64)), bool => 'bool', f32 => 'f32', f64 => 'f64', '' => '');
sub of_blood { my ($t) = $_[0] =~ /^\s*(.*?)\s*$/s; return '' if $t eq '()'; return 'u64' if $t =~ /^(?:mut |\()/; $t =~ s/^move //; return ('u64', 'u64') if $t =~ /^\[/; my $n = $t =~ s/^.*\.//r; $num{$t} // ($address{$n} ? 'u64' : $n) }
my %c = (void => '', bool => 'bool', float => 'f32', double => 'f64', map { ("uint${_}_t" => "u$_", "int${_}_t" => "u$_") } 8, 16, 32, 64);
sub of_c { my $t = shift; return 'u64' if $t =~ /\*/; $t =~ s/^\s+|\s+$//g; $c{$t} // $t }

my (%has, %asks);
for my $f (@blood) {
  my $at = sub { ($f =~ s{^\Q$host\E/}{host/}r) . ':' . (1 + (substr($text{$f}, 0, $_[0]) =~ tr/\n//)) };
  my $of = sub { my ($takes, $gives) = @_; [map({ s/^\s*((?:move |mut )?)\w+:\s*/$1/r } parts(substr $takes, 1, -1)), $gives // ''] };
  while ($text{$f} =~ /\@export\("(\w+)"\)\s*pub fn \w+(\((?:[^()]|(?2))*\))\s*(?:->\s*([\w.\[\]]+))?/g) { push @{$has{$1}}, { at => $at->($-[0] + 0), is => [map { [of_blood($_)] } @{$of->($2, $3)}] } }
  while ($text{$f} =~ /^ +fn \w+(\((?:[^()\n]|(?1))*\))(?: -> (\S+))? = "((?:Vein|vein_host_)\w+)";/mg) { push @{$asks{$3}}, { at => $at->($-[0] + 0), is => [map { [of_blood($_)] } @{$of->($1, $2)}] } }
}
for my $f (@c) {
  my $s = file($f) =~ s{//[^\n]*}{}gr;
  while ($s =~ /^(?:\[\[noreturn\]\] )?(\w+) (Vein\w+)\(([^()]*)\);/mg) { push @{$has{$2}}, { at => $f, is => [map({ [of_c(s/\w+\s*$//r)] } split /,/, $3), [of_c($1)]] } }
}

my $bad = 0;
sub bad { print STDERR "vein: $_[0]\n"; $bad = 1 }
sub flat { my @p = @{$_[0]{is}}; my ($gives) = @{pop @p}; '(' . join(', ', map { @$_ } @p) . ')' . ($gives ? " -> $gives" : '') }
for my $n (sort keys %asks) {
  my ($h, @more) = @{$has{$n} // []};
  if (!$h) { bad("$asks{$n}[0]{at}: nothing in the host has the name `$n`"); next }
  bad("$_->{at}: `$n` is there twice, also in $h->{at}") for @more;
  for my $a (@{$asks{$n}}) { bad("$a->{at}: `$n` is called as " . flat($a) . ", and is " . flat($h) . " in $h->{at}") if flat($a) ne flat($h) }
}
# What the linker and the runtime call.
for my $n (sort keys %has) { bad("$has{$n}[0]{at}: nothing calls `$n` by its name in C; call the function itself, or remove it") unless $asks{$n} || $n =~ /^(?:wWinMain|VeinTrapped)$/ }
if ($bad) { print STDERR "vein: these go as numbers by their size, addresses and handles as u64, a list as its address and length, and structs by value\n"; exit 1 }

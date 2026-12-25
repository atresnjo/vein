# HOST WIN: folders with the host's Blood and with the bridge's. Whether a function takes and gives what its callers go by: each
# `@export("VeinName")` in host/win is held against the declaration of that name in host/win/blood.h and the others beside parts, from
# which tools/windows/bind makes what Blood calls, and in crash.cpp's. No compiler sees both, and what differs may go well on one
# processor and break on the other.
use strict; use warnings; use File::Find;
my ($host, $win) = @ARGV;
my (@blood, @cpp);
find({ no_chdir => 1, wanted => sub { push @blood, $_ if /\.blood$/ } }, "$host/win", $win);
find({ no_chdir => 1, wanted => sub { push @cpp, $_ if /\.(?:h|cpp)$/ } }, 'host/win');
sub file { local $/; open my $h, '<', $_[0] or die "$_[0]: $!\n"; <$h> }

# The arguments of a list, at its outer commas.
sub parts { my ($d, @p) = (0, ''); for (split //, $_[0]) { $d++ if /[(\[<{]/; $d-- if /[)\]}]/ || /></ || $_ eq '>' && $p[-1] !~ /-$/; if ($_ eq ',' && !$d) { push @p, '' } else { $p[-1] .= $_ } } grep { /\S/ } @p }

my (%address, %export);
for my $f (@blood) {
  my $s = file($f);
  $address{$1} = 1 while $s =~ /\bstruct (\w+) \{ pub raw: u64 \}/g;
  while ($s =~ /\@export\("(\w+)"\)\s*pub fn \w+(\((?:[^()]|(?2))*\))\s*(?:->\s*([\w.\[\]]+))?/g) {
    my ($name, $takes, $gives) = ($1, substr($2, 1, -1), $3 // ''); my $line = 1 + (substr($s, 0, $-[0]) =~ tr/\n//);
    $export{$name} = { at => ($f =~ s{^\Q$host\E/}{host/}r) . ":$line", takes => [map { s/^\s*(?:move\s+|mut\s+)*\w+\s*:\s*//r =~ s/\s+$//r } parts($takes)], gives => $gives };
  }
}
my %num = (u64 => 'u64', i64 => 'u64', u32 => 'u32', i32 => 'u32', u16 => 'u16', i16 => 'u16', u8 => 'u8', i8 => 'u8', bool => 'bool', f32 => 'f32', f64 => 'f64', '' => '');
sub of_blood { my $t = shift; return ('u64', 'u64') if $t =~ /^\[/; return 'u64' if $t =~ /^\(/; my $n = $t =~ s/^.*\.//r; $num{$t} // ($address{$n} ? 'u64' : $n) }
my %c = (void => '', bool => 'bool', float => 'f32', double => 'f64', map({ $_ => 'u64' } qw(uint64_t int64_t size_t uintptr_t intptr_t WPARAM LPARAM LRESULT)),
  map({ $_ => 'u32' } qw(uint32_t int32_t int unsigned UINT DWORD LONG BOOL HRESULT COLORREF)), map({ $_ => 'u16' } qw(uint16_t int16_t wchar_t WORD)), map({ $_ => 'u8' } qw(uint8_t int8_t char BYTE)));
sub of_c {
  my ($t, $named) = @_; s/^\s+|\s+$//g, s/\s*=.*// for $t;
  return 'u64' if $t =~ /[*&]/; # an address, also of a function
  $t =~ s/\b(?:const|struct|enum)\s+//g; $t =~ s/\s+\w+$// if $named;
  return $c{$t} if exists $c{$t}; return 'u64' if $t =~ /^H(?!RESULT)[A-Z]+$/;
  my $n = $t =~ s/^.*:://r; $n = $n eq 'Matrix' ? 'D2D1_MATRIX_3X2_F' : $n =~ s/^Vein(?=[A-Z])//r; # as host.h names them, and Blood
  $address{$n} ? "$n by value" : $n
}
my $bad = 0;
sub bad { print STDERR "vein: $_[0]\n"; $bad = 1 }
my %seen;
for my $f (@cpp) {
  my $s = file($f); $s =~ s{//[^\n]*}{}g;
  while ($s =~ /^[ \t]*(?:extern "C" )?((?:const )?[\w:]+(?: const)?[ *&]+(?:const )?)(Vein\w+)(\((?:[^()]|(?3))*\));/mg) {
    my ($gives, $name, $takes) = ($1, $2, substr($3, 1, -1)); my $e = $export{$name} or next; $seen{$name} = 1;
    next if $gives =~ /^return\b/;
    my $at = "$f:" . (1 + (substr($s, 0, $-[2]) =~ tr/\n//));
    my @c = map { of_c($_, /\w[\s*&]+\w+\s*$/ ? 1 : 0) } $takes =~ /^\s*void\s*$/ ? () : parts($takes);
    my @b = map { of_blood($_) } @{$e->{takes}};
    if (@c != @b) { bad("$e->{at}: `$name` takes " . @b . " arguments, a list being two, and " . @c . " in $at"); next }
    for (0 .. $#c) { bad("$e->{at}: argument " . ($_ + 1) . " of `$name` is $b[$_] here and $c[$_] in $at") if $b[$_] ne $c[$_] }
    my ($g, $h) = (of_blood($e->{gives}), of_c($gives)); bad("$e->{at}: `$name` gives " . ($g || 'nothing') . " here and " . ($h || 'nothing') . " in $at") if $g ne $h;
  }
}
# A name that is declared and this could not read must not pass unseen.
my $all = join "\n", map { file($_) =~ s{//[^\n]*}{}gr } @cpp;
for (sort keys %export) { bad("$export{$_}{at}: `$_` has a declaration, which tools/windows/exports.pl cannot read: write it on lines of its own, `RETURNS $_(…);`") if !$seen{$_} && $all =~ /\b$_\b/ }
if ($bad) { print STDERR "vein: numbers go in and out, addresses (u64, or a handle as host.Node), and structs of host.h or Windows' by value\n"; exit 1 }

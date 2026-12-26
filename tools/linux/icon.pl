#!/usr/bin/perl
# An app's icon.png in the sizes that Linux desktops show, without a program for pictures: icon.pl IN DIR SIZE... writes DIR/SIZE.png.
# Each pixel is the mean of those it covers, weighed by how opaque they are.
use strict; use warnings; use Compress::Zlib;
my ($in, $dir, @sizes) = @ARGV;
open my $f, '<:raw', $in or die "$in: $!\n"; my $d = do { local $/; <$f> };
substr($d, 0, 8) eq "\x89PNG\r\n\x1a\n" or die "$in is no PNG\n";
my ($at, $z, $pal, $trns, $w, $h, $bits, $type, $laced) = (8, '', '', '');
while ($at + 8 <= length $d) {
  my ($n, $k) = unpack 'Na4', substr $d, $at, 8; my $b = substr $d, $at + 8, $n; $at += $n + 12;
  if ($k eq 'IHDR') { ($w, $h, $bits, $type, undef, undef, $laced) = unpack 'NNCCCCC', $b } elsif ($k eq 'IDAT') { $z .= $b } elsif ($k eq 'PLTE') { $pal = $b } elsif ($k eq 'tRNS') { $trns = $b }
}
$w == $h or die "$in has to be as wide as it is high\n";
!$laced && ($bits == 8 || $bits == 16) or die "$in has to be saved with 8 or 16 bits for a color, and not interlaced\n";
my $parts = { 0 => 1, 2 => 3, 3 => 1, 4 => 2, 6 => 4 }->{$type}; my $step = $parts * $bits / 8; my $row = $w * $step;
my $raw = uncompress($z) // die "$in is damaged\n"; length $raw == ($row + 1) * $h or die "$in is damaged\n";
# The rows as they were before PNG's filters, as premultiplied red, green, blue and alpha.
my @prev = (0) x $row; my @px;
for my $y (0 .. $h - 1) {
  my ($how, @c) = unpack 'C*', substr $raw, $y * ($row + 1), $row + 1;
  if ($how == 1) { $c[$_] = $c[$_] + $c[$_ - $step] & 255 for $step .. $row - 1 }
  elsif ($how == 2) { $c[$_] = $c[$_] + $prev[$_] & 255 for 0 .. $row - 1 }
  elsif ($how == 3) { $c[$_] = $c[$_] + (($_ < $step ? 0 : $c[$_ - $step]) + $prev[$_] >> 1) & 255 for 0 .. $row - 1 }
  elsif ($how == 4) {
    for (0 .. $row - 1) {
      my ($a, $b, $e) = ($_ < $step ? 0 : $c[$_ - $step], $prev[$_], $_ < $step ? 0 : $prev[$_ - $step]);
      my ($p, $q, $r) = (abs $b - $e, abs $a - $e, abs $a + $b - 2 * $e);
      $c[$_] = $c[$_] + ($p <= $q && $p <= $r ? $a : $q <= $r ? $b : $e) & 255;
    }
  }
  @prev = @c;
  @c = @c[map { 2 * $_ } 0 .. $w * $parts - 1] if $bits == 16;
  my @line;
  for my $x (0 .. $w - 1) {
    my ($r, $g, $b, $a);
    if ($type == 3) { ($r, $g, $b) = unpack 'C3', substr $pal, 3 * $c[$x], 3; $a = $c[$x] < length $trns ? ord substr $trns, $c[$x], 1 : 255 }
    elsif ($type == 0) { $r = $g = $b = $c[$x]; $a = 255 } elsif ($type == 4) { $r = $g = $b = $c[2 * $x]; $a = $c[2 * $x + 1] }
    elsif ($type == 2) { ($r, $g, $b) = @c[3 * $x .. 3 * $x + 2]; $a = 255 } else { ($r, $g, $b, $a) = @c[4 * $x .. 4 * $x + 3] }
    push @line, $r * $a, $g * $a, $b * $a, $a;
  }
  push @px, \@line;
}
# Large ones first: each is made from the last that is at least twice as large.
my %made = ($w => \@px);
for my $s (sort { $b <=> $a } @sizes) {
  next if $s > $w;
  my ($from) = sort { $a <=> $b } grep { $_ >= 2 * $s || $_ == $w } keys %made; my $src = $made{$from}; my $k = $from / $s;
  my @span = map { my ($a, $b) = ($_ * $k, ($_ + 1) * $k); [map { my $l = $_ < $a ? $a : $_; my $r = $_ + 1 > $b ? $b : $_ + 1; [$_, $r - $l] } grep { $_ < $from } int($a) .. ($b == int $b ? $b - 1 : int $b)] } 0 .. $s - 1;
  my @out;
  for my $y (0 .. $s - 1) {
    my @sum = (0) x (4 * $from);
    for (@{$span[$y]}) { my ($j, $m) = @$_; my $l = $src->[$j]; $sum[$_] += $l->[$_] * $m for 0 .. 4 * $from - 1 }
    push @out, [map { my @v = (0) x 4; for (@{$span[$_]}) { my ($i, $m) = (4 * $_->[0], $_->[1]); $v[$_] += $sum[$i + $_] * $m for 0 .. 3 } map { $_ / $k / $k } @v } 0 .. $s - 1];
  }
  $made{$s} = \@out;
  my $rows = '';
  for my $l (@out) { $rows .= "\0"; for my $x (0 .. $s - 1) { my ($r, $g, $b, $a) = @$l[4 * $x .. 4 * $x + 3]; $rows .= pack 'C4', $a ? map({ int $_ / $a + 0.5 } $r, $g, $b) : (0, 0, 0), int $a + 0.5 } }
  my $chunk = sub { my $b = $_[0] . $_[1]; pack('N', length $_[1]) . $b . pack 'N', crc32($b) };
  open my $o, '>:raw', "$dir/$s.png" or die "$dir/$s.png: $!\n";
  print $o "\x89PNG\r\n\x1a\n", $chunk->('IHDR', pack 'NNCCCCC', $s, $s, 8, 6, 0, 0, 0), $chunk->('IDAT', compress($rows, 9)), $chunk->('IEND', '');
}

#!/usr/bin/perl
# Packs folders without the system's own tools, the same on a Mac and on Linux: everything belongs to root, sorted, with one date.
#   pack.pl tar DIR OUT.tar.gz [PREFIX]            what lies in DIR, below PREFIX
#   pack.pl deb CONTROL_DIR DATA_DIR OUT.deb
use strict; use warnings; use Compress::Zlib; use File::Find;
my $date = $ENV{SOURCE_DATE_EPOCH} || time;
sub entry { # NAME MODE KIND SIZE LINK
  my ($name, $mode, $kind, $size, $link) = @_; my $long = '';
  # Names and links that do not fit go before it, as GNU's tar writes them.
  for (['K', $link], ['L', $name]) { my ($k, $v) = @$_; $long .= head('././@LongLink', 0644, $k, 1 + length $v, '') . pad("$v\0") if length $v > 100 }
  $long . head(substr($name, 0, 100), $mode, $kind, $size, substr $link, 0, 100);
}
sub head {
  my ($name, $mode, $kind, $size, $link) = @_;
  my $h = pack 'a100 a8 a8 a8 a12 a12 a8 a1 a100 a8 a32 a32 a8 a8 a155 a12', $name, sprintf('%07o', $mode), ('0' x 7) x 2, sprintf('%011o', $size), sprintf('%011o', $date), ' ' x 8, $kind, $link, "ustar  ", 'root', 'root', '', '', '', '';
  substr($h, 148, 8) = sprintf "%06o\0 ", unpack '%32C*', $h; $h;
}
sub pad { $_[0] . "\0" x (-length($_[0]) % 512) }
sub tar {
  my ($dir, $out, $prefix) = @_; my @all; $prefix //= '.';
  find({ no_chdir => 1, wanted => sub { push @all, $_ } }, $dir);
  my $z = gzopen($out, 'wb9') or die "pack: $out: $!\n";
  for my $p (sort @all) {
    my $n = $prefix . substr $p, length $dir; my $mode = (lstat $p)[2] & 0111 ? 0755 : 0644;
    if (-l $p) { $z->gzwrite(entry($n, 0777, 2, 0, readlink $p)) }
    elsif (-d $p) { $z->gzwrite(entry("$n/", 0755, 5, 0, '')) }
    else { $z->gzwrite(entry($n, $mode, 0, -s $p, '')); open my $f, '<:raw', $p or die "pack: $p: $!\n"; my $s = -s $p; while (read $f, my $b, 1 << 20) { $z->gzwrite($b) } $z->gzwrite("\0" x (-$s % 512)) }
  }
  $z->gzwrite("\0" x 1024); $z->gzclose;
}
my ($what, @a) = @ARGV;
if ($what eq 'tar') { tar(@a) }
elsif ($what eq 'deb') {
  my ($control, $data, $out) = @a; tar($control, "$out.c"); tar($data, "$out.d");
  open my $o, '>:raw', $out or die "pack: $out: $!\n"; print $o "!<arch>\n";
  for (['debian-binary', undef], ['control.tar.gz', "$out.c"], ['data.tar.gz', "$out.d"]) {
    my ($n, $p) = @$_; my $b = "2.0\n"; if ($p) { open my $f, '<:raw', $p or die; local $/; $b = <$f>; unlink $p }
    print $o pack('A16 A12 A6 A6 A8 A10 a2', $n, $date, 0, 0, '100644', length $b, "`\n"), $b, length($b) % 2 ? "\n" : '';
  }
}
else { die "pack: no $what\n" }

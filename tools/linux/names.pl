#!/usr/bin/perl
# Values of the process have a name, and two of the same name are one place in memory, whatever their types: what one
# writes, the other reads as garbage. Stops when the Blood in the folder $ARGV[0] (a staged package `host`) gives a
# name twice: gtk.fixed, gtk.table, gtk.buffer and gtk.first. Names made at run time ("…$x") are not checked.
use strict; use warnings; use File::Find;
my $dir = shift // '.';
my (%at, $bad);
find(sub {
  return unless /\.blood$/;
  my $file = $File::Find::name;
  open my $f, '<', $_ or return;
  while (my $line = <$f>) {
    next if $line =~ m{^\s*//};
    while ($line =~ /\bgtk\.(fixed|table|buffer|first)\("([^"\$]+)"\)/g) {
      my ($kind, $name) = ($1, $2);
      (my $where = "$file:$.") =~ s{^\Q$dir\E/?}{};
      if (exists $at{$name} && $at{$name} ne $where) { print STDERR "vein: the value \"$name\" is named twice: $at{$name} and $where\n"; $bad = 1 }
      $at{$name} //= $where;
    }
  }
}, $dir);
exit($bad ? 1 : 0);

# PART IN OUT: code of Blood's for `vein dev --windows`, where the app's code comes anew in a .dll and shares one runtime,
# the program's: its heap begins at `__blood_rt_root` and its thread variables are the program's own.
#   code  a file of the app's code, for the program and for a .dll: it takes the runtime's variables from the program
#   rt    the runtime in the program, with a function for each thread variable that says where that is. No image can
#         reach those of another by itself.
#   own   what a .dll keeps of the runtime itself: its constant texts
use strict; use warnings;
my ($part, $from, $to) = @ARGV;
open my $in, "<", $from or die "$from: $!\n"; my @lines = <$in>; close $in;
open my $out, ">", $to or die "$to: $!\n";
my $where = qr/call ptr \@llvm\.threadlocal\.address\.p0\(ptr \@(\w+)\)/;
if ($part eq "code") {
  my %threads;
  for (@lines) {
    if (/^\@(\w+) = external .*\bthread_local\b/) { $threads{$1} = 1; $_ = ""; next }
    s/^(\@(__blood_\w+) = external )(?:hidden |dso_local )*(global )/$1dllimport $3/ if !/^\@__blood_buf_empty /;
    s/$where/call ptr \@vein_at_$1()/;
  }
  my $all = join "", @lines;
  for my $t (sort keys %threads) { die "$from uses the thread variable $t in a way tools/windows/shared.pl does not know\n" if $all =~ /\@\Q$t\E\b/ }
  $all .= "declare ptr \@vein_at_$_() nounwind memory(none)\n" for sort keys %threads;
  print $out $all;
} elsif ($part eq "rt") {
  print $out @lines;
  for (@lines) { print $out "define ptr \@vein_at_$1() nounwind memory(none) {\n  %at = call ptr \@llvm.threadlocal.address.p0(ptr \@$1)\n  ret ptr %at\n}\n" if /^\@(\w+) = (?:hidden |dso_local )*thread_local / }
} elsif ($part eq "own") {
  for (@lines) { print $out $_ if /^(target |%\S+ = type |\@__blood_buf_empty )/ || /^\@\S+ = (?!private).*\bconstant\b/ }
} else { die "no part $part\n" }
close $out or die "$to: $!\n";

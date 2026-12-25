# IN OUT: a file of the host's Blood as LLVM code, made ready to stand beside the app's in one program. Each has a runtime of
# its own with the same names, so all that is Blood's here gets a `host.` before its name. What C++ and Windows call keeps
# its own. And:
#   - A trap ends the app with a line in its log and a crash report (host/win/core/blood.cpp). As Blood has it, an export would
#     answer zeros and a callback would end the app without a word.
#   - A callback that captures something is refused: Windows calls it when what it captured is gone, or on another thread.
#   - An export that takes a struct without `move` is refused: Blood would take the struct's address there, and C++ gives the struct.
#   - The few functions that win/rt.blood and the generated `..._on` name and Blood cannot write are added.
use strict; use warnings;
my ($from, $to) = @ARGV;
open my $in, "<", $from or die "$from: $!\n"; my @lines = <$in>; close $in;
my $runtime = grep { /^define private void \@__blood_trap_common_lib\(/ } @lines;
my $theirs = qr/(?:__blood|__b2_|blood|qfnthunk|qconst_|\.)/; # how names of Blood's own begin

my (@captured, $in_callback, @wrong); my ($jumps, $told) = (0, 0);
for (@lines) {
  # In a constant text nothing is a name.
  s/(c"[^"]*")|([\@\$]"?)(?=$theirs)/$1 \/\/ "$2host."/ge;
  s/([:=])(?=$theirs)/$1host./g if m{^!\d+ = !\{!"/alternatename:};
  if (/^define|^\@/) {
    my $mine = s/\bdllexport //;
    if ($mine && /\@(\w+)\((.*)\)/) { my ($name, $takes) = ($1, $2); push @wrong, [$name, $1 + 1] while $takes =~ /\bptr readonly %p(\d+)\b(?!_)/g }
    # A definition that others could see, with a name that may be the app's as well.
    die "$from defines $1, which tools/windows/host.pl does not know\n"
      if !$mine && !/^(?:define|\@\S+ =) (?:private|internal|available_externally|external)\b/ && /^(?:define[^\@]*)?\@"?((?!host\.)[^\s("]+)/;
    if (/^define/) { $in_callback = /\@"?host\.__blood_cb_blood\$(?!std[_.])[^_]*_([\w.]+?)(?:_[0-9a-f]{8,})?\$/ ? $1 : "" }
  }
  if ($in_callback && /call void \@host\.__blood_trap_callback_off_thread\(/) { push @captured, $in_callback; $in_callback = "" }
  if ($runtime) {
    # Every trap takes the way of one in an export, which writes down what happened, and stops at its end.
    s/^\s*br i1 %fatal, label %die, label %check_jmp$/br label %check_jmp/;
    s/^br i1 %caught, label %jump, label %die$/br label %jump/ and $jumps++;
    s/^call void \@host\.__blood_export_unwind\(ptr %jp\)$/call void \@VeinTrapped(ptr %err)/ and $told++;
  }
  if (/^declare void \@vein_slot_(\d+)\((.*?)\)/) { # OBJECT CODE: the code is method N of the table
    die "$from: vein_slot_$1 has other arguments than an object and a function\n" if $2 ne "i64, ptr";
    $_ = "define internal void \@vein_slot_$1(i64 %o, ptr %code) alwaysinline nounwind {\n  %p = inttoptr i64 %o to ptr\n  %table = load ptr, ptr %p\n"
      . "  %slot = getelementptr ptr, ptr %table, i64 $1\n  store ptr %code, ptr %slot\n  ret void\n}\n";
  }
  $_ = "define internal i64 \@vein_add(i64 %at, i64 %by) alwaysinline nounwind {\n  %p = inttoptr i64 %at to ptr\n  %old = atomicrmw add ptr %p, i64 %by seq_cst\n"
    . "  %new = add i64 %old, %by\n  ret i64 %new\n}\n" if /^declare i64 \@vein_add\(i64, i64\)/;
  $_ = "define internal void \@vein_fence() alwaysinline nounwind {\n  fence seq_cst\n  ret void\n}\n" if /^declare void \@vein_fence\(\)/;
}
for (@wrong) {
  my ($name, $n) = @$_;
  my ($at) = `grep -rnF '\@export("$name")' host/win --include='*.blood'` =~ /^([^:]+:\d+):/;
  print STDERR $at // $from, ": `$name` takes a struct as its argument $n without `move`, and would get an address\n";
}
if (@captured || @wrong) {
  # host.win.drop.drop.watch is `watch` in host/win/drop/drop.blood.
  for (@captured) {
    my ($file, $name) = /^(.*?)\.((?:[A-Z]\w*\.)?\w+)$/ ? ($1 =~ tr{.}{/}r . ".blood", $2) : ("", $_);
    my $line = "";
    if (open my $f, "<", $file) { while (<$f>) { if (/\bfn \Q$name\E\b/) { $line = ":$."; last } } } else { $file = $_ }
    print STDERR "$file$line: a function for Windows in `$name` captures something. Put it in a state; see docs/windows-blood-host.md\n";
  }
  exit 1;
}
if ($runtime) {
  $jumps == 3 && $told == 3 or die "Blood's runtime does not trap as tools/windows/host.pl knows it\n";
  push @lines, "declare void \@VeinTrapped(ptr) noreturn nounwind\n",
    "\@vein_ground = global [64 x i8] zeroinitializer, align 16\n",
    # Only here, and so never inlined: it is called with a function, and with a list, which is an address and a length.
    "define i64 \@vein_function(i64 %p) nounwind {\n  ret i64 %p\n}\n";
}
open my $out, ">", $to or die "$to: $!\n"; print $out @lines; close $out or die "$to: $!\n";

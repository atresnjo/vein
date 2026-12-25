# The Mac's end of `vein dev`, `vein script` and `vein check` with --windows. The other end is the development build of the
# app itself, started on a Windows machine (host/win/core/use/dev_link.blood): it connects to here, fetches what was built, runs it, and
# says what became of it. What goes over the network is signed with a secret that only this build and its copy have, but not
# encrypted.
#
#   file KEY BUNDLE               writes BUNDLE/dev, where a copy of the app finds this Mac. KEY has the port and the secret,
#                                 and is made when it is not there.
#   serve KEY LIVE EXE            for `vein dev`: takes the words in LIVE/say, answers in LIVE/did
#   run KEY BUNDLE EXE SCRIPT     has the app do a script, prints its log and ends as it ended
use strict; use warnings;
use Digest::SHA qw(sha256_hex hmac_sha256); use File::Find; use IO::Select; use IO::Socket::INET; use POSIX (); use Socket qw(IPPROTO_TCP TCP_NODELAY);
use Time::HiRes qw(time sleep);
my ($what, $key, @rest) = @ARGV;
$| = 1;
$SIG{PIPE} = "IGNORE";
sub whole { my $f = shift; open my $in, "<:raw", $f or return; local $/; my $s = <$in>; $s // "" }
sub fail { print STDERR "vein: @_\n"; exit 1 }

if ($what eq "file") {
  my $bundle = shift @rest;
  if (!-s $key) {
    open my $r, "<:raw", "/dev/urandom" or die; read $r, my $bytes, 34; close $r;
    my $port = 49152 + unpack("n", substr $bytes, 32) % 16000;
    my $mask = umask 077; open my $k, ">", $key or die "$key: $!\n"; print $k "$port ", unpack("H*", substr $bytes, 0, 32), "\n"; close $k; umask $mask;
  }
  my ($port, $secret) = split " ", whole($key);
  my @at = split " ", $ENV{VEIN_DEV_HOST} // "";
  if (!@at) {
    # The addresses it has now, then its name, which stays when they change.
    @at = grep { !/^(127\.|169\.254\.)/ } `/sbin/ifconfig` =~ /^\s+inet (\d+\.\d+\.\d+\.\d+)/mg;
    my $name = `/usr/sbin/scutil --get LocalHostName 2>/dev/null` // ""; chomp $name; push @at, "$name.local" if $name ne "";
  }
  my $new = join "", "port=$port\nsecret=$secret\n", map { "at=$_\n" } @at;
  if ((whole("$bundle/dev") // "") ne $new) {
    my $mask = umask 077; open my $o, ">", "$bundle/dev" or die "$bundle/dev: $!\n"; print $o $new; close $o; umask $mask;
  }
  exit;
}

my ($port, $secret) = split " ", whole($key) // fail("no $key");
my $near = ($ENV{VEIN_DEV_HOST} // "") =~ /^(127\.0\.0\.1|localhost)$/; # through a tunnel
my $door = IO::Socket::INET->new(LocalAddr => $near ? "127.0.0.1" : "0.0.0.0", LocalPort => $port, Listen => 8, ReuseAddr => 1)
  or fail("port $port of this Mac is taken ($!); is another vein at work on this app? Else remove $key");
$door->blocking(0);

# ---- Lines. One that has not proven that it knows the secret is only a guest.

my (@guests, $line);
sub random16 { open my $r, "<:raw", "/dev/urandom" or die; read $r, my $b, 16; $b }
sub same { my ($a, $b) = @_; return 0 if length $a != length $b; my $x = $a ^ $b; $x !~ /[^\0]/ }
sub push_out { my $l = shift; while (length $l->{out}) { my $n = syswrite $l->{s}, $l->{out}, 262144; if (!defined $n) { return if $!{EAGAIN} || $!{EWOULDBLOCK}; $l->{gone} = 1; return } substr($l->{out}, 0, $n, "") } }
sub speak { # LETTER REST
  my $body = join "", @_;
  return if !$line;
  $line->{out} .= pack("V", length $body) . hmac_sha256("m" . pack("Q<", $line->{sent}++) . $body, $line->{key}) . $body;
  push_out($line);
}
sub take { my ($l, $n) = @_; length $l->{in} >= $n ? substr($l->{in}, 0, $n, "") : undef }
sub greet {
  my $l = shift;
  if (!$l->{theirs}) {
    defined(my $hello = take($l, 24)) or return;
    if (substr($hello, 0, 8) ne "VEINDEV1") { $l->{gone} = 1; return }
    $l->{theirs} = substr $hello, 8; $l->{mine} = random16();
    $l->{out} .= $l->{mine} . hmac_sha256("mac$l->{theirs}$l->{mine}", $secret);
    push_out($l);
  }
  defined(my $proof = take($l, 32)) or return;
  if (!same($proof, hmac_sha256("pc$l->{theirs}$l->{mine}", $secret))) { $l->{gone} = 1; return }
  $l->{key} = hmac_sha256("key$l->{theirs}$l->{mine}", $secret); $l->{sent} = $l->{taken} = 0;
  # The newest one counts: the one before it may be on a machine that sleeps.
  if ($line) { speak("B"); close $line->{s} }
  $line = $l;
  @guests = grep { $_ != $l } @guests;
}

# ---- What there is to run

my ($exe, $bundle, %extra, @env, $order, $id, %of, $once);
my (%sums);
sub sum { my $f = shift; my @s = stat $f or return; my $at = "$s[9] $s[7] $s[1]"; return $sums{$f}[1] if $sums{$f} && $sums{$f}[0] eq $at; my $sum = sha256_hex(whole($f) // return); $sums{$f} = [$at, $sum]; $sum }
sub plan { # reads the bundle as it is now
  my %files = %extra;
  find({ no_chdir => 1, wanted => sub { $files{substr $_, 1 + length $bundle} = $_ if -f && $_ ne "$bundle/dev" } }, $bundle);
  %of = ();
  $order = join "", "exe $exe\n", ($once ? "once\n" : ()), map({ "env $_\n" } @env);
  for my $to (sort keys %files) { my $sum = sum($files{$to}) or next; $of{$sum} = $files{$to}; $order .= "file $sum $to\n" }
  $id = sha256_hex($order);
}
sub order { plan(); speak("R", "id $id\n$order") }
sub give { # FILE: its pieces; answers its sum
  my $bytes = whole(shift) // return; my $sum = sha256_hex($bytes);
  for (my $at = 0;;) { my $n = length($bytes) - $at; my $last = $n <= 1 << 20; $n = 1 << 20 if !$last; speak("D", $sum, $last ? "e" : "m", substr $bytes, $at, $n); last if $last; $at += $n }
  $sum
}

# One turn of the network: calls HEARD with each letter and what follows it.
sub turn {
  my ($heard, $gone) = @_;
  my @all = (@guests, $line ? $line : ());
  my %by = map { fileno($_->{s}) => $_ } @all;
  my ($read, $write) = (IO::Select->new($door, map { $_->{s} } @all), IO::Select->new(map { $_->{s} } grep { length $_->{out} } @all));
  my ($can, $may) = IO::Select->select($read, $write->count ? $write : undef, undef, 0.05);
  push_out($by{fileno $_}) for grep { $by{fileno $_ // -1} } @{$may // []};
  for my $s (@{$can // []}) {
    if ($s == $door) {
      my $new = $door->accept or next;
      if (@guests > 15) { close $new; next }
      $new->blocking(0); setsockopt $new, IPPROTO_TCP, TCP_NODELAY, 1; setsockopt $new, Socket::SOL_SOCKET, Socket::SO_KEEPALIVE, 1;
      push @guests, { s => $new, in => "", out => "", since => time };
      next;
    }
    my $l = $by{fileno($s) // -1} or next;
    my $n = sysread $s, $l->{in}, 1 << 20, length $l->{in};
    $l->{gone} = 1 if defined $n ? !$n : !($!{EAGAIN} || $!{EWOULDBLOCK});
    if (!$l->{key}) { greet($l) }
    while ($l->{key} && $line && $l == $line && length $l->{in} >= 36) {
      my $length = unpack "V", $l->{in};
      if ($length < 1 || $length > 4 << 20) { $l->{gone} = 1; last }
      last if length $l->{in} < 36 + $length;
      my (undef, $sum, $body) = (take($l, 4), take($l, 32), take($l, $length));
      if (!same($sum, hmac_sha256("p" . pack("Q<", $l->{taken}++) . $body, $l->{key}))) { $l->{gone} = 1; last }
      $heard->(substr($body, 0, 1), substr($body, 1));
    }
  }
  for (grep { $_->{gone} || time - $_->{since} > 5 } @guests) { close $_->{s}; $_->{gone} = 1 }
  @guests = grep { !$_->{gone} } @guests;
  if ($line && $line->{gone}) { close $line->{s}; undef $line; $gone->() if $gone }
}
sub bye { speak("B"); my $end = time + 1; while ($line && length $line->{out} && time < $end) { push_out($line); last if $line->{gone}; sleep 0.02 } }
sub wanted { my $moved; for my $sum (split /\n/, shift) { my $got = $of{$sum} && give($of{$sum}); $moved = 1 if ($got // "") ne $sum } order() if $moved }
my $begun = time; my $helped;
sub help { # until somebody comes
  return if $helped || $line || time - $begun < 4;
  $helped = 1;
  my $folder = $bundle // return;
  if (my $run = $ENV{VEIN_WINDOWS_RUN}) { if (!fork) { open STDIN, "<", "/dev/null"; exec $run, $folder, $exe or POSIX::_exit(1) } return }
  print STDERR "Waiting for Windows: copy $folder to the Windows machine and start $exe there. Once is enough: it fetches every later build by itself.\n";
}

if ($what eq "serve") {
  my $live; ($live, $exe) = @rest;
  my ($last, $loads, $alive, @did) = ("", 0, 0);
  @env = ("VEIN_RUN=1", map({ "$_=$ENV{$_}" } grep { defined $ENV{$_} } qw(VEIN_FPS VEIN_APPEARANCE VEIN_NOW_MS VEIN_SIZE)));
  my $done; $SIG{TERM} = $SIG{INT} = $SIG{HUP} = sub { $done = 1 };
  $SIG{CHLD} = "IGNORE";
  my $heard = sub {
    my ($w, $rest) = @_;
    if ($w eq "H") {
      return if !$bundle;
      if ($rest eq ($id // "")) { $alive = 1 } elsif ($loads) { push @did, "restart Windows was away" } else { order() }
    } elsif ($w eq "W") { wanted($rest) }
    elsif ($w eq "S") { $alive = 1; print "$exe is running on Windows\n" }
    elsif ($w eq "O") { print STDERR $rest }
    elsif ($w eq "A") { push @did, $rest }
    elsif ($w eq "E" || $w eq "X") { push @did, "gone " . ($w eq "E" ? $rest > 255 ? sprintf "0x%08X", $rest : $rest : $rest) if $alive || $w eq "X"; $alive = 0 }
  };
  my $gone = sub { $alive = 0; print STDERR "Windows went away; the app comes back when it does\n" };
  while (!$done) {
    turn($heard, $gone);
    help();
    my $said = whole("$live/say") // "";
    if ($said ne $last && $said =~ /\n/) {
      $last = $said;
      my ($word, $rest) = split /\n/, $said, 2;
      if ($word eq "run") { (undef, $bundle) = split /\n/, $rest; ($loads, $alive, @did) = (0, 0); unlink "$live/did"; if ($line) { order() } else { plan() } }
      elsif (!$line || !$alive) { push @did, "restart it was not running" if $word ne "error" }
      elsif ($word eq "error") { speak("L", $said) }
      else { $loads++; if (my $sum = give($rest)) { speak("L", "$word\n$sum") } else { push @did, "restart $rest is gone" } }
    }
    if (@did && !-e "$live/did") { open my $o, ">", "$live/did.new" or last; print $o shift @did; close $o; rename "$live/did.new", "$live/did" }
  }
  bye();
} elsif ($what eq "run") {
  ($bundle, $exe, my $script) = @rest; $once = 1;
  # What it reads and writes lies on this Mac: the app gets copies and leaves its own in the folder `out`.
  my ($n, %out, $text) = (0);
  for (split /\n/, whole($script) // fail("no script at $script")) {
    if (/^(ax|shot|stats|runs|clip)\s+(\S.*)$/) { $out{++$n} = $2; $_ = "$1 out\\$n" }
    elsif (/^(setclip\s+\S+)\s+(\S.*)$/) { $extra{"in/" . ++$n} = $2; $_ = "$1 in\\$n" }
    $text .= "$_\n";
  }
  my $copy = "$bundle/../script.$$"; open my $o, ">", $copy or fail("$copy: $!"); print $o $text // ""; close $o;
  $extra{"in/script"} = $copy; END { unlink $copy if defined $copy }
  @env = ("VEIN_RUN=1", "VEIN_SCRIPT=in\\script", map({ "$_=$ENV{$_}" } grep { defined $ENV{$_} } qw(VEIN_DATA VEIN_APPEARANCE VEIN_NOW_MS VEIN_SIZE)));
  $SIG{TERM} = $SIG{INT} = $SIG{HUP} = sub { bye(); exit 143 };
  my ($code, $started, $said, %part);
  my $heard = sub {
    my ($w, $rest) = @_;
    if ($w eq "H") { order() }
    elsif ($w eq "W") { wanted($rest) }
    elsif ($w eq "S") { $started = 1 }
    elsif ($w eq "O") { print $rest }
    elsif ($w eq "A" && $rest =~ /^restart (.*)/s) { print "vein: $1\n"; $code = 1 }
    elsif ($w eq "G" && $rest =~ /^(\d+)\n([me])/) {
      my $k = $1; my $last = $2 eq "e"; $part{$k} .= substr $rest, length($k) + 2;
      if ($last && defined $out{$k}) { open my $f, ">:raw", $out{$k} or print "vein: $out{$k}: $!\n"; if ($f) { print $f $part{$k}; close $f } delete $part{$k} }
    } elsif ($w eq "X") { print "vein: $rest\n"; $code = 1 }
    elsif ($w eq "E") { $code = $rest > 255 ? 255 : $rest; printf "vein: it ended with 0x%08X\n", $rest if $rest > 255 }
  };
  my $gone = sub { if ($started) { print "vein: the connection to Windows ended\n"; $code = 1 } };
  while (!defined $code) {
    turn($heard, $gone);
    help();
    # For `vein check`, which else takes the wait for a page that hangs.
    if (!$started && time - ($said // 0) > 5) { $said = time; print "step | (start) | waiting for Windows\n" if $ENV{VEIN_STEPS} }
    if (!$started && time - $begun > ($ENV{VEIN_WINDOWS_WAIT} || 300)) { print "vein: no Windows machine came to run it\n"; $code = 1 }
  }
  bye();
  exit $code;
} else { die "no $what\n" }

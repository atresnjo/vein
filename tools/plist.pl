# Property lists, for bin/vein.
#   plist.pl add FILE MORE        puts what MORE says into FILE: dictionaries join, a list gets longer, anything else is replaced
#   plist.pl names FILE           what the App ID of a program with the rights in FILE needs, in the words of developer.apple.com
#   plist.pl lacks FILE RIGHTS    which of the rights in FILE a profile with RIGHTS does not give, in the same words
use strict; use warnings; use JSON::PP;

sub get { my $f = shift; open my $h, "-|", "plutil", "-convert", "json", "-o", "-", $f or die; local $/; my $t = <$h>; close $h or die "vein: $f is no property list that can be read\n"; JSON::PP->new->decode($t) }
sub join_in {
  my ($a, $b) = @_;
  if (ref $a eq "HASH" && ref $b eq "HASH") { $a->{$_} = exists $a->{$_} ? join_in($a->{$_}, $b->{$_}) : $b->{$_} for keys %$b; return $a }
  if (ref $a eq "ARRAY" && ref $b eq "ARRAY") { return [@$a, @$b] }
  $b
}
# Every program has these, and bin/vein puts them in.
my %own = map { $_ => 1 } "application-identifier", "com.apple.developer.team-identifier", "get-task-allow";
my %name = (
  "aps-environment" => "Push Notifications", "com.apple.security.application-groups" => "App Groups", "com.apple.developer.family-controls" => "Family Controls",
  "com.apple.developer.usernotifications.time-sensitive" => "Time Sensitive Notifications", "com.apple.developer.associated-domains" => "Associated Domains",
  "keychain-access-groups" => "Keychain Sharing", "com.apple.developer.healthkit" => "HealthKit", "com.apple.developer.siri" => "Siri",
  "com.apple.developer.networking.networkextension" => "Network Extensions", "com.apple.developer.applesignin" => "Sign In with Apple",
);
sub said { my ($k, $v) = @_; ($name{$k} // $k) . (ref $v eq "ARRAY" && @$v ? " (" . join(", ", @$v) . ")" : "") }
sub same { my ($want, $has) = @_; $has =~ /^(.*)\*$/s ? index($want, $1) == 0 : $want eq $has }

my ($what, $file, $more) = @ARGV;
my $all = get($file);
if ($what eq "add") {
  open my $h, "|-", "plutil", "-convert", "xml1", "-o", $file, "-" or die;
  print $h JSON::PP->new->canonical->encode(join_in($all, get($more))); close $h or exit 1;
} elsif ($what eq "names") {
  print join(", ", map { said($_, $all->{$_}) } grep { !$own{$_} } sort keys %$all), "\n";
} elsif ($what eq "lacks") {
  my $has = get($more); my @no;
  for my $k (grep { !$own{$_} } sort keys %$all) {
    if (!exists $has->{$k}) { push @no, said($k, $all->{$k}); next }
    my @has = ref $has->{$k} eq "ARRAY" ? @{$has->{$k}} : ($has->{$k});
    my @miss = grep { my $w = $_; !ref $w && !grep { !ref && same("$w", "$_") } @has } ref $all->{$k} eq "ARRAY" ? @{$all->{$k}} : ($all->{$k});
    push @no, said($k, \@miss) if @miss;
  }
  print join(", ", @no), "\n" if @no;
}

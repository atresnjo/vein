# What tools/windows/bind runs for one processor: perl bind.pl arm64|x64 FOLDER LINKED. Reads what clang says of the headers in
# win/api/list, and writes the declarations to FOLDER. LINKED has the libraries that are linked anyway.
#
# There are two passes with the same steps: the host's own headers, which say what they need of Windows', then Windows'. A
# pass has clang print all it read, looks up the names of the list and what those need, asks clang for the values, the
# offsets and the tables, and writes.
#
# An interface between Blood and Blood is a trait instead: `pub trait FooCalls { … }` in any file of host/win, with `// id GUID` right
# above it. No header is read for it, and what is written is the same.
use strict; use warnings; use Cwd "abs_path"; use Digest::SHA "sha1_hex"; use Storable;
my ($arch, $out, $linked) = @ARGV;
my $cc = "tools/windows/cc --$arch";
my @errors;
sub bad { push @errors, $_[0] }
sub finish { return unless @errors; my %s; print "bind: $_\n" for grep { !$s{$_}++ } @errors; exit 1 }

# ---- What an earlier run found
#
# Clang and the reading of what it says take most of the time, so build/bind keeps what comes of it: of Microsoft's headers, of
# the host's, and of everything. The name has a hash of all that it is made from.
my $tools = join '', map { file($_) } map({ "tools/windows/$_" } qw(bind.pl cc env.sh setup)), glob "$ENV{WINSDK}/*/version*";
sub file { my $n = shift; local $/; open my $h, '<', $n or return ''; "$n\n" . <$h> }
sub kept { my ($n, $from, $make) = @_;
  my $to = "build/bind/$arch-$n-"; my $f = $to . sha1_hex($ENV{WINSDK}, abs_path($ENV{CLANG}), $tools, $from);
  if (-f $f) { my $v = eval { retrieve($f) }; return $v if $v }
  my $v = $make->($f);
  unlink grep { !/^\Q$f\E/ } glob "$to*";
  store($v, "$f.$$") && rename "$f.$$", $f;
  $v
}

# ---- The list

my (%list, $pass, $lib);
my %address; # arguments that the list wants as an address

$list{$_} = { include => [], define => [], want => [] } for qw(win host);
$pass = 'win';
open my $f, '<', 'win/api/list' or die "bind: no win/api/list\n";
while (<$f>) {
  s/#.*//; next unless /\S/;
  my $at = "win/api/list:$.";
  if (/^\[(.*)\]\s*$/) { ($pass, $lib) = $1 eq 'host' ? ('host', '') : ('win', $1); next }
  if (/^(include|define)\s+(.*?)\s*$/) { push @{$list{$pass}{$1}}, $1 eq 'define' ? $2 : split ' ', $2; next }
  my ($dll, @names) = ('', split ' ');
  if ($names[0] =~ s/^\?//) { $dll = pop @names; shift @names if $names[0] eq '' }
  for (@names) {
    /^(\+?)([\w:]+?)(?:\(([\w,.:]+)\))?(?::([iuf]\d\d))?$/ or do { bad("$at: what is `$_`?"); next };
    my $w = { name => $2, made => $1, as => $4, dll => $dll, lib => $lib, at => $at }; my @in = split /,/, $3 // '';
    $w->{parts} = [grep { !/:/ } @in]; push @{$list{$pass}{want}}, $w;
    $address{"$w->{name}." . s/:u64$//r} = $at for grep { /:/ } @in;
  }
}
close $f;

# What there is by hand in the namespaces `win` and `host`, and the interfaces that Blood declares.
my (%by_hand, %hand, %traits); my $traits = '';
for my $file (glob('win/*.blood'), sort grep { !m{^host/win/api\.blood$} } split /\n/, `find host/win -name '*.blood'`) {
  my ($of, $in, $id) = ('', undef, undef);
  open my $h, '<', $file or die; while (<$h>) {
    if (/^namespace (\S+)/) { $of = $1; next }
    $by_hand{$of}{$1} = 1 if $of =~ /^(?:win|host)$/ && /^(?:\@\S+(?:\(.*?\))? )*pub (?:linear )?(?:struct|const|fn|extern service|service|trait|bundle|enum) (\w+)(?![\w.])/;
    if (m{^// id (\S+)$}) { $id = $1 }
    elsif (/^pub trait (\w+Calls) \{$/) { bad("$file:$.: $1 is declared twice") if $traits{$1}; bad("$file:$.: $1 belongs in the namespace of its file; `host.$1` is what bind makes of it") if $of eq 'host'; $in = $traits{$1} = { at => "$file:$.", id => $id, fn => [] }; $traits .= "$1 " . ($id // '') . "\n" }
    elsif ($in && /^\}/) { $in = undef }
    elsif ($in && m{^\s+fn (\w+)\((.*)\)(?: -> (\S+))?\s*(?://.*)?$}) { push @{$in->{fn}}, { name => $1, takes => $2, gives => $3 // '', at => "$file:$." }; $traits .= $_ }
    elsif ($in && !m{^\s*(?://.*)?$}) { bad("$file:$.: a method of an interface is one line, `fn name(a: u32, move p: host.Point) -> bool`") }
    $id = undef unless m{^// id };
  }
  close $h;
}
finish();
my %reserved = map { $_ => 1 } qw(move mut if match loop fn region recur priv const let test enum struct try provide self Self true false
  namespace break continue return for while else type in is pub trait impl use linear defer errdefer fail fails needs catch layer service extern view me);
sub nm { my $n = shift; $n =~ s/^_+(?=[a-zA-Z])//; $reserved{$n} ? "${n}_" : $n }

# ---- What clang read

my $T; # rec, fun, td, enum, econst, var, by name, of the pass
sub includes { my $p = shift; join '', map({ "#define $_\n" } @{$list{$p}{define}}), map { "#include <$_>\n" } $p eq 'host' ? map({ s{^host/win/}{}r } grep { -f } 'host/win/blood.h', glob 'host/win/*/blood.h') : @{$list{$p}{include}} }
sub put_file { my ($n, $t) = @_; open my $h, '>', "$out/$n" or die "bind: $n: $!\n"; print $h $t; close $h }
my %made_files; sub result { my ($n, $t) = @_; $made_files{$n} = $t }

my $pch = '';
my $LOC = qr{line:\d+:\d+|col:\d+|<invalid sloc>|(?:/|\.|host/|<scratch|<built|<command)[^,']+?:\d+:\d+};
sub read_headers {
  my $p = shift;
  $T = { rec => {}, fun => {}, td => {}, enum => {}, econst => {}, var => {}, alias => {} };
  # A macro's type is that of a variable made from it.
  my %seen;
  my $macros = "namespace vein_macro {\n" . join('', map { my $n = $_->{name}; $n =~ /::/ || $seen{$n}++ ? '' : "#ifdef $n\nauto k_$n = ($n);\n#endif\n" } @{$list{$p}{want}}) . "}\n";
  # Microsoft's are the same from run to run: they are read once, and are there compiled for what follows.
  $T = kept('headers', includes('win'), sub {
    my $to = shift; mkdir "build"; mkdir "build/bind"; unlink glob "build/bind/$arch-headers-*";
    open my $h, ">", "$to.h" or die "bind: $to.h: $!\n"; print $h "#define INITGUID\n#include <initguid.h>\n" . includes('win'); close $h;
    defined(my $pid = fork) or die; if (!$pid) { exec("$cc -w -O1 -x c++-header $to.h -o $to.pch") or exit 1 }
    read_dump("-x c++-header $to.h"); waitpid $pid, 0; $? == 0 or die "bind: clang could not keep the headers\n"; $T });
  ($pch) = map { "-include-pch $_" } glob "build/bind/$arch-headers-*.pch";
  # Beside the kept headers clang tells only what is new, and what of them that uses.
  if ($p eq 'host') { put_file("$p.cpp", includes($p) . $macros); read_dump("$pch -O1 $out/$p.cpp"); return }
  put_file("$p.cpp", $macros);
  open my $h, '-|', "$cc -w -O1 -fsyntax-only -fno-color-diagnostics $pch -Xclang -ast-dump -Xclang -ast-dump-filter=vein_macro::k_ $out/$p.cpp" or die;
  while (<$h>) { $T->{var}{$1} //= $2 if /^VarDecl .*? (k_\w+) '(.*?)'/ }
  close $h or finish_clang();
}
sub finish_clang { bad('clang refused what is above'); finish() }
sub read_dump {
  open my $h, '-|', "$cc -w -fsyntax-only -fno-color-diagnostics -Ihost -Ihost/win -Xclang -ast-dump $_[0]" or die;
  my @st = ([0, { kind => 'top' }]);
  my ($file, $line, $const, $field) = ('', 0); my @filled;
  while (<$h>) {
    # Most lines are of kinds that do not matter here, but may tell the file and the line of what comes after.
    next unless /(?:Decl|Attr|Stmt) 0x|line:|\/|value: Int|^[| `-]+(?:DefinitionData|TemplateArgument|public|private|protected) /;
    if (/^([| `-]+)DefinitionData (.*)/) { my $d = length($1) / 2; for (@st) { $_->[1]{pod} = 1 if $_->[0] == $d - 1 && $_->[1]{kind} eq "rec" && $2 =~ /\bpod\b/ } next }
    if (/value: Int (-?\d+)/) { if ($const) { $T->{neg}{$const->{enum}} = 1 if $1 < 0; $const->{value} //= $1 } elsif ($field) { $field->{bits} //= $1; $field = undef } next }
    if (/^([| `-]+)TemplateArgument (?:type|integral) '(.*?)'(?::'(.*)')?$/) { push @{$st[-1][1]{args}}, $3 // $2 if $st[-1][0] == length($1) / 2 - 1 && $st[-1][1]{args}; next }
    if (/^([| `-]+)(?:public|private|protected) (?=.*<)'.*?':'(.*)'$/ || /^([| `-]+)(?:public|private|protected) '(?:struct |class )?(.+?)'/) {
      my $d = length($1) / 2; pop @st while $st[-1][0] >= $d;
      push @{$st[-1][1]{bases}}, $2 if $st[-1][0] == $d - 1 && $st[-1][1]{kind} eq 'rec';
      next;
    }
    /^([| `-]+)([A-Z]\w+) (0x[0-9a-f]+) (?:(?:prev|parent|first) 0x[0-9a-f]+ )*<(.*)$/ or next;
    my ($d, $kind, $id, $rest) = (length($1) / 2, $2, $3, $4);
    my ($bf, $bl, $bc, $nc); # where it begins, and the column of its name
    my $ended;
    for my $n (0 .. 2) {
      $rest =~ s/^(?:, )?($LOC)// or last;
      my $l = $1;
      if ($l =~ /^col:(\d+)/) { ($bf, $bl, $bc) = ($file, $line, $1) unless $n }
      elsif ($l =~ /^line:(\d+):(\d+)/) { $line = $1; ($bf, $bl, $bc) = ($file, $line, $2) unless $n }
      elsif ($l =~ /^(.*):(\d+):(\d+)$/) { ($file, $line) = ($1, $2); ($bf, $bl, $bc) = ($file, $line, $3) unless $n }
      if ($ended) { ($nc) = $l =~ /:(\d+)$/; last }
      $ended = $rest =~ s{^> ?}{};
    }
    next unless $kind =~ /Decl$|^UuidAttr$|^MaxFieldAlignmentAttr$|^CompoundStmt$/;
    pop @st while $st[-1][0] >= $d;
    next unless $st[-1][0] == $d - 1;
    my $up = $st[-1][1];
    $rest =~ s/^ +//;
    if ($kind eq 'UuidAttr') { $up->{uuid} = lc $1 if $rest =~ /"\{?([-0-9a-fA-F]+)\}?"/; next }
    if ($kind eq 'MaxFieldAlignmentAttr') { $up->{pack} = $1 / 8 if $rest =~ /(\d+)$/; next }
    if ($kind eq 'CompoundStmt') { $up->{body} = 1; next }
    $const = $field = undef;
    my $n;
    if ($kind eq 'NamespaceDecl' || $kind eq 'LinkageSpecDecl') {
      $n = { kind => 'top', c => $kind eq 'LinkageSpecDecl' && $rest =~ /\bC$/ ? 1 : $up->{c}, ns => $up->{ns} };
      if ($kind eq 'NamespaceDecl') { $rest =~ /(\w+)(?: inline| nested)*$/ and $n->{ns} = ($up->{ns} // '') . "$1::" }
    } elsif ($kind eq 'ClassTemplateDecl') { $n = { kind => 'template', ns => $up->{ns} } if $file =~ m{/winrt/};
    } elsif ($kind eq 'CXXRecordDecl' || $kind eq 'ClassTemplateSpecializationDecl') {
      next if $rest =~ /^implicit / || $up->{kind} eq 'template' && $kind eq 'CXXRecordDecl';
      # WinRT's, as `IAsyncOperation<StorageFile*>`: a template that the headers fill in.
      if ($kind ne 'CXXRecordDecl') {
        next unless $file =~ m{/winrt/} && $rest =~ /\bstruct (I[A-Z]\w+) definition/;
        push @filled, $n = { kind => 'rec', is => 'struct', name => $1, args => [], td => {}, fields => [], methods => [], bases => [], def => 1, file => $file, ns => $up->{ns}, id => $id };
        push @st, [$d, $n]; next;
      }
      $rest =~ /\b(struct|class|union)(?: (\w+))?( definition)?$/ or next;
      my ($k, $name, $def) = ($1, $2, $3);
      if (defined $name && $name eq 'definition') { $name = undef; $def = 1 }
      $n = { kind => 'rec', is => $k, name => $name, fields => [], methods => [], bases => [], def => $def, file => $file, ns => $up->{ns}, id => $id };
      if ($up->{kind} eq 'rec') { $up->{inner} = $n; $n->{in} = $up }
      $up->{unnamed} = defined $name ? undef : $n if $def;
      if (defined $name) {
        my $old = $T->{rec}{$name};
        # One that is only named may have its GUID there.
        if (!$old || ($def && !$old->{def}) || ($def && length($old->{ns} // '') > length($n->{ns} // ''))) { $n->{uuid} = $old->{uuid} if $old && !$old->{def}; $T->{rec}{$name} = $n }
        elsif (!$def) { $n = $old }
        $T->{rec}{"$n->{ns}$name"} = $n if $n->{ns} && $def;
      }
    } elsif ($kind eq 'FieldDecl' && $up->{kind} eq 'rec') {
      $rest =~ /^(?:(?:implicit|referenced|mutable) )*(?:(\w+) )?'(.*?)'(?::'.*')?$/ or next;
      $n = { kind => 'field', name => $1, type => $2 };
      $n->{rec} = $up->{inner} if $2 =~ /\((?:anonymous|unnamed)/;
      push @{$up->{fields}}, $n;
      $field = $n;
    } elsif ($kind eq 'CXXMethodDecl' || $kind eq 'CXXDestructorDecl') {
      next unless $up->{kind} eq 'rec' && $rest =~ /^(?:(?:implicit|constexpr|used|referenced) )*(~?\w+) '(.*?)'(?::'.*?')?(.*)$/;
      my ($name, $type, $more) = ($1, $2, $3);
      $type =~ s/\b(\w+)\b/$up->{td}{$1} \/\/ $1/ge if $up->{td};
      $n = { kind => "fun", name => $name, type => $type, params => [], virtual => $more =~ m{\bvirtual\b} ? 1 : 0, of => $up };
      push @{$up->{methods}}, $n;
    } elsif ($kind eq 'FunctionDecl') {
      $rest =~ /^(?:(?:implicit|constexpr|used|referenced) )*(\w+) '(.*?)'(?::'.*?')?(.*)$/ or next;
      $n = { kind => 'fun', name => $1, type => $2, params => [], c => $up->{c}, file => $file };
      push @{$T->{fun}{$1}}, $n;
    } elsif ($kind eq 'ParmVarDecl' && $up->{kind} eq 'fun') {
      $rest =~ /^(?:(?:used|referenced|invalid) )*(?:(\w+) )?'(.*?)'(?::'(.*?)')?/ or next;
      my ($name, $type) = ($1, $2); my $td = $up->{of} ? $up->{of}{td} : undef;
      $type =~ s/\b(\w+)\b/$td->{$1} \/\/ $1/ge if $td;
      $n = { kind => 'param', name => $name, type => $type, at => !$nc || !$bf || $bf eq $file ? [$bf, $bl, $bc] : [$file, $line, $nc, 1] };
      push @{$up->{params}}, $n;
    } elsif ($kind eq 'EnumDecl') {
      $rest =~ /^(?:referenced )?(?:(class|struct) )?(?:(\w+) ?)?(?:'(.*?)')?/ or next;
      $n = { kind => 'enum', name => $2 // "at $file:$line", under => $3, consts => [], file => $file, scoped => $1, ns => $up->{ns} };
      $up->{unnamed} = defined $2 ? undef : $n;
      my $old = $T->{enum}{$n->{name}};
      $T->{enum}{$n->{name}} = $n unless $old && @{$old->{consts}} && length($old->{ns} // '') <= length($n->{ns} // '');
      $old = $T->{enum}{"$n->{ns}$n->{name}"} if $n->{ns}; $T->{enum}{"$n->{ns}$n->{name}"} = $n if $n->{ns} && !($old && @{$old->{consts}});
    } elsif ($kind eq 'EnumConstantDecl' && $up->{kind} eq 'enum') {
      $rest =~ /^(?:referenced )?(\w+) / or next;
      $n = $const = { kind => 'const', name => $1, enum => $up->{name}, scoped => $up->{scoped}, ns => $up->{ns} };
      push @{$up->{consts}}, $1;
      $T->{econst}{$1} //= $n unless $up->{scoped};
    } elsif ($kind eq 'TypedefDecl' || $kind eq 'TypeAliasDecl') {
      $rest =~ /^(?:(?:implicit|referenced) )*(\w+) '(.*?)'(?::'(.*)')?$/ or next;
      my ($name, $to) = ($1, $2); my $all = $3;
      if ($up->{kind} eq 'rec') { $up->{td}{$name} = $all // $to if $up->{td}; next }
      $to = $all if $all && $to =~ /</;
      # `typedef struct { … } X`: the struct before it, or the enum, is called X.
      if ($to =~ m{(?:^|[\s:])\Q$name\E$}) {
        my $r = $up->{unnamed};
        if ($r && $r->{kind} eq "rec" && !$T->{rec}{$name}) { $r->{name} = $name; $T->{rec}{$name} = $r }
        if ($r && $r->{kind} eq "enum" && !$T->{enum}{$name}) { $_->{enum} = $name for grep { $_ } map { $T->{econst}{$_} } @{$r->{consts}}; $T->{neg}{$name} = $T->{neg}{$r->{name}}; $r->{name} = $name; $T->{enum}{$name} = $r }
        next;
      }
      $T->{td}{$name} //= $to;
      push @{$T->{alias}{$1}}, $name if $to =~ /^(?:struct |union |class )?(\w+)$/;
    } elsif ($kind eq 'VarDecl') {
      $rest =~ /^(?:(?:used|referenced) )*(\w+) '(.*?)'/ or next;
      $T->{var}{$1} //= $2 if $up->{kind} eq 'top';
    }
    push @st, [$d, $n] if $n;
  }
  close $h or finish_clang();
  # A name that Windows has twice is with WinRT's the longer one: `SpeechRecognition_ISpeechRecognizer`.
  for my $all ($T->{rec}, $T->{enum}) {
    for my $full (sort grep { /^ABI::[\w:]+$/ } keys %$all) {
      my $n = $all->{$full}; my $other = $all->{$n->{name}};
      next if $n->{cpp} || !$other || $other == $n;
      for my $x ($n, ($other->{ns} // '') =~ /^ABI::/ ? $other : ()) { $x->{cpp} = "$x->{ns}$x->{name}"; $x->{ns} =~ /(\w+)::$/; $all->{"$1_$x->{name}"} = $x; delete $all->{$x->{name}} if $x == $other; $x->{name} = "$1_$x->{name}" }
    }
  }
  for my $n (@filled) {
    my $full = "$n->{name}<" . join(',', @{$n->{args}}) . '>';
    $n->{cpp} = "$n->{ns}$full"; $n->{name} = short($full); $T->{rec}{filled($full)} = $T->{rec}{$n->{name}} = $n;
  }
}
# The one spelling of a filled template, and its name in Blood: `IAsyncOperation_StorageFile`.
my %filled;
sub filled { my $s = shift; $filled{$s} //= unnamed($s) =~ s{\s+}{}gr =~ s{^(?:\w+::)+(?=\w+<)}{}r =~ s{,true>}{>}gr }
sub unnamed { # without typedefs
  my $s = shift =~ s{\b(?:enum|struct|class) }{}gr;
  $s =~ s{\b(?:\w+::)*(\w+)\b(?!::)}{my ($all, $n) = ($&, $1); my $to = $T->{td}{$n}; defined $to && $to !~ m(\b\Q$n\E\b) ? unnamed($to) : $all}ge; $s
}
my %simple = (unsignedint => 'UINT32', int => 'INT32', unsignedshort => 'UINT16', short => 'INT16', unsignedlonglong => 'UINT64', longlong => 'INT64', unsignedchar => 'BYTE', bool => 'boolean', HSTRING__ => 'HSTRING', _GUID => 'GUID');
sub short {
  my $s = filled(shift); $s =~ s/[*&]+$//; $s =~ /^(\w+)<(.*)>$/ or return $simple{$s} // ($T->{rec}{$s} // $T->{enum}{$s} // {})->{name} // $s =~ s/.*:://r;
  my ($n, $in, $deep, @a) = ($1, $2, 0, '');
  for my $c (split //, $in) { $deep++ if $c eq '<'; $deep-- if $c eq '>'; if ($c eq ',' && !$deep) { push @a, '' } else { $a[-1] .= $c } }
  $n eq 'AggregateType' ? short($a[0]) : join '_', $n, map { short($_) } @a
}
sub base { my $b = shift; $T->{rec}{$b =~ /</ ? filled($b) : $b} // $T->{rec}{$b =~ s/.*:://r} }

# What the header has before a parameter: `_In_opt_`, `/* [out] */`. Clang does not keep it.
my %lines;
sub notes {
  my $p = shift;
  my ($file, $line, $col, $name) = @{$p->{at}};
  return '' unless $file && -f $file;
  my $l = $lines{$file} //= do { open my $h, '<', $file or die "bind: $file: $!\n"; [<$h>] };
  my $s = join('', @{$l}[($line > 6 ? $line - 6 : 0) .. $line - 2]) . substr($l->[$line - 1], 0, $col - 1);
  $s =~ s/[ \t\r\n]+/ /g;
  # One that begins with a macro, as CONST, begins where that is written. There what is before the name is read, without the type.
  if ($name) { 1 while $s =~ s/(?:\s+|[*&<>:]|\b(?!_|IN\b|OUT\b)\w+)$// }
  my $all = '';
  while ($s =~ s/(\b_\w+(\((?:[^()]++|(?2))*\))?|\/\*(?:(?!\*\/).)*\*\/|\bCONST|\bconst|\bIN|\bOUT|\bTHIS_) *$//) { $all = "$1 $all" }
  $all
}
sub meaning {
  my $s = notes(shift);
  my $m = {};
  $m->{out} = $s =~ /_Out|\[(?:retval\]\[)?out\]|__RPC__(?:deref_)?(?:out|inout)|_COM_Outptr|_Inout|\bOUT\b/;
  $m->{in} = $s =~ /_In_|\bIN\b|_Inout|\[in\]|__RPC__in|_In_reads/;
  (my $o = $s) =~ s/deref_(\w+?)_?opt|_result_maybenull_|_maybenull_//g;
  $m->{opt} = $o =~ /opt\b|opt_|_Reserved_|_Pre_maybenull_/;
  $m->{unique} = $s =~ /\[unique\]/;
  $m->{many} = $s =~ /reads|writes|updates|ecount|_count|size_is/;
  $m->{many} = 0 if $s =~ m{_(?:reads|writes|updates)_(?:opt_)?\(1\)};
  $m->{bytes} = $s =~ /_bytes_|bcount/;
  $m->{ended} = $s =~ /_z_|_NLS_/;
  $m->{none} = $s !~ /\w/;
  $m
}

# ---- Types

my %num = (void => 'void', bool => 'bool', char => 'u8', 'signed char' => 'i8', 'unsigned char' => 'u8', short => 'i16', 'unsigned short' => 'u16', wchar_t => 'u16',
  char16_t => 'u16', char8_t => 'u8', int => 'i32', long => 'i32', 'unsigned int' => 'u32', 'unsigned long' => 'u32', 'long long' => 'i64', 'unsigned long long' => 'u64',
  __int64 => 'i64', 'unsigned __int64' => 'u64', float => 'f32', double => 'f64', uint64_t => 'u64', size_t => 'u64', __size_t => 'u64');
my %size = (bool => 1, u8 => 1, i8 => 1, u16 => 2, i16 => 2, u32 => 4, i32 => 4, f32 => 4, u64 => 8, i64 => 8, f64 => 8);

sub polymorphic { my $r = shift; return $r->{poly} if exists $r->{poly}; $r->{poly} = 0; $r->{poly} = (grep { $_->{virtual} } @{$r->{methods}}) || (grep { my $b = base($_); $b && polymorphic($b) } @{$r->{bases}}) ? 1 : 0 }
sub ty {
  my ($s, $first) = @_;
  $s =~ s/__attribute__\(\(.*?\)\)|\b(?:volatile|__unaligned|__restrict|noexcept)\b//g;
  $s =~ s/^\s+|\s+$//g;
  if ($s =~ /^([^\[(]*?)\s*\[(\d*)\]((?:\[\d+\])*)$/) { return { k => 'arr', n => $2, of => ty("$1$3") } }
  return { k => 'fn', s => $s } if $s =~ /\)$/ && $s !~ /\((?:anonymous|unnamed)[^()]*\)$/;
  if ($s =~ /^(.*?)\s*([*&]|&&)\s*(?:const)?$/) {
    my ($to, $ref) = ($1, $2 ne '*');
    my $t = ty($to);
    return $t if $t->{k} eq 'fn' && $to =~ /\)$/;
    return { k => 'ptr', to => $t, const => !!($to =~ /\*/ ? $to =~ /const$/ : $to =~ /\bconst\b/), ref => $ref };
  }
  $s =~ s/\bconst\b//g; $s =~ s/^\s*(?:struct|union|enum|class)\s+//; $s =~ s/^\s+|\s+$//g;
  return { k => 'num', b => $num{$s} } if $num{$s};
  if ($s =~ /</) { my $r = base($s); return $r ? { k => 'iface', name => $r->{name}, rec => $r } : { k => 'opaque', name => $s } }
  my $full = $s; $s =~ s/.*:://;
  my $name = $first // $s;
  my $r = $T->{rec}{$full} // $T->{rec}{"vein::$full"} // $T->{rec}{$s};
  if ($r && ($r->{def} || ($T->{td}{$s} // $s) =~ m{^(?:struct |union |class )?\Q$s\E$})) { return { k => $r->{def} ? polymorphic($r) ? 'iface' : 'struct' : 'opaque', name => $r->{name}, rec => $r } }
  if (my $e = $T->{enum}{$full} // $T->{enum}{$s}) {
    my $u = $e->{under} ? ty($e->{under})->{b} : 'i32';
    $u = 'u32' if $u eq 'i32' && !$T->{neg}{$s};
    return { k => 'num', b => $u, enum => $e->{name} };
  }
  if (my $d = $T->{td}{$s}) {
    return { k => "opaque", name => $s } if $d =~ m{(?:^|::|\s)\Q$s\E(?:<.*)?$};
    my $t = ty($d, $name);
    my $r;
    if ($t->{k} eq 'ptr' && ($s =~ /^H[A-Z]/ && ($t->{to}{b} // '') eq 'void' && !$t->{const} || ($t->{to}{name} // '') =~ /__$/ || $s =~ /^H[A-Z]/ && $t->{to}{k} eq 'opaque')) { $r = { k => 'handle', b => $s } }
    elsif ($t->{k} eq 'handle' && $s =~ /^[A-Z_\d]+$/) { $r = { %$t, b => $s } }
    else { $r = { %$t } }
    $r->{hr} = 1 if $s eq 'HRESULT';
    $r->{fnptr} = $s if $t->{k} eq 'fn';
    $r->{td} = $s;
    return $r;
  }
  { k => 'opaque', name => $s }
}
sub fn_type { # RETURN, ARGUMENTS
  my $s = shift;
  $s =~ s/\s*__attribute__\(\(.*?\)\)|\s*\bnoexcept\b//g;
  $s =~ /^(.*?)\s*(?:\(\*(?:const)?\)|\(&\))?\s*(\((?:[^()]++|(?2))*\))(?:\s*const)?$/ or return;
  my ($ret, $args) = ($1, substr($2, 1, -1));
  my @a; my ($deep, $one) = (0, '');
  for my $c (split //, $args) { $deep++ if $c =~ /[(<]/; $deep-- if $c =~ /[)>]/; if ($c eq ',' && !$deep) { push @a, $one; $one = '' } else { $one .= $c } }
  push @a, $one if $one =~ /\S/ && $one ne 'void';
  s/^\s+// for @a;
  ($ret, @a)
}

# ---- What is needed

my %pub;    # a struct's name in C to its name in Blood: the one of the list, else a D2D1_ or the first typedef
my (%need, @order, %full, %made, %parts, %outs, %ops, %from_win, @wide);
sub own { my $r = shift; $pass eq 'win' || ($r->{file} // '') =~ m{(?:^|/)host/win/} }
sub of_win { my $n = shift; $from_win{$n} = 1 unless $by_hand{win}{$n}; "win.$n" }
sub need { my ($k, $n, $v) = @_; push @order, [$k, $n, $v] unless exists $need{$k}{$n}; $need{$k}{$n} //= $v // 1 }
sub struct_name {
  my $r = shift; my $c = $r->{name};
  return $c =~ s/^Vein(?=[A-Z])//r if $pass eq 'host' && own($r);
  $pub{$c} //= do {
    my @a = @{$T->{alias}{$c} // []};
    push @a, map { @{$T->{alias}{$_} // []} } @a for 1 .. 2;
    my %s; @a = grep { !$s{$_}++ } @a;
    my ($best) = $c =~ m{^_?D[23]D} ? grep { m{^D2D1_} } @a : ();
    $best // ($c =~ /^(?:_|tag|D2D_)/ || !$T->{rec}{$c}{def} ? $a[0] // $c : $c)
  }
}
sub handle { my $n = shift; return of_win($n) if $pass eq 'host'; need('handle', $n) unless $hand{$n}; $n }
# An object of the host that Blood only passes on.
my %held; my %tables;
sub held { my $n = shift->{name} =~ s/^Vein//r; need('handle', $n) unless $hand{$n}; $n }
sub is_held { my $t = shift; $pass eq 'host' && ($t->{k} eq 'opaque' && $t->{rec} && own($t->{rec}) || ($t->{k} eq 'struct' || $t->{k} eq 'iface') && own($t->{rec}) && ($held{$t->{rec}{name}} || $t->{k} eq 'struct' && !plain($t->{rec}) || $t->{k} eq 'iface' && !com($t->{rec}))) }
sub iface {
  my $r = shift; my $n = $r->{name};
  return of_win($n) unless own($r);
  return $n if $hand{$n};
  need('iface', $n, $r); $n
}
sub struct {
  my $r = shift;
  return $pass eq 'host' ? 'win.GUID' : 'GUID' if $r->{name} eq '_GUID';
  my $n = struct_name($r);
  return of_win($n) unless own($r);
  need('struct', $n, $r) unless $hand{$n}; $n
}
sub bt { # the type as a value
  my $t = shift;
  return $t->{b} if $t->{k} eq 'num';
  return handle($t->{b}) if $t->{k} eq 'handle';
  return iface($t->{rec}) if $t->{k} eq 'iface';
  return struct($t->{rec}) if $t->{k} eq 'struct';
  if ($t->{k} eq 'arr') { return '[' . bt($t->{of}) . "; $t->{n}]" }
  return held($t->{to}{rec}) if $t->{k} eq "ptr" && is_held($t->{to});
  return iface($t->{to}{rec}) if $t->{k} eq "ptr" && $t->{to}{k} eq "iface";
  "u64"
}
sub zero {
  my $t = shift;
  return bt($t) . " { raw: 0 }" if $t->{k} eq "ptr" && bt($t) ne "u64";
  my $k = $t->{k};
  return $t->{b} eq 'bool' ? 'false' : $t->{b} =~ /^f/ ? '0.0' : '0' if $k eq 'num';
  return bt($t) . ' { raw: 0 }' if $k eq 'handle' || $k eq 'iface';
  return bt($t) . ' { a: 0, b: 0, c: 0, d: [0u8; 8] }' if $k eq 'struct' && is_guid($t);
  if ($k eq 'struct') { my $n = struct($t->{rec}); return "$n {}" }
  if ($k eq 'arr') { my $z = zero($t->{of}); my $b = bt($t->{of}); $z .= $b if $z =~ /^0/ && $b =~ /^[uif]\d+$/; return "[$z; $t->{n}]" }
  '0'
}
sub is_guid { my $t = shift; $t->{k} eq 'struct' && $t->{rec}{name} eq '_GUID' }
sub is_text { my $t = shift; $t->{k} eq 'num' && $t->{b} eq 'u16' }

# ARM64 passes a struct that is not plain C in other registers, and Blood knows only the plain.
sub whole { my ($t, $what) = @_; bad("$what: $t->{rec}{name} has default values or functions in C++, so it cannot cross by value; use a plain struct or its address") if $t->{k} eq "struct" && !$t->{rec}{pod} }

# The host's own functions, which are written for this: no pointer to a value is null, and a text is its address and a `uint64_t`.
sub host_types {
  my ($what, @types) = @_;
  my (@o, $skip);
  for my $i (0 .. $#types) {
    if ($skip) { $skip = 0; push @o, undef; next }
    my $t = ty($types[$i]);
    my $o;
    if ($t->{k} eq 'struct') { whole($t, $what); $o = 'move ' . bt($t) }
    elsif ($t->{k} eq 'fn') { my ($r, @a) = fn_type($t->{s}); my $x = ty($r); whole($x, $what); $o = '(' . join(', ', grep { defined } host_types($what, @a)) . ') -> ' . (($x->{b} // '') eq 'void' ? '()' : bt($x)) }
    elsif ($t->{k} eq 'ptr') {
      my $to = $t->{to};
      if ($to->{k} eq 'num' && $to->{b} ne 'void') {
        if ($t->{const}) { my $l = $i < $#types ? ty($types[$i + 1]) : {}; if (($l->{b} // '') eq 'u64' && $l->{k} eq 'num') { $o = "[$to->{b}]"; $skip = 1 } }
        else { $o = "mut $to->{b}" }
      }
      elsif (!is_held($to) && $to->{k} eq 'struct') { $o = ($t->{const} ? '' : 'mut ') . bt($to) }
      elsif ($to->{k} eq 'ptr' && $to->{to}{k} eq 'iface' || $to->{k} eq 'handle') { $o = 'mut ' . ($to->{k} eq 'handle' ? bt($to) : 'u64') }
    }
    push @o, $o // bt($t);
  }
  @o
}
sub host_plan {
  my ($what, $type, $params) = @_;
  my ($ret, @types) = fn_type($type);
  if (@types != @$params) { bad("$what takes any number of arguments; Blood cannot call it"); return }
  my @o = host_types($what, @types);
  my $r = ty($ret); whole($r, $what);
  my $c = { p => [], pre => [], post => [], what => $what, r => $r, ret => ($r->{b} // '') eq 'void' ? '' : bt($r) };
  $c->{none} = $c->{ret} ? zero($r) : undef;
  my %used;
  for my $i (0 .. $#o) {
    defined $o[$i] or next;
    my $n = nm($params->[$i]{name} // "a$i"); $n .= '_' while $used{$n}++;
    my ($how, $b) = $o[$i] =~ /^(mut |move )?(.*)$/;
    push @{$c->{p}}, { n => $n, o => $o[$i], in => $o[$i], w => ($how // '') eq 'mut ' ? "mut $n: $b" : "$n: $b", a => ($how // '') . $n };
  }
  $c
}

# An interface that a trait declares, as `read_dump` and `host_plan` would have made it of a header.
sub of_trait { # a type as the trait has it, by its name in `host`
  my ($b, $at) = @_;
  $b =~ s{(?<![\w.])((?:\w+\.)*)([A-Z]\w*)}{
    my ($in, $n) = ($1, $2);
    if ($in eq 'win.') { of_win($n) }
    elsif ($in ne 'host.') { bad("$at: write `host.$n` or `win.$n`, with the namespace"); $n }
    else {
      my ($r) = grep { $_ && own($_) } map { $T->{rec}{$_} } $n, "Vein$n";
      if ($hand{$n} || $traits{$n}) {} elsif ($r && is_held({ k => 'struct', rec => $r })) { held($r) } elsif ($r && plain($r)) { struct($r) } elsif ($r && polymorphic($r)) { iface($r) }
      else { bad("$at: there is no host.$n") }
      $n
    }
  }gex;
  $b
}
sub trait_iface {
  my $n = shift; my $d = $traits{$n};
  ($d->{id} // '') =~ /^[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}$/ or do { bad("$d->{at}: $n needs a line `// id GUID` right above it; `uuidgen` makes one, in small letters"); return };
  my $r = { kind => 'rec', is => 'struct', name => $n, def => 1, file => $d->{at}, uuid => $d->{id}, fields => [], methods => [], bases => ['IUnknown'], poly => 1, named => [] };
  $tables{$n} = [qw(QueryInterface AddRef Release)];
  for my $f (@{$d->{fn}}) {
    my $ret = of_trait($f->{gives}, $f->{at});
    my $c = { p => [], pre => [], post => [], what => "$n.$f->{name}", r => { k => 'num', b => $ret eq '' ? 'void' : $ret }, ret => $ret, none => $ret eq '' ? undef : $ret eq 'bool' ? 'false' : $ret =~ /^f/ ? '0.0' : $ret =~ /^[ui]\d/ ? '0' : "$ret { raw: 0 }" };
    bad("$f->{at}: a struct comes back through a `mut` argument") if $T->{rec}{$ret} && plain($T->{rec}{$ret});
    my ($deep, @in) = (0, ''); for my $x (split //, $f->{takes}) { $deep++ if $x =~ /[\[(<]/; $deep-- if $x =~ /[\])>]/; if ($x eq ',' && !$deep) { push @in, '' } else { $in[-1] .= $x } }
    for (grep { /\S/ } @in) {
      /^\s*(move |mut )?(\w+): (.+?)\s*$/ or do { bad("$f->{at}: what is `$_`?"); next };
      my ($how, $a, $b) = ($1 // '', $2, of_trait($3, $f->{at}));
      push @{$c->{p}}, { n => $a, o => "$how$b", in => "$how$b", w => $how eq 'mut ' ? "mut $a: $b" : "$a: $b", a => "$how$a" };
    }
    push @{$r->{named}}, { m => { name => $f->{name} }, key => $f->{name}, as => $f->{name}, of => $n, plan => $c };
    push @{$tables{$n}}, $f->{name};
  }
  $T->{rec}{$n} = $r;
}

# How a call is made: for each parameter the type in the wrapper (`w`), in the op (`o`), and what is passed (`a`).
my %told;
# What WinRT's methods write to is not marked in the headers, but is always the same: a pointer is for what comes out, and
# after `UINT32 fooLength` it is an array, which only methods that get or read fill.
sub by_custom {
  my ($p, $i, $what) = @_; my $t = $p->[$i]{t}; my $n = $p->[$i]{name} // '';
  return { none => 1 } if $t->{k} ne 'ptr' || $t->{to}{k} eq 'iface' || $t->{const};
  return { out => 1 } unless $i && $p->[$i - 1]{t}{k} eq 'num' && (($p->[$i - 1]{name} // '') eq "${n}Length" || $n eq 'value' && $p->[$i - 1]{name} =~ /^(?:capacity|count)$/);
  $t->{to}{k} ne 'num' ? { none => 1 } : $what =~ /\.(?:Get|Read)/ ? { many => 1, out => 1 } : { many => 1, in => 1 }
}
sub plan {
  my ($what, $type, $params, $com) = @_;
  return host_plan($what, $type, $params) if $pass eq 'host';
  my ($ret, @types) = fn_type($type);
  defined $ret or do { bad("$what: cannot read `$type`"); return };
  my @p = @$params;
  if (@types != @p) { bad("$what takes any number of arguments; Blood cannot call it"); return }
  my $c = { p => [], pre => [], post => [], what => $what };
  my $P = $pass eq 'host' ? 'win.' : '';
  my (@iid, @void);
  for my $i (0 .. $#p) {
    my $t = $p[$i]{t} = ty($p[$i]{type});
    push @iid, $i if $t->{k} eq 'ptr' && is_guid($t->{to}) && ($p[$i]{name} // '') =~ /iid/i;
    push @void, $i if $t->{k} eq 'ptr' && $t->{to}{k} eq 'ptr' && ($t->{to}{to}{b} // '') eq 'void' || $t->{k} eq 'ptr' && @iid && $iid[-1] == $i - 1 && $t->{to}{k} eq 'ptr' && $t->{to}{to}{k} eq 'iface' && bt($t->{to}{to}) =~ /IUnknown$/;
  }
  my $new = $what =~ /^(\w+)\./ && $T->{rec}{$1} && winrt($T->{rec}{$1});
  my ($iid, $void) = @iid && @void ? ($iid[-1], $void[-1]) : (-1, -1);
  my %used;
  for my $i (0 .. $#p) {
    my ($q, $t) = ($p[$i], $p[$i]{t});
    my $n = nm($q->{name} // 'a' . $i); $n .= '_' while $used{$n}++;
    my $m = $new ? by_custom(\@p, $i, $what) : $q->{at} ? meaning($q) : { none => 1 };
    my $e = { n => $n, t => $t, m => $m };
    my ($w, $o, $a);
    if ($address{"$what.$n"}) { $told{"$what.$n"} = 1 }
    elsif ($i == $iid) { $c->{generic} = 1; push @{$c->{pre}}, "let .Some($n) = I.lineage(0) else { return FAILED }"; ($o, $a) = ("${P}GUID", $n) }
    elsif ($i == $void) { ($w, $o, $a) = ("mut $n: ${P}Own<I>", 'mut u64', 'mut raw'); push @{$c->{pre}}, 'let raw: u64 = 0'; push @{$c->{post}}, "$n.put(raw)" }
    elsif ($com && ($t->{b} // '') eq 'HSTRING') { ($w, $o, $a) = ("$n: str", 'u64', "text$i.raw"); push @{$c->{pre}}, "let text$i = hstring($n)"; push @{$c->{post}}, "drop_hstring(text$i)" }
    elsif ($com && $t->{k} eq 'ptr' && ($t->{to}{b} // '') eq 'HSTRING' && $m->{out} && !$m->{many}) { ($w, $o, $a) = ("mut $n: str", 'mut HSTRING', "mut text$i"); push @{$c->{pre}}, "let text$i = HSTRING { raw: 0 }"; push @{$c->{post}}, "$n = text_taken(text$i)" }
    elsif ($t->{k} eq 'struct') { whole($t, $what); my $b = bt($t); ($w, $o, $a) = ("$n: $b", "move $b", "move $n") }
    elsif ($t->{k} eq 'ptr') {
      my $to = $t->{to}; my $k = $to->{k};
      my $flat = $k eq 'num' && $to->{b} ne 'void' || $k eq 'handle' || $k eq 'struct' || $k eq 'iface';
      my $in = $t->{const} || $t->{ref} && $t->{const};
      if ($k eq 'iface' && !$t->{ref}) { my $b = bt($to); $e->{obj} = 1; ($w, $o, $a) = ("$n: $b", $com ? 'u64' : $b, $com ? "$n.raw" : $n) }
      elsif ($k eq 'ptr' && $to->{to}{k} eq 'iface' && $m->{out} && !$m->{in} && !$m->{many}) {
        my $raw = 'raw' . (@{$c->{post}} ? @{$c->{post}} + 1 : '');
        ($w, $o, $a) = ("mut $n: ${P}Own<" . bt($to->{to}) . '>', 'mut u64', "mut $raw");
        push @{$c->{pre}}, "let $raw: u64 = 0"; push @{$c->{post}}, "$n.put($raw)";
      }
      elsif ($k eq 'ptr' && $to->{to}{k} eq 'iface' && $m->{many} && !$m->{out} && !$m->{opt}) { my $b = bt($to->{to}); ($w, $o, $a) = ("$n: [$b]", "\@ptr [$b]", $n) }
      elsif ($k eq 'ptr' && $m->{out} && !$m->{opt} && !$m->{many}) { ($w, $o, $a) = ("mut $n: u64", 'mut u64', "mut $n") }
      elsif (is_text($to) && ($in || $m->{in} && !$m->{out}) && !($m->{many} && !$m->{ended} && !$m->{opt})) { ($w, $o, $a) = ("$n: ${P}Wide", 'u64', "$n.lent_at()") }
      elsif ($k eq 'num' && $to->{b} eq 'u8' && $in && ($t->{td} // '') =~ /STR$/ && !$m->{opt} && !$m->{many}) { ($w, $o, $a) = ("$n: std.ffi.CStr", 'std.ffi.CStr', $n) }
      elsif ($flat && $k ne 'iface' && $m->{opt} && $m->{many} && !$m->{out} && !($m->{bytes} && $k ne 'num')) { my $b = bt($to); ($w, $o, $a) = ("$n: Option<[$b]>", "\@ptr Option<[$b]>", $n) }
      elsif (!$flat || $m->{opt} || $m->{none} && !$t->{ref} || $m->{unique} && $k ne 'struct') {}
      elsif ($m->{many} && !($m->{bytes} && $k ne 'num')) {
        my $b = bt($to);
        ($w, $o, $a) = $m->{out} ? ("mut $n: [$b]", "\@ptr mut [$b]", "mut $n") : ("$n: [$b]", "\@ptr [$b]", $n);
      }
      elsif ($in || $m->{in} && !$m->{out}) { if ($k eq 'struct') { my $b = bt($to); ($w, $o, $a) = $in ? ("$n: $b", $b, $n) : ("mut $n: $b", "mut $b", "mut $n") } }
      elsif ($m->{out} || $t->{ref}) { my $b = bt($to); ($w, $o, $a) = ("mut $n: $b", "mut $b", "mut $n") }
    }
    elsif ($t->{k} eq 'arr') {}
    elsif ($t->{k} ne 'fn') { my $b = bt($t); my $h = $com && $t->{k} eq 'handle'; ($w, $o, $a) = ("$n: $b", $h ? 'u64' : $b, $h ? "$n.raw" : $n) }
    callback($t->{fnptr}, $t->{s}) if $t->{fnptr};
    ($w, $o, $a) = ("$n: u64", 'u64', $n) unless $a;
    @$e{qw(w o a)} = ($w, $o, $a);
    push @{$c->{p}}, $e;
  }
  handle('HSTRING') if grep { /text\d/ } @{$c->{pre}};
  my $r = ty($ret);
  $c->{r} = $r;
  whole($r, $what);
  if (($r->{b} // '') eq 'void') { $c->{ret} = '' }
  else {
    $c->{ret} = $r->{k} eq 'ptr' && $r->{to}{k} eq 'iface' ? bt($r->{to}) : bt($r);
    $c->{none} = $r->{k} eq 'ptr' && $r->{to}{k} eq 'iface' ? "$c->{ret} { raw: 0 }" : $r->{k} eq 'ptr' || $r->{k} eq 'fn' ? '0' : zero($r);
  }
  $c
}
my %letter = (u64 => 'q', i64 => 'l', u32 => 'u', i32 => 'i', f32 => 'f', f64 => 'd', u16 => 'w', i16 => 's', u8 => 'b', i8 => 'c', bool => 'o', '' => 'n');
# An op for a call by address. Calls with the same types in C share one.
sub by_address {
  my ($types, $ret) = @_;
  my $n = join '', map { my $x = $_; my $p = $x =~ s/^\@ptr mut // ? 'x' : $x =~ s/^\@ptr // ? 'a' : $x =~ s/^mut // ? 'm' : $x =~ s/^move // ? 'v' : ''; $p = 't' if !$p && $x =~ /^\[/; $x =~ s/^\[|\]$//g; $p = "o$p" if $x =~ s/^Option<(.*)>$/$1/; $x =~ s/^\[|\]$//g; $x =~ s/^win\.|^std\.ffi\.//; $p . ($letter{$x} // "_${x}_") } @$types;
  $n = ($letter{$ret} // "_" . ($ret =~ s{^win\.}{}r) . "_") . "_$n"; $n =~ s/_$//;
  my $i = 0; $n =~ s{\W+}{}g;
  $ops{$n} = "    \@indirect fn $n(" . join(', ', 'code: u64', map { my $l = 'a' . $i++; /^(\@ptr )?((?:mut|move) )?(.*)/; ($1 // '') . ($2 // '') . "$l: $3" } @$types) . ')' . ($ret ? " -> $ret" : '') . ";\n";
  $n
}
sub body { # the wrapper's text, for a call that is `$call`
  my ($c, $head, $guard, $call, $needs) = @_;
  my $fail = $c->{r}{hr} ? ($pass eq 'host' ? 'win.' : '') . 'E_NOINTERFACE' : $c->{none} // '';
  my @l = @{$c->{pre}}; s/FAILED/$fail/ for @l;
  my $sig = "$head(" . join(', ', map { $_->{w} // () } @{$c->{p}}) . ')' . ($c->{ret} ? " -> $c->{ret}" : '') . " needs { $needs }";
  $sig =~ s/\((?=mut me|me)(.*?), \)/($1)/;
  if (!@{$c->{post}} && !@l && !$guard) { return "$sig { $call }\n" }
  if (!@{$c->{post}} && !@l) { my ($if, $else) = @$guard; return "$sig { if $if { " . (length($else // '') ? $else : '()') . " } else { $call } }\n" }
  my @t; push @t, "if $guard->[0] { return" . ($guard->[1] ? " $guard->[1]" : '') . ' }' if $guard;
  push @t, @l, $c->{ret} ? "let answer = $call" : $call, @{$c->{post}}, $c->{ret} ? 'answer' : ();
  "$sig {\n" . join('', map { "    $_\n" } @t) . "}\n"
}

# ---- The host's own functions and Windows'

my (%text, %libs, %asked);
my %inline;
sub choose_fun {
  my $n = shift;
  my @f = grep { $_->{c} } @{$T->{fun}{$n} // []};
  @f = @{$T->{fun}{$n}} unless @f;
  my ($f) = grep { !grep { !defined $_->{name} } @{$_->{params}} } @f;
  $f // $f[0]
}
sub function {
  my $w = shift; my $n = $w->{name};
  my $f = choose_fun($n);
  $inline{$n} = 1 if $f->{body}; # a library may have it all the same, as xaudio2.lib
  my $c = plan($n, $f->{type}, $f->{params}) or return;
  my $o = nm($n);
  if ($w->{dll}) {
    my $op = by_address([map { $_->{o} } @{$c->{p}}], $c->{ret});
    $text{functions}{$n} = "pub fn has_$n() -> bool needs { Calls, std.Unsafe } { at_$n() != 0 }\n"
      . "priv fn at_$n() -> u64 needs { Calls, std.Unsafe } { found(fixed(\"win.api.$n\"), \"$w->{dll}\", c\"$n\") }\n"
      . body($c, "pub fn $n" . ($c->{generic} ? '<I: win.Interface>' : ''), ["at_$n() == 0", $c->{r}{hr} ? 'MISSING' : $c->{none}], "Com.$op(" . join(', ', "at_$n()", map { $_->{a} } @{$c->{p}}) . ')', 'Calls, std.Unsafe');
    return;
  }
  push @{$asked{$w->{lib} // ''}}, $n if $pass eq 'win';
  my $i = 0;
  $text{dll}{$n} = "    fn $o(" . join(', ', map { my $l = $_->{n}; $_->{o} =~ /^(\@ptr )?((?:mut|move) )?(.*)/; ($1 // '') . ($2 // '') . "$l: $3" } @{$c->{p}}) . ')' . ($c->{ret} ? " -> $c->{ret}" : '') . " = \"$n\";\n";
  return if $pass eq 'host';
  my $deep = @{$c->{post}} || $c->{generic};
  $text{functions}{$n} = ($deep ? '' : '@inline ') . body($c, "pub fn $o" . ($c->{generic} ? '<I: win.Interface>' : ''), undef, ($pass eq 'host' ? 'C' : 'Dll') . ".$o(" . join(', ', map { $_->{a} } @{$c->{p}}) . ')',
    $pass eq 'host' ? 'C, win.Calls, std.Unsafe' : $deep ? 'Calls, std.Unsafe' : 'Calls');
}

# ---- Interfaces

sub chain { my $r = shift; my @c; while ($r) { unshift @c, $r; my $b = $r->{bases}[0]; $r = $b ? base($b) : undef } @c }
sub args_of { my $t = shift; my ($r, @a) = fn_type($t); my $s = join ',', @a; $s =~ s/\b(?:struct|enum|class|union) |\w+:://g; $s =~ s/\s+//g; $s }
# WinRT's interfaces have no two methods with one name.
sub winrt { my $r = shift; ($r->{file} // '') =~ m{/winrt/(?i:windows\.)} }
sub named_methods { # of an interface with those it inherits: each has its name in Blood
  my $r = shift;
  return $r->{named} if $r->{named};
  my (%n, @m);
  for my $b (chain($r)) {
    next if $b->{name} eq 'IUnknown';
    for my $m (@{$b->{methods}}) {
      next unless $m->{virtual};
      my $key = "$m->{name}(" . (winrt($b) ? '' : args_of($m->{type}));
      next if grep { $_->{key} eq $key } @m;
      my $k = ++$n{$m->{name}};
      my $name = $m->{name} =~ /^~/ ? 'destroy' : $m->{name};
      push @m, { m => $m, key => $key, as => $k > 1 ? "${name}_$k" : nm($name), of => $b->{name} };
    }
  }
  $r->{named} = \@m
}
sub plan_methods {
  my $r = shift;
  for my $x (@{named_methods($r)}) {
    next if $x->{m}{name} =~ /^~/;
    $x->{plan} //= $x->{m}{plan} //= plan("$x->{of}.$x->{m}{name}", $x->{m}{type}, $x->{m}{params}, 1);
  }
}
# What of it has a name: not the part a template shares.
sub lineage { grep { $_->{name} !~ m{_impl(?:_|$)} } chain(shift) }
sub com { grep { $_->{name} eq 'IUnknown' } chain(shift) }
sub write_iface {
  my $r = shift; my $n = $r->{name};
  my $P = $pass eq 'host' ? 'win.' : '';
  my $slots = $tables{$n} or do { bad("$n: clang told no table"); return };
  my (@line, $k);
  if (com($r)) { for my $b (reverse lineage($r)) { my $i = $k++ // 0; push @line, "$i => .Some(" . ($b->{name} eq 'IUnknown' ? "${P}IUNKNOWN" : "IID_$b->{name}") . ')'; } push @line, '_ => .None' }
  my $t = "\@derive(Copy, Eq) \@repr(transparent) pub struct $n { pub raw: u64 }\nimpl win.Interface for $n {\n    fn at(raw: u64) -> $n { $n { raw } }\n    fn address(me: $n) -> u64 { me.raw }\n"
    . "    fn name() -> std.ffi.CStr { c\"$n\" }\n    fn slots() -> u64 { " . @$slots . " }\n    fn lineage(n: u64) -> Option<win.GUID> { " . (@line ? 'match n { ' . join(', ', @line) . ' }' : '.None') . " }\n}\n";
  if ($full{$n} || $made{$n}) {
    my %at; for my $i (0 .. $#$slots) { $at{$slots->[$i]} //= $i }
    for my $x (@{named_methods($r)}) {
      next if $x->{m}{name} =~ /^~/ || $x->{of} eq 'IInspectable' && $n ne $x->{of};
      my $c = $x->{plan} or next;
      my $i = $at{$x->{key}}; defined $i or do { bad("$n.$x->{m}{name}: not in the table"); next };
      my $by = $c->{r}{k} eq 'struct'; # what C++ methods return whole goes through an address
      my @o = ('u64', $by ? "mut $c->{ret}" : (), map { $_->{o} } @{$c->{p}});
      my %c = %$c; my @p = @{$c->{p}};
      if ($by) { @c{qw(ret none)} = ('', ''); unshift @p, { w => "mut out: $c->{ret}", a => 'mut out' } }
      $c{p} = [{ w => "me: $n" }, @p];
      my $op = by_address(\@o, $c{ret});
      my $none = $c->{r}{hr} ? "${P}E_POINTER" : $c{none};
      $t .= body(\%c, "pub fn $n.$x->{as}" . ($c->{generic} ? '<I: win.Interface>' : ''), ['me.raw == 0', $none], ($pass eq 'host' ? 'Host' : 'Com') . ".$op(" . join(', ', "${P}slot(me.raw, $i)", 'me.raw', map { $_->{a} } @p) . ')', $pass eq 'host' ? 'Host, win.Calls, std.Unsafe' : 'Calls, std.Unsafe');
    }
  }
  $text{interfaces}{$n} = $t;
}
sub out { my ($b, $name) = @_; my $n = ucfirst($b =~ s/^win\.//r); $n = "Out$n"; if ($pass eq 'host' && $b !~ /^[A-Z]/) { need('win_out', $b); return "win.$n" } $outs{$n} = $b; $n }
# What Windows calls: every pointer is a number or a place.
sub incoming {
  my ($q, $m) = @_;
  my $t = $q->{t}; my $P = $pass eq 'host' ? 'win.' : '';
  if ($t->{k} eq 'ptr') {
    my $to = $t->{to};
    return bt($to) if $to->{k} eq 'iface';
    if ($m->{out} && !$m->{many} && !$t->{const}) {
      return "${P}OutObject" if $to->{k} eq 'ptr' && ($to->{to}{k} eq 'iface' || ($to->{to}{b} // '') eq 'void');
      return out(bt($to)) if $to->{k} =~ /^(?:num|handle|struct|ptr)$/ && ($to->{b} // '') ne 'void';
    }
    return 'u64';
  }
  my $b = bt($t);
  $t->{k} eq 'struct' ? "move $b" : $b
}
sub plan_made { my $r = shift; for my $x (@{named_methods($r)}) { next unless $x->{plan}; $x->{in} //= [map { $_->{in} // incoming($_, $_->{m}) } @{$x->{plan}{p}}]; $x->{out} //= out($x->{plan}{ret}) if $x->{plan}{r}{k} eq 'struct' } }
sub write_made {
  my $r = shift; my $n = $r->{name};
  my $slots = $tables{$n} or return; my %at; for my $i (0 .. $#$slots) { $at{$slots->[$i]} //= $i }
  # Every function of the host has a place for each service it may need, and Blood has room for about 120. So all methods are in
  # one, and `X_on.m` hands its function on to `X_m` there.
  my $t = "/// How an object made in Blood gets the methods of `$n`.\npub struct ${n}_on {}\n";
  my $on = sub {
    my ($as, $ret, $code, @in) = @_;
    my $f = '(' . join(', ', $n, @in) . ") -> $ret"; my $i = 0;
    my $a = join ', ', 'me', map { (/^(move |mut )/ ? $1 : '') . 'a' . $i++ } @in;
    $text{slots}{$n} .= "    fn ${n}_$as(t: $n, f: $f) = \"$code\";\n";
    $t .= "\@inline pub fn ${n}_on.$as(t: $n, f: $f) needs { Slots } { Slots.${n}_$as(t, { $a => f($a) }) }\n";
  };
  $on->('last', '()', 'vein_last');
  for my $x (sort { ($at{$a->{key}} // 0) <=> ($at{$b->{key}} // 0) } @{named_methods($r)}) {
    my $i = $at{$x->{key}} // next;
    if (!$x->{plan}) { $on->($x->{as}, 'u64', "vein_slot_$i", 'u32') if $x->{m}{name} =~ /^~/; next }
    $on->($x->{as}, $x->{out} ? 'u64' : $x->{plan}{ret} || '()', "vein_slot_$i", $x->{out} // (), @{$x->{in}});
  }
  # What hears one of WinRT's events, or that an operation is over: one function and its state.
  my ($hears) = grep { $_->{m}{name} eq 'Invoke' } @{named_methods($r)};
  if ($hears && winrt($r) && !grep { $_->{name} eq 'IInspectable' } chain($r)) {
    my @a = map { "a$_" } 0 .. $#{$hears->{in}};
    $text{code}{$n} = "    fn $n(f: (" . join(', ', $n, @{$hears->{in}}) . ") -> i32) -> u64 = \"vein_function\";\n";
    $t .= "\@inline pub fn $n.of<T: std.Copy>(move state: T, f: (" . join(', ', 'T', @{$hears->{in}}) . ") -> ()) -> Own<$n> needs { Rt, Basis, Code, std.Unsafe } { delegate<$n, T>(Code.$n({ " . join(', ', 'me', @a) . " => { f(" . join(', ', 'delegate_state<T>(me.raw)', @a) . "); 0 } }), move state) }\n";
  }
  $text{made}{$n} = $t;
}

# ---- Structs

sub c_size { # size and alignment in C, by the rules; what clang says is checked against
  my $t = shift; my $k = $t->{k};
  return ($size{$t->{b}}, $size{$t->{b}}) if $k eq 'num';
  if ($k eq 'arr') { my ($s, $a) = c_size($t->{of}); return ($s * $t->{n}, $a) }
  return rec_size($t->{rec}) if $k eq 'struct';
  (8, 8)
}
sub rec_size {
  my ($r, $free) = @_; # `free`: as if it were not packed
  my ($at, $align) = (0, 1); my ($bits, $unit) = (0, 0); my $most = 0;
  for my $f (map({ { rec => base($_) } } @{$r->{bases}}), @{$r->{fields}}) {
    my ($s, $a) = $f->{rec} ? rec_size($f->{rec}, $free) : c_size(ty($f->{type}));
    $a = $r->{pack} if $r->{pack} && !$free && $a > $r->{pack};
    if ($f->{bits}) { if ($unit == $s && $bits + $f->{bits} <= $s * 8) { $bits += $f->{bits}; next } ($unit, $bits) = ($s, $f->{bits}) } else { $unit = 0 }
    $align = $a if $a > $align;
    if ($r->{is} eq 'union') { $most = $s if $s > $most; next }
    $at = int(($at + $a - 1) / $a) * $a + $s;
  }
  $at = $most if $r->{is} eq 'union';
  (int(($at + $align - 1) / $align) * $align, $align)
}
sub has_field { my ($r, $n) = @_; grep { ($_->{name} // '') eq $n || $_->{rec} && has_field($_->{rec}, $n) } @{$r->{fields}} }
sub flat { # the fields that Blood gets, each with its path in C
  my ($r, $parts, $path) = @_;
  my @f = @{$r->{fields}};
  if ($r->{is} eq 'union') {
    my ($pick) = grep { my $x = $_; grep { ($x->{name} // '') eq $_ || $x->{rec} && has_field($x->{rec}, $_) } @$parts } @f;
    if (!$pick) { my $most = 0; for (grep { !$_->{bits} } @f) { my ($s) = $_->{rec} ? rec_size($_->{rec}) : c_size(ty($_->{type})); $s += .5 unless $_->{rec}; ($pick, $most) = ($_, $s) if $s > $most } }
    @f = $pick // ();
  }
  my @o = map { flat(base($_), $parts, $path) } @{$r->{bases}};
  for my $f (@f) {
    if ($f->{bits}) { push @o, { bits => ty($f->{type}), names => [] } unless @o && $o[-1]{bits}; push @{$o[-1]{names}}, ($f->{name} // 'none') . " $f->{bits}"; next }
    if ($f->{rec}) { push @o, flat($f->{rec}, $parts, defined $f->{name} ? "$path$f->{name}." : $path); next }
    my $t = ty($f->{type});
    if ($t->{k} eq 'struct') { my ($s) = rec_size($t->{rec}); my ($u) = rec_size($t->{rec}, 1); if ($s != $u) { push @o, flat($t->{rec}, $parts, "$path$f->{name}."); next } }
    next if $t->{k} eq 'arr' && !$t->{n};
    push @o, { n => $f->{name}, path => "$path$f->{name}", t => $t };
  }
  @o
}
my (%offsets, %blood, %halves);
sub b_size { my $t = shift; my $k = $t->{k}; if ($k eq 'struct') { return (16, 4) if is_guid($t); my $n = struct_name($t->{rec}); write_struct($t->{rec}, $n) if !$blood{$n} && own($t->{rec}); return $blood{$n} ? @{$blood{$n}} : rec_size($t->{rec}) } if ($k eq 'arr') { my ($s, $a) = b_size($t->{of}); return ($s * $t->{n}, $a) } c_size($t) }
sub write_struct {
  my ($r, $n) = @_;
  return if $blood{$n};
  my @o = @{$offsets{$n} // do { bad("$n: clang told no layout"); return }};
  my $total = shift @o;
  my ($at, $align, @f, %used) = (0, 1);
  my $pad = sub { my ($to, $why) = @_; return if $to <= $at; my $l = $to - $at; my $name = $why; $name = "${why}_$used{$why}" if $used{$why}++; push @f, "$name: [u8; $l] = [0u8; $l]"; $at = $to };
  my ($bits, $note) = (undef, '');
  # The bits of a word are not fields in Blood.
  my $bit_fields = sub { my $to = shift; my ($s) = c_size($bits->{bits}); my $l = $to - $at; my $b = bt($bits->{bits}); $note .= "// `bits_`, from the lowest: " . join(', ', @{$bits->{names}}) . ".\n";
    if ($at % $s || $l < $s) { $pad->($to, 'bits_') } else { push @f, "bits_: $b = 0"; $used{bits_}++; $at += $s; $align = $s if $s > $align } };
  for my $f (@{$r->{flat}}) {
    if ($f->{bits}) { $bits = $f; next }
    my ($s, $a) = b_size($f->{t});
    my $to = shift @o;
    my $half;
    if (($to % $a || $r->{pack} && $total % $a) && $f->{t}{k} ne 'struct' && $a == $s && $to % ($a / 2) == 0 && $a > 2) { $half = "Two" . $a * 8; $halves{$a * 8} = 1; $a /= 2 }
    if ($to % $a) { bad("$n.$f->{path} lies at $to, where Blood cannot have it; name another part of it in the list"); return }
    $bit_fields->($to) if $bits;
    $pad->($to, 'pad_') if int(($at + $a - 1) / $a) * $a != $to;
    $bits = undef;
    my $name = nm($f->{n}); $name = nm($f->{path} =~ tr/./_/r) if $used{$name}++;
    push @f, "$name: " . ($half ? "$half = $half {}" : bt($f->{t}) . " = " . zero($f->{t}));
    $at = $to + $s; $align = $a if $a > $align;
  }
  $bit_fields->($total) if $bits;
  my $end = int(($at + $align - 1) / $align) * $align;
  if ($end < $total) { $pad->($total, 'pad_'); $end = $total }
  # The last bytes of a packed struct; it is only passed by its address then.
  bad("$n is $total bytes in C and $end in Blood") if $end != $total && !$r->{pack};
  $blood{$n} = [$end, $align];
  my $eq = (grep { !/^\w+: \[?(?:bool|[uif]\d+)\b/ } @f) ? '' : ', Eq';
  $text{structs}{$n} = $note . "\@derive(Copy$eq) \@repr(C) pub struct $n { " . join(', ', map { "pub $_" } @f) . " }\n"
    . "pub const size_$n: u32 = $total\n";
}

# ---- Values

sub guid { my $u = shift; $u =~ tr/-//d; my @b = map { hex } $u =~ /../g; my $x = sub { sprintf '0x%s', substr $u, $_[0], $_[1] }; 'GUID { a: ' . $x->(0, 8) . ', b: ' . $x->(8, 4) . ', c: ' . $x->(12, 4) . ', d: [' . join(', ', map { sprintf '0x%02x', $b[$_] } 8 .. 15) . '] }' }
sub guid_ir { # `i32 290, i16 0, i16 0, [8 x i8] c"\C0..."`, or `[8 x i8] zeroinitializer`
  my $s = shift;
  return guid('0' x 32) if $s =~ /^\s*zeroinitializer/;
  $s =~ /i32 (-?\d+), i16 (-?\d+), i16 (-?\d+), \[8 x i8\] (?:c"((?:[^"\\]|\\..)*)"|zeroinitializer)/ or return;
  my ($a, $b, $c, $d) = ($1, $2, $3, $4 // '\00' x 8);
  $d =~ s/\\(..)/chr hex $1/ge;
  guid(sprintf '%08x%04x%04x%s', $a & 0xffffffff, $b & 0xffff, $c & 0xffff, unpack 'H*', $d)
}
# Some are only in uuid.lib: the object file with the name tells its section, and what is in that.
sub guid_lib {
  my $n = shift; my %in; my ($sec, $on);
  my ($lib) = grep { -f } map { "$_/uuid.lib" } split ' ', $ENV{LIBS};
  open my $h, '-|', "$ENV{DUMP} -t -s \"$lib\" 2>/dev/null" or die;
  while (<$h>) {
    if (/file format/) { ($sec, $on) = () }
    elsif (/^\[ *\d+\]\(sec +(\d+)\).* \Q$n\E$/) { $sec = $1 }
    elsif (/^Contents of section/) { $on = defined $sec && !--$sec }
    elsif ($on && /^ 0+ ((?:[0-9a-f]{8} ){4})/) { my $x = $1 =~ tr/ //dr; close $h; return guid(unpack('H*', pack 'NnnH16', unpack 'VvvH16', pack 'H*', $x)) }
  }
  undef
}
sub text_ir { my ($s, $wide) = @_; my @u; if ($wide) { @u = map { $_ & 0xffff } $s =~ /i16 (-?\d+)/g } else { $s =~ /c"(.*)"/ or return; my $c = $1; $c =~ s/\\(..)/chr hex $1/ge; @u = unpack 'C*', $c }
  pop @u; my $o = ''; while (@u) { my $c = shift @u; if ($wide && $c >= 0xd800 && $c < 0xdc00 && @u) { $c = 0x10000 + (($c - 0xd800) << 10) + (shift(@u) - 0xdc00) } $o .= chr $c }
  $o =~ s/([\\"])/\\$1/g; $o =~ s/\$/\$\$/g; $o =~ s/\n/\\n/g; $o =~ s/\r/\\r/g; $o =~ s/\t/\\t/g; $o =~ s/\0/\\0/g; utf8::encode($o) if $wide; "\"$o\"" }

my (@values, %value_type, %value_as);
sub value { my ($n, $c, $t, $as) = @_; return if $value_type{$n} || $hand{$n}; $value_type{$n} = $t; $value_as{$n} = $as; push @values, [$n, $c, $t] }
sub enum_values { my $e = shift; for my $c (@{$e->{consts}}) { my $n = $e->{scoped} ? "$e->{name}_$c" : $c; value($n, ($e->{ns} // '') . ($e->{scoped} ? "$e->{name}::" : '') . $c, ty($e->{name})) } }

sub probe {
  my @t = ($pass eq 'win' ? '' : includes($pass), "#include <cstddef>\n");
  my %iface = map { $_->[1] => $_->[2] } grep { $_->[0] eq 'iface' && !($pass eq 'host' && $traits{$_->[1]}) } @order;
  push @t, "using namespace vein;\n" if $pass eq 'host';
  push @t, "extern \"C\" {\n";
  for (@values) {
    my ($n, $c, $t) = @$_;
    if ($t->{k} eq 'num') { push @t, $t->{b} =~ /^f/ ? "extern const double v_$n = (double)($c);\n" : "extern const long long v_$n = (long long)($c);\n" }
    elsif ($t->{k} eq 'handle' || $t->{number}) { push @t, "extern const unsigned long long v_$n = (unsigned long long)($c);\n" }
    elsif ($n =~ /^RuntimeClass_/) { push @t, "extern const wchar_t *const v_$n = $c;\n" }
    elsif ($t->{k} eq 'ptr') { push @t, 'extern const ' . ($t->{to}{b} eq 'u16' ? 'wchar_t' : 'char') . " v_$n\[] = $c;\n" }
    elsif ($t->{k} eq 'struct') { push @t, "extern const $t->{rec}{name} *const v_$n = &$c;\n" }
    else { bad("$n: a value of a kind that Blood cannot have") }
  }
  for (grep { $_->[0] eq 'struct' } @order) {
    my ($k, $n, $r) = @$_;
    my $c = $r->{cpp} // ($r->{ns} // "") . ($r->{ns} || $pass eq "host" ? $r->{name} : $n);
    push @t, "extern const unsigned z_$n\[] = { " . join(', ', "sizeof($c)", map { $_->{bits} ? () : "offsetof($c, $_->{path})" } @{$r->{flat}}) . " };\n";
  }
  push @t, "}\n";
  for my $n (sort keys %iface) { my $r = $iface{$n}; my $c = $r->{cpp} // ($r->{ns} // '') . $n; push @t, "struct T_$n : $c { T_$n(); }; T_$n\::T_$n() {}\n" }
  put_file("$pass-values.cpp", join '', @t);
  open my $h, '-|', "$cc -w -fno-color-diagnostics -Ihost -Ihost/win $pch -O1 -S -emit-llvm -Xclang -fdump-vtable-layouts -o $out/$pass.ll $out/$pass-values.cpp" or die;
  my ($in, $now);
  while (<$h>) {
    if (/^VFTable for .*'(.+)' \(\d+ entr/) { my $n = $1 =~ /^T_(\w+)$/ ? $1 : ''; $in = $n && !$tables{$n} ? $tables{$n} = [] : undef; $now = $in && winrt($iface{$n}); next }
    next unless $in;
    if (/^\s+\d+ \| (.*)/) {
      my $s = $1; next if $s =~ / RTTI$/;
      if ($s =~ /::~/) { push @$in, ('~') x 1; next }
      $s =~ s/ \[.*\]$//; $s =~ s/ const$//;
      $s =~ /::(\w+)(\((?:[^()]++|(?2))*\))$/ or do { push @$in, $s; next };
      push @$in, "$1(" . ($now ? '' : args_of("void $2"));
    } elsif (/^\s*$/) { $in = undef }
  }
  close $h or finish_clang();
  for my $n (grep { $iface{$_} } keys %tables) { my ($d) = grep { $_->{m}{name} =~ /^~/ } @{named_methods($iface{$n})}; $_ eq '~' and $_ = $d->{key} // '~' for @{$tables{$n}} }
  my (%v, %g);
  open $h, '<', "$out/$pass.ll" or die;
  while (<$h>) { if (/^\@v_(\w+) = .*?constant (.*?)(?:, align \d+)?$/) { $v{$1} = $2 } elsif (/^\@z_(\w+) = .*?constant (.*)/) { my ($n, $s) = ($1, $2); my @o = $s =~ /\bi32 (-?\d+)/g; @o = (0) x $1 if !@o && $s =~ /\[(\d+) x/; $offsets{$n} = \@o } elsif (/^\@(\w+) = .*?constant ((?:%|\[).*)/ || /^\@"\?(\w+)\@\@\S+ = .*?constant (.*)/) { $g{$1} = $2 } }
  close $h;
  for (@values) {
    my ($n, $c, $t) = @$_;
    my $s = $v{$n};
    if ($t->{k} eq 'struct') {
      my $s = $g{$c} // ''; my $key;
      if (is_guid($t)) { $s =~ s/^%\S+ // } else { $s =~ /\{ %struct\._GUID (.*), i32 (\d+) \}/ and ($s, $key) = ($1, $2) }
      my $u = $s ? guid_ir($s) : undef;
      if (!$u && $n =~ /^CLSID_(\w+)$/ && $T->{rec}{$1} && $T->{rec}{$1}{uuid}) { $u = guid($T->{rec}{$1}{uuid}) }
      $u //= guid_lib($c) if is_guid($t);
      if (!$u) { bad("$n: neither the headers nor uuid.lib have a value for it"); next }
      $text{constants}{$n} = defined $key ? "pub const $n: " . struct($t->{rec}) . ' = ' . struct($t->{rec}) . " { fmtid: $u, pid: $key }\n" : "pub const $n: GUID = $u\n";
      next;
    }
    defined $s or do { bad("$n: clang told no value"); next };
    $s = $g{$n} // '' if $n =~ /^RuntimeClass_/;
    if ($t->{k} eq 'ptr' && !$t->{number}) { $text{constants}{$n} = "pub const $n: str = " . (text_ir($s, $t->{to}{b} eq 'u16') // do { bad("$n: not a text"); next }) . "\n"; next }
    if ($s =~ /^double (.*)/) { my $d = $1; $d = $d =~ /^0x(\w+)/ ? unpack('d>', pack 'H*', $1) : $d + 0; $d = sprintf '%.9g', $d; $d .= '.0' unless $d =~ /[.e]/; $d =~ s/e/.0e/ if $d !~ /\./; $text{constants}{$n} = "pub const $n: f32 = $d\n"; next }
    $s =~ /^i64 (-?\d+)$/ or do { bad("$n: not a constant"); next };
    my $x = $1;
    $x = sprintf "%u", $x if $t->{number};
    if ($t->{k} eq 'handle') { $x = sprintf '%u', $x; my $h = handle($t->{b}); $text{constants}{$n} = "pub const $n: $h = $h { raw: $x }\n"; next }
    my $as = $value_as{$n} // ($t->{number} ? 'u64' : $t->{hr} || $t->{enum} ? $t->{b} : $x < 0 ? $x < -2147483648 ? 'i64' : 'i32' : $x < 4294967296 ? 'u32' : 'u64');
    $x = $x - 4294967296 if $as eq 'i32' && $x > 2147483647;
    $x = sprintf '%u', $x if $as eq 'u64' && $x < 0;
    $x = $x + 4294967296 if $as eq 'u32' && $x < 0;
    $text{constants}{$n} = "pub const " . nm($n) . ": $as = $x\n";
  }
}

# ---- A pass

sub callback { my ($n, $type) = @_;
  return if $text{code}{$n};
  my ($ret, @a) = fn_type($type);
  my @p = map { my $t = ty($_); my $b = $t->{k} eq 'ptr' && $t->{to}{k} eq 'iface' ? bt($t->{to}) : $t->{k} eq 'arr' ? 'u64' : bt($t); $t->{k} eq 'struct' ? "move $b" : $b } @a;
  my $r = ty($ret); my $b = ($r->{b} // '') eq 'void' ? '()' : bt($r);
  $text{code}{$n} = "    fn $n(f: (" . join(', ', @p) . ") -> $b) -> u64 = \"vein_function\";\n";
}
sub want {
  my $w = shift; my $n = $w->{name};
  my ($short) = $n =~ /(\w+)$/;
  my $v = $T->{var}{"k_$n"};
  if (my $t = $T->{rec}{$n} || $T->{td}{$n} || $T->{enum}{$n} ? ty($n) : undef) {
    $t = ty($T->{td}{$n}) if $t->{k} eq 'ptr' && $t->{to}{k} eq 'struct' && 0;
    if ($t->{k} eq 'iface') { $short = $t->{rec}{name}; $full{$short} = 1; iface($t->{rec}); return if $hand{$short}; plan_methods($t->{rec}); if ($w->{made}) { $made{$short} = $t->{rec}; plan_made($t->{rec}) } return }
    if ($t->{k} eq 'struct') { my $c = $t->{rec}{name}; $parts{$c} = $w->{parts}; struct($t->{rec}); return }
    if ($t->{enum}) { enum_values($T->{enum}{$t->{enum}}); return }
    if ($t->{k} eq 'handle') { handle($t->{b}); return }
    if ($t->{k} eq 'fn') { callback($n, $t->{s}); return }
  }
  return function($w) if $T->{fun}{$n};
  if (my $c = $T->{econst}{$n}) { value($n, ($c->{ns} // '') . $n, ty($c->{enum}) // { k => 'num', b => $T->{neg}{$c->{enum}} ? 'i32' : 'u32' }, $w->{as}); return }
  if ($v //= $T->{var}{$n}) {
    my $t = ty($v);
    if ($t->{k} eq 'arr') { $t = { k => 'ptr', to => $t->{of}, const => $v =~ m{\bconst\b} } }
    # `MAKEINTRESOURCE(1)` is a number in the clothes of a text.
    $t = { %$t, number => 1 } if $t->{k} eq 'fn' || $t->{k} eq 'ptr' && (!$t->{const} || !is_text($t->{to}) && ($t->{to}{b} // '') ne 'u8');
    struct($t->{rec}) if $t->{k} eq 'struct';
    handle($t->{b}) if $t->{k} eq 'handle';
    value($n, $n, $t, $w->{as}); return;
  }
  bad("$w->{at}: the headers have no $n");
}
sub run_pass {
  $pass = shift;
  (%need, %full, %made, %parts, %pub, %outs, %ops, %text, %tables, %offsets, %blood, %value_type, %value_as) = (); @order = @values = ();
  %hand = %{$by_hand{$pass} // {}};
  read_headers($pass);
  my @w = @{$list{$pass}{want}};
  # The struct's name is the one the list has.
  for my $w (@w) { my $n = $w->{name}; next unless $T->{rec}{$n} || $T->{td}{$n}; my $t = ty($n); next unless $t->{k} eq 'struct' && $n =~ /(\w+)$/; my $c = $t->{rec}{name}; if ($pub{$c} && $pub{$c} ne $1) { bad("$w->{at}: $1 and $pub{$c} are one struct; name one of them") } $pub{$c} = $1; $parts{$c} = $w->{parts} }
  if ($pass eq 'host') { host_wants() }
  if ($pass eq 'win') { want($_) for @w }
  # Structs lead to further ones, and interfaces need the names of those they inherit from.
  my $i = 0;
  while ($i < @order) {
    my ($k, $n, $r) = @{$order[$i++]};
    if ($k eq 'struct') { $r->{flat} = [flat($r, $parts{$r->{name}} // [], '')]; for (grep { $_->{t} } @{$r->{flat}}) { bt($_->{t}); callback($_->{t}{fnptr}, $_->{t}{s}) if $_->{t}{fnptr} && $pass eq 'win' } }
    # What a template gives is there whole: it has no name in the list that one would look for.
    if ($k eq 'iface' && $r->{args}) { $full{$n} = 1; plan_methods($r) }
    if ($k eq 'iface') { for my $b (lineage($r)) { next if $b->{name} eq 'IUnknown'; next unless com($r); next if !own($b); $b->{uuid} ? ($text{iids}{$b->{name}} = "pub const IID_$b->{name}: " . ($pass eq 'host' ? 'win.' : '') . 'GUID = ' . ($pass eq 'host' ? 'win.' : '') . guid($b->{uuid}) . "\n") : bad("$b->{name} has no GUID in the headers") } }
  }
  finish();
  probe();
  finish();
  for (@order) { my ($k, $n, $r) = @$_; $k eq 'struct' ? write_struct($r, $n) : $k eq 'iface' ? write_iface($r) : $k eq 'handle' ? ($text{handles}{$n} = "\@derive(Copy, Eq) \@repr(transparent) pub struct $n { pub raw: u64 }\n") : 0 }
  write_made($_) for values %made;
  for my $n (sort keys %outs) { my $b = $outs{$n}; my $P = $pass eq 'host' ? 'win.' : '';
    $text{outs}{$n} = "\@derive(Copy, Eq) \@repr(transparent) pub struct $n { pub raw: u64 }\npub fn $n.set(o: $n, v: $b) needs { std.Unsafe } { ${P}set_at<$b>(o.raw, v) }\npub fn $n.get(o: $n) -> $b needs { ${P}Rt, std.Unsafe } { ${P}get_at<$b>(o.raw) }\n" }
  finish();
}
sub all_of { my $h = $text{$_[0]} // {}; join '', map { $h->{$_} } sort keys %$h }
my $head = "// Written by tools/windows/bind; see win/api/list.\n";

# ---- The host's headers

sub host_wants {
  $held{$_->{name}} = 1 for @{$list{host}{want}};
  trait_iface($_) for sort keys %traits;
  for my $n (sort keys %{$T->{rec}}) {
    next if $n =~ /::/; my $r = $T->{rec}{$n};
    next unless $r->{def} && own($r) && !$r->{in};
    next if $held{$n} || ($r->{ns} // '') !~ /^(?:vein::)?$/;
    if (polymorphic($r)) { next unless com($r) && plain_methods($r); iface($r); $full{$n} = 1; $made{$n} = $r; plan_methods($r); plan_made($r) }
    elsif (plain($r)) { struct($r) }
  }
  for my $n (sort keys %{$T->{fun}}) { next unless $n =~ /^Vein/; my $f = choose_fun($n); next unless $f->{c} && own($f) && !$f->{body}; function({ name => $n, at => 'host/win/blood.h' }) }
  for my $n (sort keys %{$T->{enum}}) { my $e = $T->{enum}{$n}; enum_values($e) if own($e) && @{$e->{consts}} }
}
sub plain { my $r = shift; return 0 if @{$r->{bases}}; for my $f (@{$r->{fields}}) { if ($f->{rec}) { return 0 unless plain($f->{rec}); next } return 0 unless plain_type(ty($f->{type})) } @{$r->{fields}} > 0 }
sub plain_type { my $t = shift; return 1 if $t->{k} =~ /^(?:num|handle|ptr|fn)$/ && !$t->{ref}; return plain_type($t->{of}) if $t->{k} eq 'arr'; $t->{k} eq 'struct' && (!own($t->{rec}) || plain($t->{rec})) }
sub plain_methods { my $r = shift; for my $b (chain($r)) { for my $m (grep { $_->{virtual} } @{$b->{methods}}) { my ($ret, @a) = fn_type($m->{type}); for ($ret, @a) { my $t = ty($_); return 0 if $t->{k} eq 'opaque' || $t->{k} eq 'struct' && own($t->{rec}) && !plain($t->{rec}) } } } 1 }

my $names = join ' ', map { my $p = $_; map { "$p.$_" } sort keys %{$by_hand{$p}} } qw(win host);
my $host_from = join '', $names, $traits, map({ file($_) } sort split /\n/, `find host -name '*.h'`), map { join ' ', $_->{name}, $_->{made}, @{$_->{parts}}, $_->{as} // '' } @{$list{host}{want}};
my $files = kept('all', join('', $host_from, file('win/api/list'), file($linked) =~ s{^.*\n}{}r, map { file($_) } sort glob 'win/*.blood'), sub {

my $host = kept('host', $host_from, sub {
  run_pass('host');
  $text{outs} = {};
  result('host/win/api.blood', "namespace host\n$head\n// Structs of the host.\n" . all_of('handles') . all_of('structs')
    . "\n// Interfaces of the host.\n" . all_of('iids') . all_of('interfaces') . all_of('made') . all_of('outs')
    . "\n/// The host's functions with C names.\npub extern service C {\n" . all_of('dll') . "}\n" . all_of('functions')
    . (%ops ? "pub extern service Host {\n" . join('', map { $ops{$_} } sort keys %ops) . "}\n" : '')
    . "\n// Values.\n" . all_of('constants')
    . (%made ? "/// The methods of objects made in Blood, by the place each has.\npub extern service Slots {\n" . all_of('slots') . "}\n" : '')
    . "pub bundle Api = { " . join(', ', 'C', %ops ? 'Host' : (), %made ? 'Slots' : ()) . " }\n");
  { file => $made_files{'host/win/api.blood'}, needs => [sort keys %from_win] }
});
$made_files{'host/win/api.blood'} = $host->{file}; my @host_needs = @{$host->{needs}};
push @{$list{win}{want}}, map { { name => $_, made => '', parts => [], dll => '', at => 'the host' } } grep { my $n = $_; !grep { $_->{name} eq $n } @{$list{win}{want}} } @host_needs;
run_pass('win');
$told{$_} or bad("$address{$_}: there is no $_") for sort keys %address;
finish();

# ---- Which library has a function

my %linked; { open my $h, '<', $linked or die; while (<$h>) { chomp; $linked{$_} = 1 } close $h }
my (%extra);
for my $libs (sort keys %asked) {
  my %has;
  my @l = map { /\.lib$/ ? $_ : "$_.lib" } split ' ', $libs;
  for my $l (@l) {
    my ($path) = grep { -f } map { my $d = $_; map { "$d/$_" } $l, lc $l } split ' ', $ENV{LIBS};
    $path or do { bad("[$libs]: no $l"); next };
    $extra{$l} = 1 unless $linked{$l};
    $has{$_} = 1 for split /\n/, `$ENV{NM} --just-symbol-name --defined-only "$path" 2>/dev/null`;
  }
  for (@{$asked{$libs}}) { bad($inline{$_} ? "$_ is an inline function of the header; write it in Blood" : "$_ is not in " . ($libs || 'any library: put it below a [name]')) unless $has{$_} }
}
finish();

result('win/api/libs', join '', map { "$_\n" } sort keys %extra);
sub two { my ($w, $h) = @_; "/// A u$w that C keeps where a u$w cannot lie in Blood: `two$w(x)` makes it, `x.whole()` reads it.\n\@derive(Copy, Eq) \@repr(C) pub struct Two$w { pub low: u$h = 0, pub high: u$h = 0 }\n"
  . "\@inline pub fn Two$w.whole(me: Two$w) -> u$w { me.low.to_u$w() | (me.high.to_u$w() << $h) }\npub fn two$w(x: u$w) -> Two$w { Two$w { low: (x & 0x" . 'f' x ($h / 4) . ").to_u$h(), high: (x >> $h).to_u$h() } }\n" }
result('win/api/structs.blood', "namespace win\n$head\n" . join('', map { two($_, $_ / 2) } sort keys %halves) . all_of('handles') . all_of('structs')
  . ($hand{zero_GUID} ? '' : "pub fn zero_GUID() -> GUID { GUID { a: 0, b: 0, c: 0, d: [0u8; 8] } }\n"));
result('win/api/constants.blood', "namespace win\n$head\n" . all_of('constants'));
result('win/api/interfaces.blood', "namespace win\n$head\n" . all_of('iids') . all_of('interfaces')
  . "/// Calls by address. One op for all that have the same types in C.\npub extern service Com {\n" . join('', map { $ops{$_} } sort keys %ops) . "}\n");
result('win/api/made.blood', "namespace win\n$head// What an object made in Blood has to have, and the callbacks.\n\n" . all_of('made') . "/// By the place each has.\npub extern service Slots {\n" . all_of('slots') . "}\npub extern service Code {\n" . all_of('code') . "}\n" . all_of('outs'));
my $found = grep { $_->{dll} } @{$list{win}{want}};
result('win/api/functions.blood', "namespace win\n$head\npub extern service Dll {\n" . all_of('dll') . "}\n" . all_of('functions')
  . ($found ? "/// A function that not every Windows has, 0 for none. It is looked for once.\npriv fn found(f: win.Fixed<u64>, dll: str, name: std.ffi.CStr) -> u64 needs { Rt, std.Unsafe } {\n    let at = f.get()\n    if at > 1 { return at }\n    if at == 1 { return 0 }\n    let library = Rt.LoadLibraryExW(w(dll).units[..], 0, 0x800)\n    at = if library == 0 { 0 } else { Rt.GetProcAddress(library, name) }\n    f.set(if at == 0 { 1 } else { at })\n    at\n}\n" : ''));
result('win/api/all.blood', "namespace win\n$head\n/// What the generated calls need.\npub bundle Calls = { Rt, Dll, Com }\n/// What code of the host needs to use this package.\npub bundle Kit = { Rt, Basis, Dll, Com, Code, Slots }\n");
\%made_files
});
put_file($_, $files->{$_}) for keys %$files;

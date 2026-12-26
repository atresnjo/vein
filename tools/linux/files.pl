#!/usr/bin/perl
# The types of files an app opens, on its input as CFBundleDocumentTypes of an Info.plist: for each a line `MIME-TYPE ENDING...`.
# Endings that the system knows keep its type; the others get application/x-NAME, which the package declares: files.pl ID.
use strict; use warnings;
my $id = shift // ''; my $in = do { local $/; <STDIN> } // '';
my ($types) = $in =~ m{<key>CFBundleDocumentTypes</key>\s*<array>(.*)}s or exit;
my %mime = (txt => 'text/plain', md => 'text/markdown', markdown => 'text/markdown', html => 'text/html', htm => 'text/html', css => 'text/css', csv => 'text/csv', json => 'application/json',
  xml => 'application/xml', pdf => 'application/pdf', zip => 'application/zip', png => 'image/png', jpg => 'image/jpeg', jpeg => 'image/jpeg', gif => 'image/gif', webp => 'image/webp',
  svg => 'image/svg+xml', heic => 'image/heic', tiff => 'image/tiff', mp3 => 'audio/mpeg', m4a => 'audio/mp4', wav => 'audio/x-wav', flac => 'audio/flac', ogg => 'audio/ogg',
  mp4 => 'video/mp4', m4v => 'video/mp4', mov => 'video/quicktime', webm => 'video/webm', mkv => 'video/x-matroska', ics => 'text/calendar', vcf => 'text/vcard', eml => 'message/rfc822');
# Apple's names for whole kinds.
my %kind = ('public.plain-text' => ['text/plain', 'txt'], 'public.text' => ['text/plain', 'txt'], 'public.utf8-plain-text' => ['text/plain', 'txt'], 'net.daringfireball.markdown' => ['text/markdown', 'md', 'markdown'],
  'public.html' => ['text/html', 'html', 'htm'], 'public.json' => ['application/json', 'json'], 'public.xml' => ['application/xml', 'xml'], 'com.adobe.pdf' => ['application/pdf', 'pdf'],
  'public.png' => ['image/png', 'png'], 'public.jpeg' => ['image/jpeg', 'jpg', 'jpeg'], 'com.compuserve.gif' => ['image/gif', 'gif'], 'public.svg-image' => ['image/svg+xml', 'svg'],
  'public.image' => ['', qw(png jpg jpeg gif webp)], 'public.movie' => ['', qw(mp4 mov webm mkv)], 'public.audio' => ['', qw(mp3 m4a wav flac ogg)], 'public.folder' => ['inode/directory']);
my (%of, @order);
sub add { my ($m, @e) = @_; push @order, $m unless $of{$m}; $of{$m}{$_} = 1 for @e; $of{$m} ||= {} }
sub ending { my $e = lc shift; return unless $e =~ /^[a-z0-9][a-z0-9_+-]*$/; add($mime{$e} // "application/x-" . ($id =~ s/.*\.//r) . "-$e", $e) }
while ($types =~ m{<key>(CFBundleTypeExtensions|LSItemContentTypes)</key>\s*<array>(.*?)</array>}sg) {
  my ($what, $list) = ($1, $2);
  for my $v ($list =~ m{<string>\s*(.*?)\s*</string>}sg) {
    if ($what eq 'CFBundleTypeExtensions') { ending($v); next }
    my $k = $kind{$v} or next;
    if ($k->[0]) { add(@$k) } else { ending($_) for @$k[1 .. $#$k] }
  }
}
print join(' ', $_, sort keys %{$of{$_}}), "\n" for @order;

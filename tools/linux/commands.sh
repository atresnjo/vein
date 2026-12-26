# `vein package` and `doctor` for Linux, sourced by bin/vein: docs/linux-build.md.

xml() { printf %s "$1" | sed 's/&/\&amp;/g; s/</\&lt;/g; s/>/\&gt;/g; s/"/\&quot;/g'; }

# Which menu it stands in, from Apple's category.
linux_category() {
  case ${CATEGORY#public.app-category.} in
    developer-tools) echo 'Development;' ;; graphics-design) echo 'Graphics;' ;; photography) echo 'Graphics;Photography;' ;; music) echo 'AudioVideo;Audio;' ;; video) echo 'AudioVideo;Video;' ;;
    *games) echo 'Game;' ;; education) echo 'Education;' ;; reference | books) echo 'Education;' ;; business | finance) echo 'Office;Finance;' ;; productivity) echo 'Office;' ;;
    social-networking) echo 'Network;InstantMessaging;' ;; news | travel | weather | navigation) echo 'Network;' ;; healthcare-fitness | medical | lifestyle | sports | food-drink) echo 'Utility;' ;; *) echo 'Utility;' ;;
  esac
}
# PROGRAM: the entry in the menus, which also says what files and links the app opens.
linux_desktop() {
  mimes=$(linux_files | awk '{ printf "%s;", $1 }'; for s in $SCHEMES; do printf 'x-scheme-handler/%s;' "$s"; done)
  printf '[Desktop Entry]\nType=Application\nVersion=1.5\nName=%s\n' "$NAME"
  [ -z "$LINUX_ABOUT" ] || printf 'Comment=%s\n' "$LINUX_ABOUT"
  # %U: files and links, as addresses. Quotes, for a path may have blanks.
  printf 'Exec="%s" %%U\nIcon=%s\nTerminal=false\nCategories=%s\nStartupNotify=true\nStartupWMClass=%s\nX-GNOME-UsesNotifications=true\n' "$1" "$ID" "$(linux_category)" "$ID"
  [ -z "$mimes" ] || printf 'MimeType=%s\n' "$mimes"
}
# The types of files that only this app knows.
linux_mime() {
  linux_files | awk '$1 ~ /^application\/x-/' > "$out/mime.own"; [ -s "$out/mime.own" ] || return 0
  echo '<?xml version="1.0" encoding="UTF-8"?>'; echo '<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">'
  while read -r type ends; do
    printf '  <mime-type type="%s"><comment>%s</comment>' "$type" "$(xml "$NAME: ${ends%% *}")"; for e in $ends; do printf '<glob pattern="*.%s"/>' "$e"; done; echo '</mime-type>'
  done < "$out/mime.own"
  echo '</mime-info>'
}
# What app stores show. A store wants more than this: a summary, pictures, a licence, all of which are the app's to say, in apps/APP/metainfo.xml.
linux_metainfo() {
  if [ -f "apps/$app/metainfo.xml" ]; then cat "apps/$app/metainfo.xml"; return; fi
  printf '<?xml version="1.0" encoding="UTF-8"?>\n<component type="desktop-application">\n  <id>%s</id>\n  <name>%s</name>\n  <summary>%s</summary>\n  <metadata_license>CC0-1.0</metadata_license>\n' "$ID" "$(xml "$NAME")" "$(xml "${LINUX_ABOUT:-$NAME}")"
  printf '  <description><p>%s</p></description>\n  <launchable type="desktop-id">%s.desktop</launchable>\n  <content_rating type="oars-1.1"/>\n  <releases><release version="%s" date="%s"/></releases>\n</component>\n' "$(xml "${LINUX_ABOUT:-$NAME}")" "$ID" "$VERSION" "$(perl -MPOSIX=strftime -e 'print strftime "%Y-%m-%d", gmtime($ENV{SOURCE_DATE_EPOCH} || time)')"
}

# What polkit has to know to ask for the user's password when the app wants to be sure that it is them (`confirm` in system/settings.blood):
# only the system's administrator can say it, and a package they install. The app says so, and why, as for Face ID.
linux_policy() { # DIR, which gets ID.policy
  why=$(printf %s "$PLIST" | perl -0ne 'print $1 if m{<key>NSFaceIDUsageDescription</key>\s*<string>(.*?)</string>}s'); [ -n "$why" ] || return 0
  mkdir -p "$1"
  {
    printf '<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE policyconfig PUBLIC "-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN" "http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd">\n<policyconfig>\n'
    printf '  <action id="%s.confirm">\n    <description>%s</description>\n    <message>%s</message>\n    <icon_name>%s</icon_name>\n' "$ID" "$(xml "$NAME")" "$why" "$ID"
    printf '    <defaults><allow_any>no</allow_any><allow_inactive>no</allow_inactive><allow_active>auth_self</allow_active></defaults>\n  </action>\n</policyconfig>\n'
  } > "$1/$ID.policy"
}

# Ubuntu from 24.04 on lets a program make namespaces only when AppArmor has a profile for it, and WebKitGTK shuts web pages into some.
# This one names the app and allows it that, as Ubuntu's own do for the browsers; it takes nothing away from it.
linux_apparmor() { # DIR PROGRAM: DIR gets a file named ID
  grep -q webkitgtk "$out/link/late.used" || return 0
  mkdir -p "$1"
  printf '# Lets the web views of %s shut their pages into a sandbox. It restricts nothing.\nabi <abi/4.0>,\ninclude <tunables/global>\n\nprofile "%s" "%s" flags=(unconfined) {\n  userns,\n\n  include if exists <local/%s>\n}\n' "$NAME" "$ID" "$2" "$ID" > "$1/$ID"
}
# What the .deb does with it as it comes and goes: DIR is its control folder. The file is the administrator's to change.
linux_apparmor_scripts() {
  echo "/etc/apparmor.d/$ID" > "$1/conffiles"
  there="[ -d /sys/kernel/security/apparmor ] && command -v apparmor_parser >/dev/null"
  printf '#!/bin/sh\nset -e\nif [ "$1" = configure ] && %s; then apparmor_parser -r -T -W "/etc/apparmor.d/%s" || true; fi\n' "$there" "$ID" > "$1/postinst"
  printf '#!/bin/sh\nset -e\nif [ "$1" = remove ] && [ -f "/etc/apparmor.d/%s" ] && %s; then apparmor_parser -R "/etc/apparmor.d/%s" 2>/dev/null || true; fi\n' "$ID" "$there" "$ID" > "$1/postrm"
  chmod +x "$1/postinst" "$1/postrm"
}

# DIR: what lies in /usr/share of a system, or ~/.local/share of a person. PROGRAM is what the menus start.
linux_share() { # DIR PROGRAM
  mkdir -p "$1/applications" "$1/metainfo"
  linux_desktop "$2" > "$1/applications/$ID.desktop"
  linux_metainfo > "$1/metainfo/$ID.metainfo.xml"
  linux_mime > "$out/mime.xml"; if [ -s "$out/mime.xml" ]; then mkdir -p "$1/mime/packages"; cp "$out/mime.xml" "$1/mime/packages/$ID.xml"; fi
  if [ -f "apps/$app/icon.png" ]; then
    if ! fresh "$out/icons/16.png" "apps/$app/icon.png" tools/linux/icon.pl; then mkdir -p "$out/icons"; perl tools/linux/icon.pl "apps/$app/icon.png" "$out/icons" 512 256 128 64 48 32 24 16 || die "no icons could be made of apps/$app/icon.png"; fi
    for f in "$out/icons"/*.png; do s=$(basename "$f" .png); mkdir -p "$1/icons/hicolor/${s}x$s/apps"; cp "$f" "$1/icons/hicolor/${s}x$s/apps/$ID.png"; done
  fi
}

# The licences of all that is in the program or beside it: the app's own, Vein's and of what is in it, Blood's and of what is in its library.
linux_licenses() { # DIR
  mkdir -p "$1"; blood_at=$(dirname "$(command -v blood)")
  for f in "apps/$app"/LICENSE* "apps/$app"/THIRD_PARTY*; do [ ! -f "$f" ] || cp "$f" "$1/"; done
  cp LICENSE "$1/Vein.txt"; cp THIRD_PARTY.md "$1/Vein-third-party.md"
  for f in LICENSE:Blood.txt THIRD-PARTY-NOTICES.md:Blood-third-party.md UNICODE-LICENSE.txt:Unicode.txt; do [ ! -f "$blood_at/${f%%:*}" ] || cp "$blood_at/${f%%:*}" "$1/${f#*:}"; done
  if [ -f "$bundle/resources/fonts/STIXTwoMath-Regular.otf" ]; then cp host/android/draw/math/OFL.txt "$1/STIXTwoMath.txt"; fi
}

# The packages the program does not start without, as Debian names them: those of the libraries in it, in the version it was linked with at least.
linux_needs() {
  "$(dirname "$nm")/llvm-readelf" -dV "$bundle/$NAME" > "$out/needed"
  glibc=$(grep -o 'GLIBC_[0-9.]*' "$out/needed" | sort -t_ -u -k2 -V | tail -1); glibc=${glibc#GLIBC_}
  sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' "$out/needed" | while read -r so; do awk -v so="$so" '$2 == so { print $3 }' tools/linux/libs; done | LC_ALL=C sort -u |
    sed "s/^libc6\$/libc6 (>= $glibc)/; s/^libgtk-4-1\$/libgtk-4-1 (>= 4.14)/" | paste -s -d , - | sed 's/,/, /g'
}
# Whether the app plays, records or films: by a part it names in USES, or by a sound (system/feel.blood), whose service every host has and
# only the app's code tells of.
linux_plays() {
  case " $(echo $USES) " in *" video "* | *" camera "* | *" microphone "*) return ;; esac
  LC_ALL=C grep -aq 'sound\.play\|sound\.load' "$lib"
}
# And those it works better with: of the libraries it loads later, and what plays media.
linux_likes() {
  { while read -r so; do awk -v so="$so" '$2 == so { print $3 }' tools/linux/libs; done < "$out/link/late.used" | if linux_plays; then cat; else grep -v gstreamer || true; fi
    ! linux_plays || printf 'gstreamer1.0-plugins-base\ngstreamer1.0-plugins-good\ngstreamer1.0-plugins-bad\ngstreamer1.0-libav\ngstreamer1.0-pulseaudio\n'
    case " $USES " in *" camera "*) echo gstreamer1.0-pipewire ;; esac
    case " $USES " in *" location "* | *" map "*) echo geoclue-2.0 ;; esac
    case $PLIST in *NSFaceIDUsageDescription*) echo polkitd ;; esac
    echo xdg-desktop-portal; } | LC_ALL=C sort -u | paste -s -d , - | sed 's/,/, /g'
}

# A .deb, for Debian, Ubuntu and what comes of them, and a .tar.gz with a small installer for one person, for all others.
package_linux() {
  build_linux >/dev/null
  pkg=${LINUX_PACKAGE:-$(printf %s "$app" | tr '_' '-')}
  case $pkg in [!a-z0-9]* | *[!a-z0-9+.-]* | ?) die "LINUX_PACKAGE in apps/$app/vein.conf is small letters, digits, + . and -, not $pkg" ;; esac
  root="$out/package"; rm -rf "$root"; mkdir -p "$root/deb/usr/lib/$pkg" "$root/deb/usr/bin" "$root/control" "$root/tar"
  cp -R "$bundle/." "$root/deb/usr/lib/$pkg/"; find "$root" -name .DS_Store -exec rm {} +
  ln -s "../lib/$pkg/$NAME" "$root/deb/usr/bin/$pkg"
  linux_share "$root/deb/usr/share" "/usr/lib/$pkg/$NAME"; linux_policy "$root/deb/usr/share/polkit-1/actions"
  linux_apparmor "$root/deb/etc/apparmor.d" "/usr/lib/$pkg/$NAME"; [ ! -d "$root/deb/etc" ] || linux_apparmor_scripts "$root/control"
  linux_licenses "$root/deb/usr/share/doc/$pkg/licenses"
  { printf 'Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\nUpstream-Name: %s\nComment: %s, Vein, Blood and what is in them: the texts are in /usr/share/doc/%s/licenses.\n' "$NAME" "$NAME" "$pkg"; } > "$root/deb/usr/share/doc/$pkg/copyright"
  # The version of a package begins with a digit.
  case $VERSION in [0-9]*) ;; *) die "VERSION in apps/$app/vein.conf has to begin with a digit for Linux" ;; esac
  {
    printf 'Package: %s\nVersion: %s\nArchitecture: %s\nMaintainer: %s\nInstalled-Size: %s\n' "$pkg" "$VERSION" "$deb" "${LINUX_MAKER:-$NAME <$pkg@localhost>}" "$(du -sk "$root/deb" | cut -f1)"
    printf 'Depends: %s\nRecommends: %s\nSection: misc\nPriority: optional\nDescription: %s\n' "$(linux_needs)" "$(linux_likes)" "${LINUX_ABOUT:-$NAME}"
  } > "$root/control/control"
  (cd "$root/deb" && find . -type f ! -path './etc/*' | LC_ALL=C sort | sed 's|^\./||' | perl -MDigest::MD5 -ne 'chomp; open my $f, "<:raw", $_ or die; print Digest::MD5->new->addfile($f)->hexdigest, "  $_\n"') > "$root/control/md5sums"
  perl tools/linux/pack.pl deb "$root/control" "$root/deb" "$out/${pkg}_${VERSION}_$deb.deb" || die "the .deb could not be packed"
  # For the archive: the app's folder as it is, what the menus need beside it, and the installer.
  cp -R "$bundle" "$root/tar/app"; find "$root/tar" -name .DS_Store -exec rm {} +
  linux_share "$root/tar/share" "@PROGRAM@"; linux_policy "$root/tar/polkit"; linux_apparmor "$root/tar/apparmor" "@PROGRAMS@"
  linux_licenses "$root/tar/licenses"
  sed "s|@ID@|$ID|g; s|@PACKAGE@|$pkg|g; s|@VERSION@|$VERSION|g" tools/linux/install.sh > "$root/tar/install"; printf '%s\n' "$NAME" > "$root/tar/name"; chmod +x "$root/tar/install"
  perl tools/linux/pack.pl tar "$root/tar" "$out/$pkg-$VERSION-linux-$arch.tar.gz" "$pkg-$VERSION" || die "the archive could not be packed"
  rm -rf "$root"
  [ -n "$LINUX_MAKER" ] || echo "vein: LINUX_MAKER in apps/$app/vein.conf says who made the package, as in: LINUX_MAKER='Ann Example <ann@example.com>'" >&2
  echo "$ROOT/$out/${pkg}_${VERSION}_$deb.deb"; echo "$ROOT/$out/$pkg-$VERSION-linux-$arch.tar.gz"
}

doctor_linux() {
  for t in clang ld.lld llvm-ar llvm-nm llvm-objcopy llvm-strip; do if got=$(linux_llvm $t 2>/dev/null); then good "$got"; else bad "$t: brew install llvm@22 lld@22, or apt install clang lld llvm"; fi; done
  for a in arm64 x64; do if (linux_arch $a) >/dev/null 2>&1; then good "Linux' libraries for $a"; else bad "Linux' libraries for $a: tools/linux/box --$a sysroot"; fi; done
  if command -v sway >/dev/null && command -v Xvfb >/dev/null; then good "a desktop without a screen, here"
  elif got=$(tools/linux/box "--$arch" run uname -m 2>/dev/null); then good "the container, $got"; else bad "the container: docs/linux-build.md"; fi
  [ -z "$app" ] || good "$NAME is $ID, version $VERSION"
}

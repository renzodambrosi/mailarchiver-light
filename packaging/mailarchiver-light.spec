Name: mailarchiver-light
Version: %{app_version}
Release: 1
Summary: Archivio locale di posta con ricerca e OCR
License: GPL-3.0-only AND GPL-2.0-or-later
BuildArch: x86_64
Requires: ca-certificates, xdg-utils, poppler-utils, ghostscript, tesseract, openssl-libs, bzip2-libs, xz-libs
Recommends: ImageMagick
Requires: tesseract-langpack-ita, tesseract-langpack-eng, tesseract-langpack-fra, tesseract-langpack-deu
Recommends: xterm
%description
Mail Archiver Light con interfaccia web locale, SQLite, IMAP e importazione PST.
%install
install -Dm755 /work/build/linux/MailArchiver %{buildroot}/usr/bin/%{name}
install -Dm755 /opt/readpst %{buildroot}/usr/libexec/%{name}/readpst
install -Dm644 /deps/libpst-0.6.76/COPYING %{buildroot}/usr/share/licenses/%{name}/COPYING.libpst
install -Dm644 /work/LICENSE %{buildroot}/usr/share/licenses/%{name}/LICENSE
install -Dm644 /work/THIRD-PARTY.txt %{buildroot}/usr/share/licenses/%{name}/THIRD-PARTY.txt
install -Dm644 /work/third_party/re2/LICENSE %{buildroot}/usr/share/licenses/%{name}/RE2-LICENSE.txt
install -Dm644 /work/packaging/%{name}.desktop %{buildroot}/usr/share/applications/%{name}.desktop
install -Dm644 /work/packaging/%{name}.svg %{buildroot}/usr/share/icons/hicolor/scalable/apps/%{name}.svg
install -d %{buildroot}/usr/share/doc/%{name}
install -m644 /work/README.md /work/README.en.md /work/MailArchiver.example.ini "/work/MailArchiver Manual.rtf" /work/MailArchiver.esempio.ini /work/LIBSODIUM-LICENSE.txt "/work/Manuale MailArchiver.rtf" %{buildroot}/usr/share/doc/%{name}/
%files
%defattr(-,root,root,-)
/usr/bin/%{name}
/usr/libexec/%{name}
/usr/share/licenses/%{name}
/usr/share/applications/%{name}.desktop
/usr/share/icons/hicolor/scalable/apps/%{name}.svg
/usr/share/doc/%{name}

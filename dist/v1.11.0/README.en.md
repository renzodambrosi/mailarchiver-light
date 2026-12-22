# Mail Archiver Light

[Italiano](README.md) · **English** · [User manual](MailArchiver%20Manual.rtf) · [Sample INI](MailArchiver.example.ini)

Original Mail Archiver Light code is licensed under [GPL-3.0-only](LICENSE). Third-party components retain their own licenses.

Mail Archiver Light is a single-user mail archive written in C++17 with built-in SQLite FTS5 and a local web interface. It grew out of Mail Archiver Win. See [VERSION](VERSION) or the application header for the current version.

Select **IT** or **EN** next to the circular theme icon. **Auto** uses Italian when the browser prefers Italian (including it-IT and it-CH) and English otherwise. Reload after changing your browser preference. This setting leaves messages, saved filter values and OCR languages unchanged. The theme icon offers Automatic (follow system changes), Light and Dark. Your browser remembers the choice for this address.

Open **Import** and click **Active configuration file** to select the full path to `MailArchiver.ini` for copying. If a message has no text body, the viewer previews BMP, PNG, JPEG, GIF, WebP and AVIF images supported by your browser, including those in previously archived mail.

## 1.5.0

PDF and Office preview with original downloads. IMAP deposit supports optional STARTTLS and manual or automatic filter batches. Stream tar.bz2, tbz2 and tar.xz archives. Optional Apache Tika fallback and isolated image decoding with ImageMagick. Office preview requires LibreOffice. Tika requires Java and the standalone JAR.

## 1.4.3

IMAP sync. Leaving a date field with no time sets From to 00:00:00 and Until to 23:59:59 in the browser time zone. Explicit times are preserved. Bounds are inclusive to the second. Leave both date and time empty on either side for an open bound.

## 1.4.2

Image OCR. Classic TIFF files with truncated data blocks are flagged as errors and indexing continues. Each image, including images in Office documents, has a 30-second budget including language retries. Set ocr_timeout_immagine = 30 in [indicizzazione] (1–3600 seconds). Increase this for very large images or multipage TIFF files. Original files are preserved. Windows no longer waits indefinitely when another process holds the output pipe open.

## 1.4.1

In IMAP accounts choose “Link existing Takeout archive” for Gmail. Select a folder including subfolders and preview. Imported files with X-Gmail-Labels are counted once, excluding local trash. Check ownership and completeness as headers cannot prove ownership. The suggested date is the latest Google receipt minus 48 hours. Edit in local time and confirm within one hour to replace the sync cursor. Earlier messages will be excluded from incremental sync. No IMAP UIDs are created and no messages are downloaded or deleted. Use separate folders for different accounts. Wait for any active sync to finish.

## 1.4.0

Interrupted path imports and syncs resume after restart, excluding destructive operations. Direct mbox files resume from the saved block. Folders and compressed archives replay a verified prefix without storing it again. Keep input unchanged. Under Export, verify EML and blob integrity via SHA-256 and download a CSV. Avoid concurrent changes. SQLite credentials support a portable password of at least 12 characters across Light 1.4 and Server 1.9. Mail remains unencrypted. Protect the file and only use trusted copies. Enter the password in Server migration or open the offline database in Light and unlock credentials under Export. Review accounts before enabling them.

## 1.3.0

In IMAP accounts choose Reconcile Gmail. It checks All Mail via Message-ID and X-GM-MSGID and links UIDs only after byte-exact SHA-256 and local verification, without deleting or changing the sync date. UID + shows verified links versus candidates. Even minor Takeout differences prevent linking. Takeout checks numbered volume sequences, read errors and skipped files before advancing the checkpoint. Without a manifest it cannot detect a missing final volume. Always confirm completeness.

## Install on Linux with a package manager

Download the x86_64 package for your distribution from [Releases](https://github.com/renzodambrosi/mailarchiver-light/releases). Open a terminal in your download directory. Use only the commands for your system. These filenames refer to version 1.2.2.

**Debian 12/13 and Ubuntu 22.04/24.04**

```bash
sudo apt update
sudo apt install ./mailarchiver-light_1.2.2-1_amd64.deb
```

**Fedora and Rocky Linux 9/10**

```bash
sudo dnf install ./mailarchiver-light-1.2.2-1.x86_64.rpm
```

The local packages are unsigned. Check them against the release's `SHA256SUMS`. APT and DNF resolve dependencies using enabled repositories. They install libcurl, certificates, desktop support, Poppler, Ghostscript and Tesseract with Italian, English, French and German language data.

APT installs `pst-utils` for Outlook archives. Since 1.0.3 the RPM includes `/usr/libexec/mailarchiver-light/readpst` (libpst 0.6.76), which works without EPEL. An explicit `readpst` path in MailArchiver.ini takes precedence. Leave it blank to use the bundled copy. This command is not added to the system PATH. See `/usr/share/licenses/mailarchiver-light/COPYING.libpst` for the license and `libpst_0.6.76.orig.tar.gz` in the same release for the complete unmodified source. LibreOffice is optional.

Supported image attachments appear below the message body. Images already displayed via CID are not duplicated. Tesseract indexes embedded images in DOCX, XLSX, PPTX and OpenDocument. DOC, XLS and PPT also require LibreOffice. Click “With OCR” to browse processed parts, 100 per page. Select “Office and OpenDocument only” or narrow the list by MIME type. Each document counts once, even with multiple images. The ocr_min_byte threshold and ocr_max_immagini_office limit in [indicizzazione] apply. Under Indexing, choose “Reindex Office and OpenDocument only” for archived attachments, including those with existing text. Queued, running and oversized files are excluded.

### Startup, data and updates

Open **Applications → Mail Archiver Light** under Network/Internet. The launcher opens the default terminal to show the log and starts your browser. Keep the terminal open while using the app and press Ctrl+C to exit. You can also run `mailarchiver-light` without sudo. With `mailarchiver-light --no-browser`, open http://127.0.0.1:8765 manually.

The package stores `MailArchiver.ini`, `dati/`, `esportazioni/`, `importa/` and `temp/` in `~/.local/share/mailarchiver-light/` or `$XDG_DATA_HOME/mailarchiver-light/`. To migrate from the portable build, close the application and make a backup. Before starting the installed version, copy the INI and the entire `dati` folder, including `credentials.key` if present, to that directory. Do not merge databases. Installed documentation is in `/usr/share/doc/mailarchiver-light/`.

To update, close the app and repeat the install command with the new file. Removing the package with `sudo apt remove mailarchiver-light` or `sudo dnf remove mailarchiver-light` preserves personal data.

## Resume Gmail sync after Google Takeout

1. Create a **Gmail** account. Leave scheduled sync off for the first import.
2. Under **Import**, select the account in **Google Takeout** and confirm only if the export covers the entire mailbox. Put all volumes in one dedicated folder and import the folder in a single job. For partial exports, leave the account unlinked.
3. If known, enter the export start time in the browser’s local time zone. Avoid using the download date. Otherwise the app uses the most recent Google delivery timestamp on messages with X-Gmail-Labels and goes back 48 hours. The sender’s Date header is ignored. The checkpoint stays unchanged if no usable date is available, no messages were imported or recognized as duplicates, or the importer reported errors.
4. Check the job log. Use the suggested sync date or select **Since last sync** for scheduled checks. An extra hour is included for overlap. Explicit scheduled ranges take precedence.

Linking applies to this import only. It cannot certify completeness or infer IMAP UIDs. Incremental sync can miss older gaps or backdated additions. Choose **All** to check the entire mailbox, especially before enabling remote cleanup.

## Download and update the portable version

Choose a version in [dist](dist). Each directory includes SHA-256 checksums, RTF documentation, example settings and binaries for that version.

| System | File to copy | First release requirements |
|---|---|---|
| Windows 10/11 x64 | `windows-x86_64/MailArchiver.exe` | System DLLs. Static MinGW-w64 build |
| Linux x86_64 | `linux-x86_64/MailArchiver` | glibc ≥ 2.34, libgcc_s, libcurl.so.4. SQLite, libstdc++ and libsodium bundled in 1.0.0 |
| macOS | Experimental local build | No verified Mac binary in 1.0.0 |

Use a private, writable folder. Before updating, export the entire archive from **Export / Maintenance**, close the program and replace only the executable. Running it directly from the release history gives each version its own data folder. To roll back, use the matching backup in a separate folder.

**Linux** — from the repository root for release 1.2.2, run

```bash
(cd dist/v1.2.2 && sha256sum -c SHA256SUMS)
mkdir -p "$HOME/MailArchiver"
install -m 755 dist/v1.2.2/linux-x86_64/MailArchiver "$HOME/MailArchiver/"
cd "$HOME/MailArchiver"
./MailArchiver
```

To suppress automatic browser launch run `./MailArchiver --no-browser` and open http://127.0.0.1:8765. Press Ctrl+C to exit. Root privileges are unnecessary.

The first run creates `MailArchiver.ini`. Linux and macOS portable builds import from `importa` beside the executable by default. To add other paths, use

```ini
[importazione]
cartella1 = /home/mario/Posta
cartella2 = /mnt/backup/Takeout
```

Tools are found using explicit paths in `[strumenti]`, then `strumenti/` beside the application, PATH, `/opt/homebrew/bin` and `/usr/local/bin`. For example, set `ghostscript = /usr/bin/gs`. Leave `tessdata` blank to use system models. Check the startup log.

### Credentials and backups

SQLite exports exclude account passwords and OAuth tokens by default. After restoring, re-enter passwords and authorize OAuth accounts again. To keep encrypted credentials, select Include account credentials before each export. On Windows they are tied to the user profile. On Linux and macOS keep dati/credentials.key separately. Messages, attachments and account settings remain readable. A backup without credentials temporarily needs space in the data directory for a database snapshot.

Windows uses DPAPI. Linux and macOS use libsodium secretbox with a key in `dati/credentials.key`, created with permissions 0600 when credentials are first saved. A SQLite backup does not include that key. Keep it separately in a secure place. When switching platforms, enter passwords again and reauthorize OAuth accounts. The database stores messages and attachments unencrypted. Keep services on localhost.

## Build and dependencies on Linux

With an account that can access the repository, run

```bash
git clone https://github.com/renzodambrosi/mailarchiver-light.git
cd mailarchiver-light
```

Local builds use system libcurl and libsodium. SQLite, miniz and the interface are bundled. OCR, PDF, EPS and PST tools are optional for local builds. If your distribution is too old for the portable binary, build on the target machine with a recent g++.

### Debian 12/13 and Ubuntu 22.04/24.04

```bash
sudo apt update
# Runtime for 1.0.0 (libcurl4t64 on Ubuntu 24.04 and Debian 13)
sudo apt install ca-certificates libgcc-s1 xdg-utils
sudo apt install libcurl4t64 || sudo apt install libcurl4
# Build dependencies
sudo apt install git build-essential python3 libcurl4-openssl-dev libsodium-dev libssl-dev liblzma-dev libbz2-dev
# Optional tools
sudo apt install poppler-utils ghostscript pst-utils tesseract-ocr \
  tesseract-ocr-ita tesseract-ocr-eng tesseract-ocr-fra tesseract-ocr-deu
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

### Fedora and Rocky Linux 9/10

On **Rocky**, enable CRB and EPEL for extra packages if permitted on your system.

```bash
sudo dnf install dnf-plugins-core
sudo dnf config-manager --set-enabled crb
sudo dnf install epel-release
```

On both **Fedora** and **Rocky**, run

```bash
sudo dnf install ca-certificates libgcc libcurl xdg-utils
sudo dnf install git make gcc gcc-c++ python3 libcurl-devel libsodium-devel openssl-devel xz-devel bzip2-devel
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

For PDF and OCR, install packages available on your release. If libcurl-minimal is already installed, check `ldd build/linux/MailArchiver` for libcurl.so.4 first. Find the provider of readpst for PST support.

```bash
sudo dnf install poppler-utils ghostscript tesseract
sudo dnf install tesseract-langpack-ita tesseract-langpack-eng tesseract-langpack-fra tesseract-langpack-deu
dnf provides '*/readpst'
sudo dnf install libpst   # if dnf lists this package
tesseract --list-langs
```

If [OCR models](https://packages.fedoraproject.org/pkgs/tesseract-tessdata/tesseract-langpack-ita/) are missing, download the .traineddata files listed in the Windows section and set `tessdata` to their directory. Install LibreOffice from your package manager for uncommon formats such as WPD, PUB and VSD.

### Experimental macOS build

Install the Apple tools with `xcode-select --install` and then [Homebrew](https://brew.sh/). From the project folder run

```bash
brew install python libsodium openssl xz
brew install poppler tesseract tesseract-lang ghostscript libpst
make -j4 PLATFORM=macos CXX=clang++ CC=clang
./build/macos/MailArchiver
```

The second line adds optional parsers including [libpst](https://formulae.brew.sh/formula/libpst). The executable targets the architecture of the build machine. It is unsigned and has not been notarized. This port has not been tested on macOS.

## Common features

- Import **EML, EMLX, MSG, MBOX**, including Google Takeout with labels as folders, **ZIP, TAR, TGZ**, entire directory trees and **PST/OST** with readpst.
- Sync **IMAP** accounts including Gmail and Microsoft 365 with OAuth2. Delete archived messages from the server after verifying byte-for-byte reconstruction.
- Preserve original message bytes with SHA-256 verification. Identical attachments share one copy.
- Search by keyword or combine fields with AND, OR, exclusions, dates and folders. Search **inside attachments** including PDF, Word, Excel, PowerPoint (docx/xlsx/pptx and doc/xls/ppt), OpenDocument, RTF, HTML, plain text, SVG, DXF, EPS/PS, attached email and ZIP. Use **OCR** for images and scanned PDFs.
- Create, move or drag virtual folders, automate action queues with filters, use local trash, export mbox or ZIP and back up the entire database.

The SQLite database `dati/archivio.sqlite` includes FTS5 indexes. Open [MailArchiver Manual.rtf](MailArchiver%20Manual.rtf) in Word or another RTF reader.

### Import from Thunderbird

Close Thunderbird and work on a copy of the account folder under `Mail` or `ImapMail`. Add it under `[importazione]`, restart and choose **Import this entire folder**. For one mailbox, choose `Inbox` or `Inbox.msf`. Mail Archiver detects each mailbox independently, even in a mixed export.

- **mbox** — `Inbox` is one file containing multiple messages.
- **Maildir** — `Inbox` is a directory. Messages in `Inbox/cur` and `Inbox/new` go into the same mailbox. The `new` directory is optional. Temporary files under `tmp` and hidden files are skipped. Message files need no extension. To import a single mailbox, open `Inbox` and choose **Import this entire folder**.

An `.msf` index alone is insufficient. Recursive import reads each mailbox once and maps `Customers.sbd/Smith` to `Customers/Smith` under your destination.

The **Jobs** summary counts indexes without local mail and messages skipped because their `X-Mozilla-Status` marks them as deleted. The source copy stays unchanged.

Only locally downloaded messages are available. For IMAP, finish offline synchronization before copying the profile or use direct IMAP sync. Maildir messages marked T are skipped. S marks read messages and F marks flagged messages. See [Thunderbird folder storage](https://source-docs.thunderbird.net/en/latest/backend/folder_storage.html).

## 1. Windows first launch

1. Copy `dist/v1.2.2/windows-x86_64/MailArchiver.exe` to a writable folder such as `C:\MailArchiver`.
2. Double-click it. The first run creates `MailArchiver.ini`, `dati`, `esportazioni`, `temp` and `importa`, then opens http://127.0.0.1:8765.
3. Keep the console window open while you work. **Close it to quit**. The log also goes to `dati/mailarchiver.log`.

[MailArchiver.example.ini](MailArchiver.example.ini) lists settings, defaults and example paths. For a new installation copy it beside the EXE as `MailArchiver.ini`. Remove the leading semicolon only on settings you wish to change. Comments must be on separate lines. `porta = 9000 ; note` will not work.

Windows SmartScreen may warn that the EXE is unsigned. Verify the source and checksum before choosing *More info → Run anyway*.

Import, IMAP sync and searching messages, text attachments, HTML, RTF, docx/xlsx/pptx, odt/ods/odp, SVG, DXF, ZIP and attached messages work without extra tools. See section 2 for PDF, OCR, PostScript, uncommon formats and PST.

## 2. Optional external tools

The application searches in this order.

1. Paths configured in `MailArchiver.ini` under `[strumenti]`.
2. The `strumenti` folder beside the EXE and subfolders up to five levels deep.
3. Standard installation paths under `C:\Program Files` for Tesseract and Ghostscript.

The console lists detected tools at startup. `(non trovato)` means “not found”. For a portable setup, use this layout.

```
C:\MailArchiver\
├─ MailArchiver.exe
├─ MailArchiver.ini
└─ strumenti\
   ├─ poppler\Library\bin\pdftotext.exe, pdftoppm.exe, *.dll
   ├─ tesseract\tesseract.exe, *.dll, tessdata\ita.traineddata, eng.traineddata, …
   ├─ gs\bin\gswin64c.exe, gsdll64.dll   (+ gs\lib, gs\Resource)
   └─ readpst\readpst.exe, *.dll
```

| Tool | Purpose | Download | Placement |
|---|---|---|---|
| **Poppler** (pdftotext, pdftoppm) | PDF text and rendering scanned pages for OCR | [Windows releases](https://github.com/oschwartz10612/poppler-windows/releases), `Release-<version>.zip` | Extract to `strumenti\poppler`. The executables are in `Library\bin`. |
| **Tesseract OCR** | Images and scanned PDFs | [UB Mannheim](https://github.com/UB-Mannheim/tesseract/wiki), `tesseract-ocr-w64-setup-<version>.exe` | Install in `C:\Program Files\Tesseract-OCR` or copy that folder to `strumenti\tesseract`. |
| Tesseract languages | Italian, French, German and others | Select *Additional language data* or download `ita.traineddata`, `eng.traineddata`, `fra.traineddata` and `deu.traineddata` from [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast). | Put models in Tesseract’s `tessdata` folder or set `tessdata` in the INI. |
| **Ghostscript** | EPS and PostScript text and OCR | [Ghostscript AGPL Release](https://ghostscript.com/releases/gsdnld.html), Windows 64-bit | Install under `C:\Program Files\gs\gs<version>\bin\gswin64c.exe` or copy the `gs<version>` folder to `strumenti\gs`. |
| **readpst** (libpst) | Outlook .pst and .ost archives | Look for libpst/readpst in [Cygwin](https://cygwin.com) or search MSYS2 with `pacman -Ss libpst`. | Copy `readpst.exe` and its DLLs (including `cygwin1.dll` and required `cyg*.dll` for Cygwin) to `strumenti\readpst`. Alternatively, drag messages from Outlook into a folder as .msg files and import it. |

Built-in readers handle **Office 97–2003** .doc, .xls and .ppt files, even with incorrect extensions. LibreOffice is optional. When available, it automatically retries compatible documents if the built-in reader fails or finds no text. It also handles WPD, PUB and VSD. Leave libreoffice blank for automatic detection and restart the application.

**Restart Mail Archiver** after installing or changing tools. To process skipped attachments, use **Export / Maintenance → Indexing → Retry parts without text**. Click the no text count to list attachments, filter by MIME type and open messages. Select a type and click “Retry only this MIME type” to process every page of matching parts while leaving other formats untouched. This includes skipped and failed attachments without text. Failed parts are also listed 100 per page. The MIME filter and targeted retry cover all pages of failures for the selected type. Message bodies, digital signatures, empty or out-of-range files and active or queued parts are excluded.

### Explicit INI paths

Paths set manually take priority over automatic detection.

```ini
[strumenti]
tesseract   = C:\Program Files\Tesseract-OCR\tesseract.exe
tessdata    = C:\Program Files\Tesseract-OCR\tessdata
pdftotext   = C:\MailArchiver\strumenti\poppler\Library\bin\pdftotext.exe
pdftoppm    = C:\MailArchiver\strumenti\poppler\Library\bin\pdftoppm.exe
ghostscript = C:\Program Files\gs\gs10.05.1\bin\gswin64c.exe
readpst     = C:\MailArchiver\strumenti\readpst\readpst.exe
```

Set OCR priority under `[indicizzazione]` using `lingue = it,en,fr,de`. Each language needs its corresponding .traineddata file.

### Microsoft 365 / Outlook.com (OAuth2)

The application creates this section at first launch. Choose one of the [tenant values](https://learn.microsoft.com/en-us/entra/identity-platform/v2-protocols-oidc).

| tenant | Allowed accounts |
|---|---|
| `organizations` (default even if blank) | Work or school |
| `consumers` | Personal Microsoft accounts including Outlook.com and Hotmail |
| `common` | Both types |
| Directory GUID or verified domain such as `contoso.onmicrosoft.com` | One Microsoft Entra organization |

```ini
[microsoft]
client_id = 9e5f94bc-e8a4-4e73-b8be-63364c29d753
redirect_uri = https://localhost
tenant = organizations
```

The public ID belongs to Thunderbird. Microsoft may show that name during sign-in, and your organization’s policies may block access. In **IMAP accounts**, add Microsoft 365 and click **Authorize Microsoft**. With the default redirect the browser may stop at `https://localhost/?code=…`. Even if the page fails to load, copy the entire URL into the authorization dialog and click **Complete**. Never share the URL or code. Existing INI files are left untouched. Replace the section and restart to apply these settings.

For your own Entra application use its client ID and a registered redirect such as `http://localhost:8765/api/oauth/ms/callback` to return automatically. Device codes require the app to allow that flow.

1. In [Microsoft Entra](https://entra.microsoft.com), choose **App registrations → New registration**. Select accounts in any organization and personal accounts.
2. Under **Authentication → Add a platform → Mobile and desktop applications**, register `http://localhost:8765/api/oauth/ms/callback`.
3. In **API permissions → Office 365 Exchange Online**, add the delegated permission `IMAP.AccessAsUser.All`. Copy the application (client) ID to `client_id`.

For **Gmail**, enable two-step verification and create a [Google app password](https://myaccount.google.com/apppasswords). Use it as your account password.

### Optional IMAP deposit server

In **Import**, select **Enable IMAP deposit server**. In Thunderbird or Outlook add an IMAP account using `127.0.0.1`, port `1143`, **STARTTLS if configured** and the username and password shown on that page. The password is generated automatically unless set in the INI. Folders always appear empty. Copy or move messages to INBOX or folders created in the client. The server stores them byte for byte under `IMAP/<name>` and confirms only after saving. Test with a copy first.

```ini
[imap_deposito]
certificato =
chiave =
porta = 1143
; Set both paths to require STARTTLS
indirizzo = 127.0.0.1
utente = archivio
; blank = automatically generated
password =
```

### Preview and import

Click a PDF or Office document to choose **Preview** or **Download original**. LibreOffice converts supported Office documents to a temporary PDF. The download keeps the original bytes even if conversion fails. TAR archives compressed with BZip2 or XZ (`.tar.bz2`, `.tbz2`, `.tar.xz`) are streamed.

[ImageMagick](https://imagemagick.org/script/download.php) decodes images, including pictures embedded in documents, in a separate resource-limited process before Tesseract. Without ImageMagick, OCR uses Tesseract directly. Install `imagemagick libreoffice` on Debian/Ubuntu or `ImageMagick libreoffice` on Fedora. Rocky may require EPEL for ImageMagick. On Windows place tools with their libraries under `strumenti` or set their paths in `[strumenti]`.

For a fallback when other parsers return no text, install Java 17 and the full [Tika App](https://repo.maven.apache.org/maven2/org/apache/tika/tika-app/3.4.0/) (tested with `tika-app-3.4.0.jar`). Save it as `strumenti/tika-app.jar` or set `tika`. Each fallback starts a local JVM. Tika Server is unnecessary.

```ini
[strumenti]
tika =
java =
magick =
libreoffice =
```

Set `certificato` and `chiave` to a PEM chain and unencrypted PEM private key. Restrict key access to the application user. Restart and select STARTTLS in the client. An incomplete or invalid pair prevents startup. Without both settings the connection is unencrypted, for localhost only.

When filters are active, new deposits are grouped under Jobs for preview and confirmation. Enable automatic filtering for new deposits under Import. A periodic check processes the batch after at least 15 seconds of inactivity. Configured deletions will also run automatically.

## 3. Building on Windows

The project uses C++17. Libraries in `third_party/` are linked statically.

| Library | Version | License | Purpose |
|---|---|---|---|
| SQLite amalgamation | 3.55.0 | Public domain | Database and FTS5 search |
| cpp-httplib | 0.70.0 | MIT | Web server |
| nlohmann/json | 3.12.0 | MIT | JSON |
| miniz | 3.1.2 | MIT | Deflate and ZIP |
| libcurl (static, Windows Schannel TLS) | 8.24.0 | curl (MIT-like) | IMAP and HTTPS |
| RE2 | 2022-06-01 | BSD | Regular expressions |

`third_party/curl-win/` contains prebuilt libcurl. Rebuild it with `build-env/build-curl.sh`, which downloads missing sources from curl.se. At build time `tools/embed.py` embeds the web interface from `ui/` in the executable.

### 3a. Windows with MSYS2 (recommended)

1. Download [MSYS2](https://www.msys2.org/) and run `msys2-x86_64-<date>.exe`. The default folder is `C:\msys64`.
2. Open **MSYS2 MINGW64** from Start. Avoid the MSYS and UCRT64 shells for this build.
3. Update MSYS2 and install the compiler and tools.
   ```bash
   pacman -Syu
   ```
   If the window closes, reopen it and repeat `pacman -Syu`. Then run
   ```bash
   pacman -S --needed git make python mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-openssl mingw-w64-x86_64-bzip2 mingw-w64-x86_64-xz
   ```
4. Download the project and build it.
   ```bash
   cd /c/
   git clone https://github.com/renzodambrosi/mailarchiver-light.git
   cd mailarchiver-light
   sh build-env/build-curl.sh --force   # rebuild libcurl with your compiler (1–2 minutes)
   make PLATFORM=windows CROSS= -j4
   ```
5. The output is `build/windows/MailArchiver.exe`, normally `C:\mailarchiver-light\build\windows\MailArchiver.exe`.

Leaving `CROSS=` empty selects the MSYS2 g++, gcc and windres tools instead of the Linux cross-compiler.

### 3b. Cross-compile from Debian with MinGW-w64

```bash
sudo apt install make python3 g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 zstd curl
sh build-env/windows-libs.sh
make PLATFORM=windows -j4
x86_64-w64-mingw32-objdump -p build/windows/MailArchiver.exe | grep 'DLL Name'
```

If several compiler variants are installed, choose the POSIX variants of gcc and g++ with `update-alternatives`. Test under Wine with `python3 tools/smoke.py build/windows/MailArchiver.exe`. On Linux use `python3 tools/smoke.py build/linux/MailArchiver`.

### Publish a new release

Use a clean checkout on Linux x86_64 with Linux and Windows build tools, dpkg-deb, Docker, curl and objdump. On Debian run `sudo apt install dpkg docker.io curl binutils desktop-file-utils` and check Docker access.

`build-env/rocky.sh` builds the RPM in Rocky Linux 9. The Dockerfile checks source hashes and builds libsodium and readpst with static libpst. The container uses Rocky's libcurl and runs rpmbuild with automatic ELF dependency detection. To rebuild the RPM alone, run the following from the project root.

```bash
mkdir -p build/rpm-out
python3 tools/manuale.py "build/rpm-out/Manuale MailArchiver.rtf"
python3 tools/manuale.py "build/rpm-out/MailArchiver Manual.rtf" --en
bash build-env/rocky.sh build/rpm-out
```

Running `make` alone leaves VERSION unchanged. For a coordinated release, run

```bash
make release
python3 tools/bundles.py  # Gitea packages in build/bundles/vX.Y.Z
git add VERSION dist "Manuale MailArchiver.rtf" "MailArchiver Manual.rtf"
git commit -m "Mail Archiver Light v$(cat VERSION)"
git tag "v$(cat VERSION)"
git push origin main "v$(cat VERSION)"
```

The script increments the patch version (1.0.0 → 1.0.1), rebuilds and tests Linux and, when Wine is installed, Windows. It creates `dist/vX.Y.Z/` with SHA256SUMS and documentation, preserves existing versions and restores VERSION on failure.

Standard Linux builds depend on the build system’s libraries including libsodium and libstdc++. The first release used Debian 12 headers, static libstdc++ and libsodium, plus `build-env/compat-arc.c` with `-Wl,--wrap=arc4random` for glibc 2.34. To include a Mac build, set VERSION to the next patch on the Mac, build there, copy the executable to `build/macos/MailArchiver` on Linux and run `python3 tools/release.py --mac` instead of `make release`.

## 4. Source layout

| File | Purpose |
|---|---|
| `src/main.cpp` | Startup, single instance, job registration and browser launch |
| `src/config.*` | Read MailArchiver.ini and find external tools |
| `src/db.*` | SQLite schema, one connection per thread and WAL |
| `src/mime.*` | Offset-based MIME parsing (RFC 5322/2045/2047/2231) |
| `src/store.*` | Compressed message skeleton, deduplicated attachments, byte-exact reconstruction and SHA-256 verification |
| `src/cfb.h`, `src/oldoffice.*` | OLE Compound File reader and Office 97–2003 text extraction |
| `src/importer.*`, `src/msg.*` | Import EML, EMLX, MBOX, Takeout, ZIP, TAR, TGZ and PST, parse MSG using CFB/MAPI |
| `src/extract.*` | Attachment indexing and OCR workers, external tools |
| `src/imap.*` | IMAP client over libcurl, sync, remote deletion and Microsoft OAuth2 |
| `src/imap_server.*` | IMAP deposit server for copying mail from a client |
| `src/search.*` | Keyword and advanced search, FTS5 and trigram substring matching |
| `src/filters.*` | Automatic filters and action queues |
| `src/archive.*` | Folders, trash, exports, backups and compaction |
| `src/web.*` | HTTP server and JSON API |
| `ui/` | Embedded HTML, JS, CSS and translations |

## Export and format limitations

- **Export the entire archive** defaults to SQLite and creates a .sqlite snapshot. Restore it by replacing `dati/archivio.sqlite` while the application is closed.
- Choose EML by folder or one mbox per folder to download a ZIP containing the folder tree. Each message appears in all its assigned folders. Single mbox and gzip-compressed mbox include each message once. These four formats omit local trash without content, text indexes and OCR results for images and PDFs. Reimporting requires indexing again. Use SQLite for a full backup.
- The deposit service supports explicit STARTTLS and optional implicit IMAPS.
- Compressed RTF bodies in RTF-only .msg files are not decoded.

## Boolean search and regular expressions

Click ⓘ beside **Search everywhere** or **Text**. The former also searches headers and indexed attachments. The latter searches only the message body.

- `receipt & payment` requires both words in the same message, possibly in different fields in Search everywhere.
- `receipt | payment` requires at least one word.
- `(escaped & (horse | dog))` requires escaped and either animal. `&` takes precedence over `|`. Use up to 32 terms and 16 levels of parentheses. Use quotes to protect phrases from operators.

Enable **Regex** for an individual field to use [RE2](https://github.com/google/re2) (bundled version 2022-06-01, license in `third_party/re2/LICENSE`). Enter `receipt\s+\d+` without delimiters to find Receipt 123. Fields are matched separately. Matching distinguishes accents and ignores case unless prefixed with `(?-i)`. The limit is 2048 bytes. Lookaround and backreferences are unsupported. Regex scans can be slow, especially without date or folder limits.

Filters remember both Regex settings. Filters saved before 1.1.0 retain their original syntax to prevent unintended automatic actions. Edit the text and create a new filter to use the new syntax.

## Imports, IMAP sync and filter actions

By default, when an IMAP sync or a file or folder import adds new messages and at least one enabled filter has actions, the job waits for confirmation, even across restarts. In Jobs, choose Apply filters to run the currently enabled rules in priority order on just those new messages. The first matching rule wins, even with no actions. Content searches wait for indexing. Each export action creates one file per matching filter for the entire job, available in Export / Maintenance. The same job completes when all actions finish. Finish without filters keeps the messages without running any actions. IMAP deposits still run filters automatically. Apply now on the Filters page searches the entire archive.

Selected messages, all search results and filter actions support a single .mbox, a compressed .mbox.gz, EML by folder in a ZIP or one mbox per folder in a ZIP. SQLite is only available for the entire archive.

### IMAP detection

**Pausing jobs and importing TGZ** — In Jobs, pause and resume active imports and IMAP syncs. Wait for Paused. The current batch or external conversion may need to finish. Keep the application running. Pausing holds a worker. Cancel stops work at the next safe point. Previously stored messages remain in the archive. TAR, TAR.GZ and TGZ are read sequentially. Mbox messages are processed one at a time. EML, EMLX, MSG, Maildir and Takeout labels are read directly. Progress tracks input bytes. Memory depends on the largest message. No extracted mailbox is written to disk. PST, OST, ZIP and nested archives may require temporary storage. If reading fails, committed messages remain. Repeat the import to skip duplicates. During TAR import, Jobs shows recent input MB/s (compressed for TGZ), processed messages per second including duplicates, and estimated time remaining. The estimate excludes attachment indexing.

**Addresses** — All combines senders and recipients. A message counts once even if the same address appears in both roles. Clicking sets Exact email address. Click an address to search for that exact mailbox. Recipients include To, CC and BCC. Group by domain works independently in each tab. Each email counts once per domain even with multiple recipients. Click a domain to search that exact domain in the selected role. Subdomains are separate. Expand a domain to see addresses and counts, 50 per page. Click an address to find its messages. One message can count towards several addresses in a domain. Export domain CSV downloads all addresses in the expanded domain with counts for the active tab, across all pages. Each message counts once per role and address, excluding local trash. SQLite builds the initial index in the background and resumes on restart. Counts are partial until it finishes. Imports and deletions update the counts automatically. Click Address or Email to sort, then click again to reverse. Export CSV downloads all matching pages in the selected order with message counts (UTF-8, comma-separated). Wait for indexing to finish for complete counts. A leading apostrophe protects addresses starting with a spreadsheet formula character.

Enter your email address in IMAP accounts, leave Server blank and click Detect IMAP settings. The app checks built-in providers, HTTPS Autoconfig files published by the domain and Thunderbird ISPDB. If needed, it checks DNS SRV records, uses MX records to identify selected providers, then tries imap.domain and mail.domain. External lookups receive the domain without the full address or password. If you enter a server, it checks ports 993 and 143 directly. Review the source and server before choosing a suggestion. Save and click Test.

**IMAP cleanup** — Off by default. Choose manual, scheduled or both, and an age in days (90 suggested). After successful sync, before filters, the app checks archived messages in synced folders even outside the sync range. It uses server arrival time, downloads older candidates again and compares SHA-256 with the intact local copy. The default moves messages to trash and requires MOVE and a detectable trash folder. Permanent deletion is irreversible, runs without further confirmation and requires UIDPLUS. Gmail also requires MOVE and a second check in trash. If this check fails, the message stays in trash. Cleanup keeps local copies. Filters may delete them and your provider may empty the trash.

### Connection and sign-in

Prefer SSL/TLS or STARTTLS with certificate verification. STARTTLS stops if the server refuses encryption. None sends mail and normal passwords in clear text. Choose a normal or app password, Microsoft OAuth2, SCRAM-SHA-256 with ASCII credentials or a TLS client certificate with SASL EXTERNAL if the server supports it. Enter the path to the .p12 or .pfx file on the machine running the app and its password in Password. Keep the file separately from the backup. NTLM and Kerberos/GSSAPI are unavailable.

### Periodic checks

Enable automatic sync per account, set an interval from 1 to 10080 minutes and choose Since last sync (default), All, Last 24 hours, Last 7 days or Last 30 days. Keep the program running. The first check starts after the selected interval. Since last sync retrieves all mail when no previous date exists, then uses a one-hour overlap and skips duplicates. A queued or running sync prevents another for that account. Automatic checks with no new messages or errors do not stay in Jobs.

### Dates and time zones

The original Date header stays in the message. Mail Archiver stores UTC timestamps. The host system time zone determines displayed message dates and date searches. Missing or unknown zones are treated as UTC. Synchronization uses IMAP receipt time (INTERNALDATE). Manually entered times use the browser time zone. Rolling windows last 24, 168 or 720 hours.

### Filter preview

In Jobs click Apply filters. Wait for indexing if necessary. The preview counts each new message only in its first matching enabled filter, including exceptions without actions. Review counts and ordered actions. Confirm and apply runs the queue, including any deletions. Cancel keeps the job waiting. If rules or matches change, open the preview again.

### Filters without confirmation

In IMAP accounts enable automatic sync and select Automatically apply filters in bulk after each scheduled sync. This option defaults to off. Enabled rules apply only to new messages from that scheduled sync. Processing waits for indexing when necessary. Each export action creates one file per matching filter. Local and server deletions also run without preview or confirmation. Existing waiting jobs, manual syncs and file imports still require confirmation.

### Exchange calendars

As of 1.2.26, sync and IMAP deletion searches skip recognized Microsoft 365 calendar roots and their descendants before opening them. Inbox invitations remain regular messages. Add a custom root such as `Company calendar/*` to **Excluded folders**. If the name matches a real mail folder, add `+Calendar` there to turn off calendar detection for this account.

## Publishing to Gitea and GitHub

For maintainers, the `origin` remote points to Gitea over HTTPS and `github` points to the public GitHub repository. Use Python 3.10+, `requests` and an authenticated GitHub CLI. Provide the Gitea token at the prompt or via `GITEA_TOKEN`. Keep credentials out of URLs.

After building packages and tagging the current commit on `main`, check the files and publish with release notes stored outside the repository. The first command only checks local files. If an upload stops, repeat the second command with the same files and notes. The two hosts are updated separately.

```sh
python3 tools/publish.py
python3 tools/publish.py --publish ../notes.md
python3 tools/publish.py --verify
```

## 1.5.1

Import mbox.gz and mbx.gz directly. PDF and EPS OCR now uses a per-page time budget. SQLite backups optionally preserve suspended jobs and filter state, including password-protected backups. Jobs are held without replaying destructive operations.

## 1.6.0

Implicit TLS for IMAP deposit, TAR.GZ exports and streamed EML and attachment downloads. Optional local Tika Server and isolated Office conversions with Docker or Podman.

Set certificato, chiave and porta_tls = 1993 under [imap_deposito] to add IMAPS alongside STARTTLS. Under [strumenti] set tika_porta = 9998 for an existing Tika Server on 127.0.0.1. For isolated Office conversion run docker build -f build-env/Dockerfile.office -t mailarchiver-office:1 . from the source root and set office_container = docker (or use podman for both). The offline container sees only the document and its temporary output. There is no local fallback on failure. Allow temporary disk space for downloads.

## 1.6.1 – Transferred jobs and temporary space

In Jobs, use Restart for held imports, syncs and integrity checks. Select the original source again in Import or enable the corresponding account. Review batch opens actions for previously imported messages. Close job keeps those messages.

For an original MBOX with a portable checkpoint, the application verifies the prefix before continuing. Transferred parameters exclude absolute paths, secrets and deletion commands.

Fast recovery for compressed archives is optional. Reserve local space for all decompressed messages. Once preparation is complete, restarting on the same installation can skip committed records. Interrupted preparation must run again. Direct streaming remains the default.

Check services tests Tika Server and the LibreOffice container. Allow space for a temporary EML when viewing large messages. Previews are partial above 8 MiB of encoded body. Download the original to read it in full.

## 1.7.0 – Data protection and schedules

In Export open Data protection and schedules. Set intervals in hours for backups and SHA-256 checks of messages and attachments. Both default to disabled (0). The scheduler queues one maintenance task at a time. Leave the program running. Intervals count from the last scheduled start.

Each SQLite backup is reopened to check its structure and references. Schedule separate SHA-256 checks for message and attachment data. Automatic backups exclude credentials. Only registered automatic copies beyond the configured count (default 3) are removed after a new copy passes verification. Keep an independent copy on another device.

Below the free space reserve (default 256 MiB) operations may stop with an error. Indexing waits until space is available. The threshold is checked periodically and does not allocate space. Allow additional temporary space for large transfers.

The default limit of 100 messages applies per IMAP cleanup and per automatic batch with deletion rules. The preliminary count can include messages that would later be excluded. If blocked, review the jobs before proceeding manually. Manual operations remain under your control.

After a crash during filtering, check the held batch and any remote actions already performed before confirming further actions. An import with CRC or truncation errors may have committed some messages. Repair the source and retry. In-app alerts refresh every minute and list up to ten jobs. No external messages are sent.

## 1.7.1 – Address directory performance

Sorting by increasing message count now uses a dedicated index with alphabetical tie breaking. After upgrading, the first startup may need additional disk space and time to create this index. See BENCHMARK.md in the repository for the synthetic workload and measurement conditions.

## 1.8.0 – Dashboard and attachment search

Open Dashboard for the last 12 active months by message date, original EML size, database size and IMAP account totals. A message in several folders counts once per account. Estimated savings count repeated references to shared data, excluding compression.

Find duplicates groups active messages by nonempty Message-ID and sender. Review opens the group in Archive. Different SHA-256 values indicate different originals. Compare the messages and select individual copies before using local deletion. There is no automatic deletion. Copies merged during import cannot appear separately.

In advanced search, enter pdf or .pdf under Extension, or an exact MIME type such as image/jpeg. Matching ignores case. Each condition applies to the message, so two conditions may match different attachments.

## 1.9.0 – Storage, conversations and restore

In Dashboard open Largest attachments. Inspect the message or choose Delete email and confirm the deletion mode. This removes the whole message. Shared data is reclaimable only after its last copy is removed. Database space may be reused internally.

In advanced search set inclusive size limits in KiB (1 KiB = 1024 bytes). Each attachment condition checks for at least one match. Different conditions may match different attachments.

In the reader choose Conversation. Search follows Message-ID, References and In-Reply-To across indirect replies. Choose Save search above the folder tree to create a smart folder. Opening it reruns the query. The × removes only the saved search.

Configure a destination under IMAP accounts and create the remote mailbox first. Choose Restore to IMAP for selected messages or all results, enter the account ID and mailbox name and check the destination. APPEND copies messages with seen and flagged status. The server receipt date may change. Interrupted transfers leave completed copies in place. Repeating may create duplicates.

Dashboard can check GitHub daily while the application is open. This is off by default. See README for signed updates.

GPG · D4FE FC84 A0C6 428B 9466 CBE3 C4AC BDC0 E367 5DF2

Run python3 tools/update.py to check for a release. Schedule it with --apply using cron or Task Scheduler to install automatically. Requires Python 3.12+, GnuPG and GitHub access. Updates verify the signed manifest with the pinned key. Back up first. For portable archives run update.py next to the executable with the program closed. The previous binary is retained. For system installations use the signed repository below. Verify the key fingerprint before trusting it.

    base=https://raw.githubusercontent.com/renzodambrosi/mailarchiver-light/main/packages
    curl -fsSLo release-key.asc "$base/release-key.asc"
    gpg --show-keys --fingerprint release-key.asc

**Debian / Ubuntu**

    sudo install -m 644 release-key.asc /usr/share/keyrings/mailarchiver.asc
    echo "deb [signed-by=/usr/share/keyrings/mailarchiver.asc] $base/apt/ ./" | sudo tee /etc/apt/sources.list.d/mailarchiver.list
    sudo apt update && sudo apt install mailarchiver-light

**Fedora / Rocky Linux**

    sudo install -m 644 release-key.asc /etc/pki/rpm-gpg/mailarchiver.asc
    printf '%s\n' '[mailarchiver]' 'name=Mail Archiver' "baseurl=$base/rpm/" 'enabled=1' 'gpgcheck=1' 'repo_gpgcheck=1' 'gpgkey=file:///etc/pki/rpm-gpg/mailarchiver.asc' | sudo tee /etc/yum.repos.d/mailarchiver.repo
    sudo dnf install mailarchiver-light

## 1.9.1 – Matching a single attachment

Enable Match conditions on the same attachment in advanced search to combine extension, MIME type, size and attachment name or indexed content. The attachment rules form one group at the position of the first such rule. AND, OR and NOT within this group apply to each attachment. At least one attachment must match the group. Searching for PDF and a minimum size of 10240 KiB excludes mail with only a small PDF and a large JPEG. Leave the option off for independent matches. Filters and smart folders retain this setting.

Bulk actions no longer truncate results at two million IDs. Available memory still limits very large selections. Use Server 1.14.1 or later to transfer smart folders in both directions through SQLite.

## 1.10.0 – Restore and organize mail

On the desktop, Conversations groups the whole search before pagination using Message-ID, References and In-Reply-To. Expand a row to select individual messages. Actions on all results still apply to every matching message. Grouping very large searches needs additional memory.

Save a search as Group/Name to create a smart subfolder. Expand Count and edit to see its current count, reorder or rename it. Open a saved search, change the criteria and choose Use current search to update it.

Restore to IMAP accepts one destination or a prefix followed by /* to recreate the visible archive tree. Use /* alone for the root. Messages in several folders can be copied to each. Original reception time falls back to the message date and finally server time. Only byte-identical copies with matching IMAP size are skipped. Providers that rewrite messages can cause duplicates. Resume IMAP in Jobs continues the saved plan after cancellation or failure. Clearing the job discards its checkpoint.

In Overview, Auto-select suggests which copies to remove in a duplicate group by size, attachment count or date. Review before confirming because copies can differ. Remove attachment permanently rewrites the local EML, preserving its body and retaining shared data. Signatures can break. Export originals first. Busy parts and root messages cannot be stripped. Database space is reused internally until compaction.

In Export, choose Restore for a trusted mailarchive-*.sqlite file in the export directory. Type RESTORE and restart Light after validation. The entire database including accounts and filters is replaced. Allow space for both a staged copy and before-restore-*.sqlite in the private data directory. Protect that safety copy like the live database. The INI and external keys are separate.

## 1.11.0 – Storage, IMAP and updates

Conversations uses a private temporary index on disk for message links. Only groups on the requested page are returned with their member IDs. Allow temporary space and time to scan matching headers on each page. Drag a saved search onto a group or another search to nest it. Drop it on Save search to return to the root. Counts refresh on load and every five minutes while visible.

IMAP restore with /* offers the local tree or source IMAP folders, including hidden source locations. New syncs remember source paths and label names. For older messages the stored mailbox may lack the original delimiter or labels. Without IMAP data the archive path is used. Optional tolerant comparison checks Message-ID candidates and ignores line endings and changes to Received, Return-Path, Delivered-To and X-Original-To. This can skip messages differing only in those fields. Choose exact comparison for forensic copies. Neither comparison is used to authorize remote deletion.

In Dashboard choose All groups to rank duplicates by size, attachment count or date, review the proposed IDs and uncheck exceptions before local deletion. Copies may differ. The viewer can remove individual attachments. The selection and results menus preview all eligible attachments of matching messages, including those unrelated to the search term. Uncheck files to keep. Each message is committed separately. Keep the tab open. Cancellation or an error does not undo prior changes. Original EMLs and signatures are affected permanently. Back up first. Original message hashes now survive migration in both directions so the same originals are recognized on reimport.

Dashboard offers release files and checksums from GitHub. Request signed upgrade records only the selected version. Configure the external updater on the host if desired. It checks the latest version, signature and checksum before installation. If the latest version changes, confirm again. Back up before upgrading.

Portable copies only. Stop the application first. Use the actual data path, for example python3 update.py --requested ./dati/update.request. For packages use apt or dnf.

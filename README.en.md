# Mail Archiver Light

[Italiano](README.md) · **English** · [User manual](MailArchiver%20Manual.rtf) · [Sample INI](MailArchiver.example.ini) · [Changes](CHANGELOG.md)

A single-user mail archive written in C++17: one executable with built-in SQLite FTS5 and a local web interface at http://127.0.0.1:8765. It runs on Windows and Linux, with an experimental macOS port. It grew out of Mail Archiver Win. The current version is in [VERSION](VERSION) and in the application header. Changes in each version are listed in [CHANGELOG.md](CHANGELOG.md).

For several users, remote access and PostgreSQL there is [Mail Archiver Server](https://github.com/renzodambrosi/mailarchiver-server), which can import and return a Light archive.

Original code is licensed under [GPL-3.0-only](LICENSE). Third-party components retain their own licenses ([THIRD-PARTY.txt](THIRD-PARTY.txt)).

## Contents

1. [Features](#features)
2. [Installation](#installation)
3. [First launch and configuration](#first-launch-and-configuration)
4. [Optional external tools](#optional-external-tools)
5. [Mail accounts and IMAP sync](#mail-accounts-and-imap-sync)
6. [Import](#import)
7. [Search and organization](#search-and-organization)
8. [Filters and jobs](#filters-and-jobs)
9. [Dashboard, duplicates and storage](#dashboard-duplicates-and-storage)
10. [Export, backup and restore](#export-backup-and-restore)
11. [Updates](#updates)
12. [Building](#building)
13. [Releases and publishing](#releases-and-publishing)
14. [Source layout](#source-layout)

## Features

- Import **EML, EMLX, MSG, MBOX** (including mbox.gz, Google Takeout with labels as folders and Thunderbird folders), **ZIP, TAR, TGZ, TAR.BZ2, TAR.XZ**, entire directory trees and **PST/OST** with readpst.
- Sync **IMAP** accounts (Gmail, Microsoft 365 with OAuth2, any IMAP server) and optionally delete archived messages from the server after verifying byte-for-byte reconstruction.
- Keep every message **identical to the original** with SHA-256 verification. Identical attachments share one copy.
- Search by keyword or combine AND, OR, NOT, RE2 regular expressions, dates, folders and sizes, including **inside attachments**: PDF, Word, Excel, PowerPoint (including 97-2003), OpenDocument, RTF, HTML, plain text, SVG, DXF, EPS/PS, attached mail, ZIP and **OCR** of images and scanned PDFs.
- Virtual folders, smart folders (saved searches), conversations, a sender and recipient directory, automatic filters with action queues and a local trash.
- IMAP deposit server: copy mail from your mail client straight into the archive.
- Dashboard with statistics, duplicates, largest attachments and attachment removal.
- Export to mbox, EML or ZIP, full verified SQLite backups, scheduled backups and checks, restore to IMAP.
- Italian and English interface, light, dark or automatic theme.

The database is a single SQLite file (`dati/archivio.sqlite`) with FTS5 indexes. The **user manual** is [MailArchiver Manual.rtf](MailArchiver%20Manual.rtf); open it in WordPad, Word or LibreOffice.

## Installation

### Linux from the signed repository (recommended)

The APT and RPM repository is signed with GPG key `D4FE FC84 A0C6 428B 9466 CBE3 C4AC BDC0 E367 5DF2`. Download the key and check the fingerprint before trusting it:

```bash
base=https://raw.githubusercontent.com/renzodambrosi/mailarchiver-light/main/packages
curl -fsSLo release-key.asc "$base/release-key.asc"
gpg --show-keys --fingerprint release-key.asc
```

**Debian 12/13 and Ubuntu 22.04/24.04**

```bash
sudo install -m 644 release-key.asc /usr/share/keyrings/mailarchiver.asc
echo "deb [signed-by=/usr/share/keyrings/mailarchiver.asc] $base/apt/ ./" | sudo tee /etc/apt/sources.list.d/mailarchiver.list
sudo apt update && sudo apt install mailarchiver-light
```

**Fedora and Rocky Linux 9/10**

```bash
sudo install -m 644 release-key.asc /etc/pki/rpm-gpg/mailarchiver.asc
printf '%s\n' '[mailarchiver]' 'name=Mail Archiver' "baseurl=$base/rpm/" 'enabled=1' 'gpgcheck=1' 'repo_gpgcheck=1' 'gpgkey=file:///etc/pki/rpm-gpg/mailarchiver.asc' | sudo tee /etc/yum.repos.d/mailarchiver.repo
sudo dnf install mailarchiver-light
```

Updates then arrive with `apt upgrade` or `dnf upgrade`.

### Linux from a downloaded package

Alternatively download the x86_64 package from [Releases](https://github.com/renzodambrosi/mailarchiver-light/releases), open a terminal in your download directory and run only the command for your system.

```bash
sudo apt install ./mailarchiver-light_*_amd64.deb
```

```bash
sudo dnf install ./mailarchiver-light-*.x86_64.rpm
```

Local packages are not signed individually: check them against the release's `SHA256SUMS` and `SHA256SUMS.asc`. APT and DNF install libcurl, certificates, desktop support, Poppler, Ghostscript and Tesseract with Italian, English, French and German language data.

APT installs `pst-utils` for Outlook archives. The RPM includes `/usr/libexec/mailarchiver-light/readpst` (libpst 0.6.76), which works without EPEL. An explicit `readpst` path in MailArchiver.ini takes precedence. Leave it blank to use the bundled copy, which is not added to the system PATH. See `/usr/share/licenses/mailarchiver-light/COPYING.libpst` for the license and `libpst_0.6.76.orig.tar.gz` in the same release for the complete unmodified source. LibreOffice is optional.

### Startup, data and package removal

Open **Applications → Mail Archiver Light** under Network/Internet. The launcher opens the default terminal to show the log and starts your browser. Keep the terminal open while using the app and press Ctrl+C to exit. You can also run `mailarchiver-light` without sudo; with `mailarchiver-light --no-browser`, open http://127.0.0.1:8765 manually.

The package stores MailArchiver.ini, `dati/`, `esportazioni/`, `importa/` and `temp/` in **~/.local/share/mailarchiver-light/** (or `$XDG_DATA_HOME/mailarchiver-light/`). To migrate from the portable build, close the application and make a backup, then copy the INI and the entire `dati` folder, including `credentials.key` if present, to that directory before starting the installed version. Do not merge databases. Installed documentation is in `/usr/share/doc/mailarchiver-light/`.

To update a downloaded package, close the app and repeat the install command with the new file. Removing the package with `sudo apt remove mailarchiver-light` or `sudo dnf remove mailarchiver-light` preserves personal data.

### Portable version (Windows, Linux, macOS)

Choose a version in [dist](dist). Each directory includes signed SHA-256 checksums, RTF documentation, example settings and binaries for that version.

| System | File to copy | Requirements |
|---|---|---|
| Windows 10/11 x64 | `windows-x86_64/MailArchiver.exe` | system DLLs only (static MinGW-w64 build) |
| Linux x86_64 | `linux-x86_64/MailArchiver` | glibc ≥ 2.34, libgcc_s, libcurl.so.4, system libsodium and libstdc++ |
| macOS | experimental local build | no verified Mac binary |

Use a private, writable folder. Do not run the program directly inside `dist` if you want to keep the same archive across versions. To roll back, also use the matching backup in a separate folder.

**Linux** — from the repository root, with the latest version:

```bash
v=$(cat VERSION)
(cd dist/v$v && sha256sum -c SHA256SUMS)
mkdir -p "$HOME/MailArchiver"
install -m 755 dist/v$v/linux-x86_64/MailArchiver "$HOME/MailArchiver/"
cd "$HOME/MailArchiver"
./MailArchiver
```

`./MailArchiver --no-browser` suppresses the browser launch: open http://127.0.0.1:8765. Press Ctrl+C to exit. Root privileges are unnecessary.

**Windows**

1. Copy `windows-x86_64\MailArchiver.exe` from the chosen version to a writable folder such as `C:\MailArchiver\`.
2. Double-click it. The first run creates `MailArchiver.ini`, `dati`, `esportazioni`, `temp` and `importa`, then opens http://127.0.0.1:8765.
3. The console window is the program: **close it to quit**. The log also goes to `dati\mailarchiver.log`.

Windows SmartScreen may warn that the EXE is unsigned. Verify the source and checksum before choosing *More info → Run anyway*.

## First launch and configuration

Import, IMAP sync and searching messages, text attachments, HTML, RTF, docx/xlsx/pptx, doc/xls/ppt, odt/ods/odp, SVG, DXF, ZIP and attached mail work without extra tools. PDF, OCR, PostScript, uncommon formats and PST need the [external tools](#optional-external-tools).

**Language and theme** — Select **IT** or **EN** next to the theme icon to override the browser language. **Auto** uses Italian when the browser prefers Italian, including it-IT and it-CH, and English otherwise. Reload after changing your browser preference. The interface language leaves archived mail, saved filter values and OCR languages unchanged. The circular theme icon cycles through Automatic (follows system changes), Light and Dark; your browser remembers the choice for this address.

**Configuration file** — Under **Import**, **Active configuration file** shows the full path to `MailArchiver.ini`; one click selects it for copying. [MailArchiver.example.ini](MailArchiver.example.ini) lists every setting with its default and an explanation: copy it beside the program as `MailArchiver.ini` (every entry is commented out, so defaults apply) and remove the leading semicolon only on settings you want to change. Comments must be on separate lines. `porta = 9000 ; note` will not work.

**Import folders** — By default the import reads from `importa` beside the program. To add other paths, use

```ini
[importazione]
cartella1 = /home/mario/Posta
cartella2 = /mnt/backup/Takeout
```

**Credentials** — Windows uses DPAPI, tied to the user profile. Linux and macOS use libsodium secretbox with a key in `dati/credentials.key`, created with permissions 0600 when credentials are first saved. Keep the key separately in a secure place. When switching platforms, enter passwords again and reauthorize OAuth accounts. Messages and attachments are stored unencrypted: keep services on localhost.

## Optional external tools

The application searches in this order.

1. Paths configured in `MailArchiver.ini` under `[strumenti]`.
2. The **`strumenti`** folder beside the program and subfolders up to five levels deep.
3. PATH, `/opt/homebrew/bin` and `/usr/local/bin` on Linux and macOS, standard `C:\Program Files\…` paths for Tesseract and Ghostscript on Windows.

The startup log lists detected tools; `(non trovato)` means “not found”. On Linux and macOS install the tools with your package manager (see [Building](#building)). On Windows the simplest portable setup puts everything under `strumenti`:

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
| **Poppler** (pdftotext, pdftoppm) | PDF text and rendering scanned pages for OCR | [poppler-windows](https://github.com/oschwartz10612/poppler-windows/releases), `Release-<version>.zip` | extract to `strumenti\poppler` (executables are in `Library\bin`) |
| **Tesseract OCR** | images and scanned PDFs | [UB Mannheim](https://github.com/UB-Mannheim/tesseract/wiki), `tesseract-ocr-w64-setup-<version>.exe` | install in `C:\Program Files\Tesseract-OCR` **or** copy that folder to `strumenti\tesseract` |
| Tesseract languages | Italian, French, German and others | *Additional language data* in the installer, or `ita`, `eng`, `fra`, `deu.traineddata` from [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast) | models in Tesseract’s `tessdata` folder (or set `tessdata` in the INI) |
| **Ghostscript** | EPS and PostScript text and OCR | [Ghostscript AGPL Release](https://ghostscript.com/releases/gsdnld.html), Windows 64-bit | install (`C:\Program Files\gs\gs<version>\bin\gswin64c.exe`) **or** copy `gs<version>` to `strumenti\gs` |
| **readpst** (libpst) | Outlook `.pst` and `.ost` archives | the *libpst/readpst* package from [Cygwin](https://cygwin.com) or MSYS2 (`pacman -Ss libpst`) | `strumenti\readpst\readpst.exe` with its DLLs (`cygwin1.dll` and required `cyg*.dll` for Cygwin); alternatively drag messages from Outlook into a folder as `.msg` files and import it |

Built-in readers handle **Office 97–2003** `.doc .xls .ppt` files, even with incorrect extensions. LibreOffice is optional: when available it automatically retries compatible documents if the built-in reader fails or finds no text, and it also handles WPD, PUB and VSD. Leave `libreoffice` blank for automatic detection.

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

On Linux, for example, `ghostscript = /usr/bin/gs`. Leave `tessdata` blank to use system models. Set OCR languages under `[indicizzazione]` with `lingue = it,en,fr,de`; each language needs its `.traineddata` file.

### Previews, Tika, ImageMagick and isolated conversion

Click a PDF or Office document to choose **Preview** or **Download original**. LibreOffice converts supported Office documents to a temporary PDF; the download keeps the original bytes even if conversion fails. Message previews are partial above 8 MiB of encoded body: download the original to read it in full. Viewing very large messages needs temporary space for one EML.

[ImageMagick](https://imagemagick.org/script/download.php) decodes images, including pictures embedded in documents, in a separate resource-limited process before Tesseract. Without ImageMagick, OCR uses Tesseract directly. Install `imagemagick libreoffice` on Debian/Ubuntu or `ImageMagick libreoffice` on Fedora; Rocky may require EPEL for ImageMagick.

When other parsers return no text the application can fall back to Apache Tika: install Java 17 and the full [Tika App](https://repo.maven.apache.org/maven2/org/apache/tika/tika-app/3.4.0/) (tested with `tika-app-3.4.0.jar`), save it as `strumenti/tika-app.jar` or set `tika`. Each fallback starts a local JVM. Alternatively, `tika_porta = 9998` uses a Tika Server already listening on 127.0.0.1.

```ini
[strumenti]
tika =
java =
magick =
libreoffice =
```

To isolate LibreOffice in an offline container, run `docker build -f build-env/Dockerfile.office -t mailarchiver-office:1 .` from the source root and set `office_container = docker` (or use podman for both). The container sees only the document and its temporary output, and there is no local fallback on failure. **Export / Maintenance → Check services** tests Tika Server and the container.

### OCR and reindexing

Supported image attachments appear below the message body; images already displayed via CID are not duplicated. If a message has no text body, the viewer shows BMP, PNG, JPEG, GIF, WebP and AVIF images directly. Tesseract also indexes images embedded in DOCX, XLSX, PPTX and OpenDocument; DOC, XLS and PPT also need LibreOffice. `ocr_min_byte` and `ocr_max_immagini_office` in `[indicizzazione]` apply.

Each image has a 30-second budget including language retries (`ocr_timeout_immagine`, 1–3600 seconds); for PDF and EPS the budget applies per page. Increase it for very large images or multipage TIFF files. Classic TIFF files with truncated data blocks are flagged as errors and indexing continues.

**Restart Mail Archiver** after installing or changing tools. Under **Export / Maintenance → Indexing**:

- **Retry parts without text** processes skipped and failed attachments again. Click the no text count to list them, filter by MIME type and open messages; “Retry only this MIME type” processes every page of matching parts while leaving other formats untouched. Failed parts are also listed 100 per page. Message bodies, digital signatures, empty or out-of-range files and queued parts are excluded.
- **With OCR** lists processed parts, 100 per page, with an “Office and OpenDocument only” filter and a MIME filter. Each document counts once, even with multiple images.
- **Reindex Office and OpenDocument only** processes archived attachments again, including those with existing text. Queued, running and oversized files are excluded.

## Mail accounts and IMAP sync

### Settings detection

In **IMAP accounts** enter your email address, leave Server blank and click **Detect IMAP settings**. The app checks built-in providers, HTTPS Autoconfig files published by the domain and Thunderbird ISPDB. If needed, it checks DNS SRV records, uses MX records to identify selected providers and tries `imap.domain` and `mail.domain`. External lookups receive only the domain, never the full address or password. If you enter a server, it checks ports 993 and 143 directly. Review the source and server before choosing a suggestion, save and click **Test**.

### Connection and sign-in

Prefer SSL/TLS or STARTTLS with certificate verification. STARTTLS stops if the server refuses encryption. None sends mail and normal passwords in clear text. Choose a normal or app password, Microsoft OAuth2, SCRAM-SHA-256 with ASCII credentials or a TLS client certificate with SASL EXTERNAL if the server supports it: enter the path to the .p12 or .pfx file on the machine running the app and its password in Password, and keep the file separately from the backup. NTLM and Kerberos/GSSAPI are unavailable.

### Microsoft 365 and Outlook.com (OAuth2)

The application creates this section at first launch. Choose one of the [tenant values](https://learn.microsoft.com/en-us/entra/identity-platform/v2-protocols-oidc).

| tenant | Allowed accounts |
|---|---|
| `organizations` (default even if blank) | work or school |
| `consumers` | personal Microsoft accounts including Outlook.com and Hotmail |
| `common` | both types |
| directory GUID or verified domain such as `contoso.onmicrosoft.com` | one Microsoft Entra organization |

```ini
[microsoft]
client_id = 9e5f94bc-e8a4-4e73-b8be-63364c29d753
redirect_uri = https://localhost
tenant = organizations
```

The public ID belongs to Thunderbird: Microsoft may show that name during sign-in, and your organization’s policies may block access. In **IMAP accounts**, add Microsoft 365 and click **Authorize Microsoft**. With the default redirect the browser may stop at `https://localhost/?code=…`: even if the page fails to load, copy the entire URL into the authorization dialog and click **Complete**. Never share the URL or code. Existing INI files are left untouched: replace the section and restart to apply new settings.

For your own Entra application, with automatic return:

1. In [Microsoft Entra](https://entra.microsoft.com), choose **App registrations → New registration** with accounts in any organization and personal accounts.
2. Under **Authentication → Add a platform → Mobile and desktop applications**, register `http://localhost:8765/api/oauth/ms/callback`.
3. In **API permissions → Office 365 Exchange Online**, add the delegated permission `IMAP.AccessAsUser.All` and copy the application (client) ID to `client_id`.

Device codes require the app to allow that flow.

**Exchange calendars** — Sync and IMAP deletion searches skip recognized Microsoft 365 calendar roots, including localized ones, before opening them. Inbox invitations remain regular messages. Add a custom root such as `Company calendar/*` to **Excluded folders**. If a real mail folder with the same name is skipped, add `+Calendar` there to turn off calendar detection for this account. Exchange placeholder messages “Retrieval using the IMAP4 protocol failed” are not archived.

### Gmail

Enable two-step verification and create a [Google app password](https://myaccount.google.com/apppasswords). Use it as your account password.

**Resume Gmail sync after Google Takeout**

1. Create a **Gmail** account and leave scheduled sync off for the first import.
2. Under **Import**, select the account in **Google Takeout** and confirm only if the export covers the entire mailbox. Put all volumes in one dedicated folder and import the folder in a single job. For partial exports, leave the account unlinked.
3. If known, enter the export start time in the browser’s time zone, not the download date. Otherwise the app uses the most recent Google delivery timestamp on messages with X-Gmail-Labels and goes back 48 hours, ignoring the sender’s Date header. The checkpoint stays unchanged if no usable date is available, no messages were imported or recognized as duplicates, or the importer reported errors.
4. Check the job log, then sync from the suggested date or select **Since last sync** for scheduled checks. An extra hour is included for overlap; explicit scheduled ranges take precedence.

Takeout checks numbered volume sequences, read errors and skipped files before advancing the checkpoint, but without a manifest it cannot detect a missing final volume: always confirm completeness. Linking does not infer IMAP UIDs, and incremental sync can miss older gaps or backdated additions. Choose **All** to check the entire mailbox, especially before enabling server cleanup.

**Takeout already imported** — In IMAP accounts, next to Gmail, choose **Link existing Takeout archive**, select a folder including subfolders and preview. Imported files with X-Gmail-Labels are counted once, excluding local trash. Headers cannot prove ownership: check the account and completeness. The suggested date is the latest Google receipt minus 48 hours, editable in local time; confirm within one hour to replace the sync checkpoint. No IMAP UIDs are created and no messages are downloaded or deleted. Use separate folders for different accounts and wait for any active sync to finish.

**Reconcile Gmail** — Checks All Mail via Message-ID and X-GM-MSGID and links UIDs only after byte-exact SHA-256 and local verification, without deleting or changing the sync date. UID + shows verified links versus candidates. Even minor differences between Takeout and Gmail leave a message unlinked.

### Periodic checks

Enable automatic sync per account, set an interval from 1 to 10080 minutes and choose Since last sync (default), All, Last 24 hours, Last 7 days or Last 30 days. Keep the program running. The first check starts after the selected interval. Since last sync retrieves all mail when no previous date exists, then uses a one-hour overlap and skips duplicates. A queued or running sync prevents another for that account. Automatic checks with no new messages or errors do not stay in Jobs; for the others see [Job list cleanup](#job-list-cleanup).

### Dates and time zones

The original Date header stays in the message. Mail Archiver stores UTC timestamps and displays mail in the time zone of the system running the program; date searches use the same zone. Missing or unknown zones are treated as UTC. Synchronization uses IMAP receipt time (INTERNALDATE). Manually entered times use the browser time zone: with no time, From becomes 00:00:00 and Until 23:59:59, bounds are inclusive to the second and an empty field leaves that side open. Rolling windows last 24, 168 or 720 hours.

### IMAP server cleanup

Off by default. Choose manual, scheduled or both, and an age in days (90 suggested). After a successful sync, before filters, the app checks archived messages in synced folders even outside the sync range, uses server arrival time, downloads older candidates again and compares SHA-256 with the intact local copy.

The default moves messages to trash and requires MOVE and a detectable trash folder. Permanent deletion is irreversible, runs without further confirmation and requires UIDPLUS. Gmail also requires MOVE and a second check in trash; if it fails, the message stays in trash. Cleanup keeps local copies, but filters may delete them and your provider may empty the trash. For safety cleanup stops if the messages to remove exceed **Maximum messages deleted at a time** (100 by default), in IMAP accounts below the account list. The job log shows how many there are: raise the value to proceed, then lower it again. The limit applies to all accounts and to automatic filters that delete. The preliminary count can include messages that would later be excluded.

If the server refuses a command or closes the connection during a sync or a cleanup, the job waits and resumes by itself where it was: after 5 seconds, then 1, 5, 15 and 30 minutes, then every hour for about a day. It can be cancelled while waiting. To prevent interruptions the connection is renewed every 30 minutes: change the value with `riconnessione_minuti` in `MailArchiver.ini` (0 to never renew it), section `[imap]`, and restart.

If the archived copy comes from Google Takeout and differs from the server copy only in line endings, the X-GM-THRID and X-Gmail-Labels headers and mbox quoting, or because Takeout replaced non-UTF-8 characters with � (for example accented letters in old messages), it is replaced with the exact server original before deletion; extracted text, OCR and folders are kept. With any other difference the message stays on the server.

Manual deletion from the server follows the same rules: Message-ID only finds the messages, which are deleted if the content matches the archived copy. The exception is messages in local trash, whose contents were already removed from the archive.

## Import

Put files and folders in `importa` (or a path from `[importazione]`), open **Import**, choose the folder and start the import. TAR, TAR.GZ, TGZ, TAR.BZ2, TBZ2 and TAR.XZ archives and mbox files, including `mbox.gz` and `mbx.gz`, are read sequentially one message at a time without writing an extracted copy; EML, EMLX, MSG, Maildir and Takeout labels are read directly. Memory depends on the largest message. PST, OST, ZIP and nested archives may require temporary storage. If reading fails, committed messages remain: repeat the import to skip duplicates. Compressed RTF bodies in RTF-only `.msg` files are not decoded.

**Pause, resume and restart** — In **Jobs**, pause and resume active imports and syncs; wait for Paused, which may require the current batch or external conversion to finish. Pausing holds a worker. Cancel stops at the next safe point. During TAR import, Jobs shows recent input MB/s (compressed for TGZ), messages per second including duplicates and estimated time remaining, excluding attachment indexing. After a restart, interrupted path imports and syncs resume, excluding destructive operations: direct mbox files resume from the saved block, folders and compressed archives replay a verified prefix without storing it again. Keep the input unchanged.

**Fast recovery for compressed archives** — Optional: reserve local space for all decompressed messages. Once preparation is complete, restarting on the same installation can skip committed records; interrupted preparation must run again.

**Transferred jobs** — Suspended jobs from a backup or from Server appear in Jobs: **Restart** resumes imports, syncs and integrity checks after you select the source again or enable the account; **Review batch** opens actions for previously imported messages; **Close job** keeps those messages. For an MBOX with a portable checkpoint the prefix is verified before continuing. Transferred parameters exclude absolute paths, secrets and deletion commands.

### Import from Thunderbird

Close Thunderbird and work on a copy of the account folder under `Mail` or `ImapMail`. Add it under `[importazione]`, restart and choose **Import this entire folder**. For one mailbox, choose `Inbox` or `Inbox.msf`. Each mailbox format is detected automatically, even in a mixed export.

- **mbox** — `Inbox` is one file containing multiple messages.
- **Maildir** — `Inbox` is a directory. Messages in `Inbox/cur` and `Inbox/new` go into the same mailbox; `new` is optional. Temporary files under `tmp` and hidden files are skipped. Message files need no extension. To import a single mailbox, open `Inbox` and choose **Import this entire folder**.

An `.msf` index alone is insufficient. Recursive import reads each mailbox once and maps `Customers.sbd/Smith` to `Customers/Smith` under your destination. The **Jobs** summary counts indexes without local mail and messages already deleted according to `X-Mozilla-Status`. Maildir messages marked T are skipped; S and F mark read and flagged messages. Only locally downloaded messages are available: for an IMAP profile finish offline synchronization first or use direct IMAP sync. See [Thunderbird folder storage](https://source-docs.thunderbird.net/en/latest/backend/folder_storage.html).

### IMAP deposit server

Enable it under **Import** (“Enable IMAP deposit server”). In Thunderbird, Outlook or another client add an IMAP account using `127.0.0.1`, port `1143`, **STARTTLS if configured** and the username and password shown on that page (generated at first start unless set in the INI). Folders always appear empty: messages copied or moved to INBOX or folders created in the client are stored byte for byte under `IMAP/<name>`. The server confirms only after saving; test with a copy first.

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

For STARTTLS set `certificato` and `chiave` to a PEM chain and an unencrypted PEM private key readable only by the application user, restart and select STARTTLS in the client. With `porta_tls = 1993` the deposit also offers implicit IMAPS. An incomplete or invalid pair prevents startup; without both settings the connection is unencrypted, for localhost only.

When filters are active, new deposits are grouped under Jobs for preview and confirmation. Under Import you can enable automatic filtering: a periodic check processes the batch after at least 15 seconds of inactivity, configured deletions included.

## Search and organization

### Boolean search and regular expressions

Click ⓘ beside **Search everywhere** or **Text**. The former also searches headers and indexed attachments, the latter only the message body.

- `receipt & payment` requires both words in the same message, possibly in different fields in Search everywhere.
- `receipt | payment` requires at least one word.
- `(escaped & (horse | dog))` requires escaped and either animal. `&` takes precedence over `|`. Use up to 32 terms and 16 levels of parentheses. Quotes protect phrases from operators.

Enable **Regex** for an individual field to use [RE2](https://github.com/google/re2) (bundled version 2022-06-01, license in `third_party/re2/LICENSE`). Enter `receipt\s+\d+` without delimiters to find Receipt 123. Fields are matched separately. Matching distinguishes accents and ignores case unless prefixed with `(?-i)`. The limit is 2048 bytes. Lookaround and backreferences are unsupported. Regex scans can be slow, especially without date or folder limits. Filters remember both Regex settings; filters created before 1.1.0 keep their original syntax until you create a new one.

### Advanced and attachment search

- **Extension** accepts `pdf` or `.pdf`, **MIME type** an exact type such as `image/jpeg`; matching ignores case.
- Message and attachment size limits are inclusive, in KiB (1 KiB = 1024 bytes).
- By default each attachment condition needs at least one matching attachment, so different conditions may match different attachments. With **Match conditions on the same attachment**, extension, MIME type, size and attachment name or indexed content form one group at the position of the first such rule, and AND, OR and NOT apply to each attachment. Searching for PDF with a minimum size of 10240 KiB excludes mail with only a small PDF and a large JPEG. Filters and smart folders retain this setting.

### Conversations and smart folders

In the reader choose **Conversation**: search follows Message-ID, References and In-Reply-To across indirect replies. On the desktop, **Conversations** groups the whole search before pagination using a private temporary index on disk; only groups on the requested page are returned with their member IDs. Each page needs temporary space and a scan of matching headers. Expand a row to select individual messages. Actions on all results still apply to every matching message.

**Save search** above the folder tree creates a smart folder that reruns the query when opened; the × removes only the saved search. Save as `Group/Name` to create a subfolder, or drag a saved search onto a group or another search to nest it and onto Save search to return it to the root. **Count and edit** shows the current count and lets you reorder or rename; counts refresh on load and every five minutes while visible. To change the criteria, open the folder, edit the search and choose **Use current search**. Smart folders transfer in both directions with Server 1.14.1 or later.

### Addresses

**All** combines senders and recipients and counts a message once even if the same address appears in both roles; recipients include To, CC and BCC. Click an address to search for that exact mailbox. **Group by domain** works independently in each tab: click a domain to search it in the selected role (subdomains are separate) or expand it to see addresses and counts, 50 per page. Click Address or Email to sort, then again to reverse.

**Export CSV** downloads all matching pages in the selected order with message counts (UTF-8, comma-separated); **Export domain CSV** downloads all addresses in the expanded domain. Each message counts once per role and address, excluding local trash. A leading apostrophe protects addresses starting with a spreadsheet formula character. SQLite builds the index in the background and resumes on restart: counts are partial until it finishes, and imports and deletions update them automatically. Performance tests are described in `BENCHMARK.md` in the repository.

## Filters and jobs

By default, when an IMAP sync or a file or folder import adds messages and at least one enabled filter has actions, the job waits for confirmation, even across restarts. In Jobs click **Apply filters**: the preview counts each new message only in its first matching enabled filter in priority order, including exceptions without actions, and excludes duplicates. Content searches wait for indexing. Review counts and ordered actions: **Confirm and apply** runs the queue, deletions included; Cancel keeps the job waiting. If rules or matches change, open the preview again. Each export action creates one file per filter and job in Export / Maintenance. **Finish without filters** keeps the messages without actions. **Apply now** on the Filters page searches the entire archive instead.

**Filters without confirmation** — In IMAP accounts, with automatic sync enabled, select **Automatically apply filters in bulk after each scheduled sync** (off by default). Enabled rules apply only to new messages from that scheduled sync, without preview or confirmation, local and server deletions included. Existing waiting jobs, manual syncs and file imports still require confirmation. For safety a batch with deletions waits for your confirmation above **Maximum messages deleted at a time**, set in IMAP accounts.

After a crash during filtering, check the held batch and any remote actions already performed before confirming further actions. In-app alerts refresh every minute and list up to ten jobs; no external messages are sent.

### Job list cleanup

**Clear completed** and **Clear failed** remove entries from the list without touching messages, exports or indexing; running and queued jobs stay. With **Automatically clear completed** choose after how many days (1, 7, 30 or 90) completed or cancelled jobs leave the list on their own, which helps with frequent automatic syncs. The check runs at startup and every ten minutes. Failed jobs stay until you clear them.

## Dashboard, duplicates and storage

**Dashboard** shows the last 12 active months by message date, original EML size, database size and IMAP account totals (a message in several folders counts once per account). Estimated savings count repeated references to shared data, excluding compression.

**Duplicates** — Find duplicates groups active messages by nonempty Message-ID and sender; different SHA-256 values indicate different originals. Copies merged during import cannot appear separately. **All groups** ranks duplicates by size, attachment count or date and **Auto-select** suggests copies to remove: review the IDs and uncheck exceptions before local deletion, because copies can differ. Nothing is deleted without confirmation.

**Largest attachments** — Inspect the message or choose **Delete email**, which removes the whole message. **Remove attachment**, in the viewer or from the selection and results menus, permanently rewrites the local EML while preserving its body and shared data. The preview lists all eligible attachments of matching messages, including those unrelated to the search term: uncheck files to keep. Each message is committed separately, so keep the tab open; cancellation or an error does not undo prior changes. Signatures can break, and busy parts and root messages cannot be stripped. Export originals first. Shared data is reclaimable only after its last copy is removed and database space is reused internally until compaction.

## Export, backup and restore

### Formats

- **Export the entire archive** defaults to SQLite and creates a `.sqlite` snapshot, which you restore from Export or by replacing `dati/archivio.sqlite` while the application is closed. It is the only format with indexes, OCR, accounts and filters.
- Selected messages, all search results and filter actions support a single `.mbox`, a `.mbox.gz`, EML by folder in ZIP or TAR.GZ, or one mbox per folder in ZIP. Per-folder formats include each message in every assigned folder; the single mbox includes it once. These formats omit local trash, text indexes and OCR results: reimporting requires indexing again.
- EML and attachment downloads are streamed; allow space for the temporary copy.

### Credentials in backups

SQLite exports exclude account passwords and OAuth tokens by default: after restoring, re-enter passwords and authorize OAuth accounts again. To keep encrypted credentials, select **Include account credentials** before each export. On Windows they are tied to the user profile, on Linux and macOS to `dati/credentials.key`, which you keep separately. Alternatively choose a portable password of at least 12 characters, also valid for Server: mail stays unencrypted, so only use trusted copies and protect the file. On Server enter the password during migration; on Light open the offline database as an archive and unlock credentials under Export. Review accounts before enabling them. A backup without credentials temporarily needs space in the data directory for a database snapshot. Backups can also include suspended jobs and filter state: jobs are held without replaying destructive operations.

### Integrity check

Under Export choose **Verify archive integrity** to check EML and attachments with SHA-256 and download a CSV. Avoid concurrent changes. Original message hashes survive migration with Server in both directions, so the same originals are recognized on reimport.

### Data protection and schedules

Under **Export → Data protection and schedules**:

- **Backups and SHA-256 checks** of messages and attachments: intervals in hours, disabled (0) by default. The scheduler queues one maintenance task at a time and the program must stay open; intervals count from the last scheduled start. Each SQLite backup is reopened to check its structure and references, which does not replace the SHA-256 check. Automatic backups exclude credentials. Only registered automatic copies beyond the configured count (3 by default) are removed after a new copy passes verification. Keep an independent copy on another device.
- **Free space reserve** (256 MiB by default): below it, operations may stop with an error and indexing waits. It is a threshold, not an allocation: allow additional temporary space for large transfers.

An import with CRC or truncation errors may have committed some messages: repair the source and retry.

### Restoring an SQLite backup

Under Export choose **Restore** for a trusted `mailarchive-*.sqlite` file in the export directory, type RESTORE and restart Light after validation. The entire database including accounts and filters is replaced. Allow space for a staged copy and for `before-restore-*.sqlite` in the private data directory, and protect that safety copy like the live database. The INI and external keys are separate.

### Restore to IMAP

Configure a destination under IMAP accounts and create the remote mailbox first. From the selection or results actions choose **Restore to IMAP**, enter the account ID and mailbox and check the destination. APPEND copies messages with seen and flagged status. A destination followed by `/*` recreates the tree (`/*` alone starts at the root): use the local tree or the source IMAP folders, including hidden ones. Recent syncs remember source paths and label names; older messages without this data use the archive path. Messages in several folders can be copied to each. Reception time is the original one, otherwise the message date and finally server time.

Byte-identical copies with matching IMAP size are skipped. Optional tolerant comparison uses Message-ID and ignores line endings and the Received, Return-Path, Delivered-To and X-Original-To headers, so it can skip messages differing only in those fields; choose exact comparison for forensic copies. Neither comparison ever authorizes remote deletion. Providers that rewrite messages can cause duplicates. **Resume IMAP** in Jobs continues the saved plan after cancellation or failure; clearing the job discards its checkpoint.

## Updates

- **Packages from the signed repository**: `apt upgrade` or `dnf upgrade`.
- **Portable copy**: make a full backup from **Export** first, close the program and replace only the executable. Alternatively use `update.py`, shipped with every release, which verifies the signed manifest with the pinned GPG key and the checksum, keeps the previous binary and requires Python 3.12+, GnuPG and GitHub access.

```bash
python3 tools/update.py
python3 update.py --requested ./dati/update.request
```

The first command checks for a release; schedule it with `--apply` using cron or Task Scheduler to install automatically. Dashboard can check GitHub daily while the application is open (off by default) and offers release files and checksums. **Request signed upgrade** records only the selected version: the second command, run next to the executable with the program closed and the actual data path, installs it after checking version, signature and checksum. If the latest version changes, confirm again.

## Building

### Linux

To get the sources, run

```bash
git clone https://github.com/renzodambrosi/mailarchiver-light.git
cd mailarchiver-light
```

Local builds use system libcurl and libsodium; SQLite, miniz, RE2 and the interface are bundled. OCR, PDF, EPS and PST tools are optional. If your distribution is too old for the portable binary, build on the target machine with a recent g++.

**Debian 12/13 and Ubuntu 22.04/24.04**

```bash
sudo apt update
# Runtime (libcurl4t64 on Ubuntu 24.04 and Debian 13)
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

**Fedora and Rocky Linux 9/10** — On Rocky, enable CRB and EPEL first if permitted on your system.

```bash
sudo dnf install dnf-plugins-core
sudo dnf config-manager --set-enabled crb
sudo dnf install epel-release
```

On Fedora and Rocky:

```bash
sudo dnf install ca-certificates libgcc libcurl xdg-utils
sudo dnf install git make gcc gcc-c++ python3 libcurl-devel libsodium-devel openssl-devel xz-devel bzip2-devel
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

For PDF and OCR, install packages available on your release. If libcurl-minimal is already installed, check that `ldd build/linux/MailArchiver` resolves libcurl.so.4. Find the provider of readpst for PST support.

```bash
sudo dnf install poppler-utils ghostscript tesseract
sudo dnf install tesseract-langpack-ita tesseract-langpack-eng tesseract-langpack-fra tesseract-langpack-deu
dnf provides '*/readpst'
sudo dnf install libpst   # if dnf lists this package
tesseract --list-langs
```

If [OCR models](https://packages.fedoraproject.org/pkgs/tesseract-tessdata/tesseract-langpack-ita/) are missing, download the `.traineddata` files listed in the external tools table and set `tessdata`. Install LibreOffice for WPD, PUB and VSD.

### macOS (experimental)

Install the Apple tools with `xcode-select --install` and then [Homebrew](https://brew.sh/). From the project folder run

```bash
brew install python libsodium openssl xz
brew install poppler tesseract tesseract-lang ghostscript libpst
make -j4 PLATFORM=macos CXX=clang++ CC=clang
./build/macos/MailArchiver
```

The second line adds optional parsers including [libpst](https://formulae.brew.sh/formula/libpst). The executable targets the architecture of the build machine, is unsigned and not notarized, and the port has not been tested on macOS.

### Windows

The project uses C++17. Libraries in `third_party/` are linked statically.

| Library | Version | License | Purpose |
|---|---|---|---|
| SQLite amalgamation | 3.55.0 | Public domain | database and FTS5 search |
| cpp-httplib | 0.70.0 | MIT | web server |
| nlohmann/json | 3.12.0 | MIT | JSON |
| miniz | 3.1.2 | MIT | Deflate and ZIP |
| libcurl (static, Windows Schannel TLS) | 8.24.0 | curl (MIT-like) | IMAP and HTTPS |
| RE2 | 2022-06-01 | BSD | regular expressions |

`third_party/curl-win/` contains prebuilt libcurl. Rebuild it with `build-env/build-curl.sh`, which downloads missing sources from curl.se. At build time `tools/embed.py` embeds the web interface from `ui/` in the executable.

**Windows with MSYS2 (recommended)**

1. Install [MSYS2](https://www.msys2.org/) (`msys2-x86_64-<date>.exe`, default folder `C:\msys64`).
2. Open **MSYS2 MINGW64** from Start (not MSYS or UCRT64).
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
5. The output is `build/windows/MailArchiver.exe`. Leaving `CROSS=` empty selects the MSYS2 g++, gcc and windres tools instead of the Linux cross-compiler.

**Cross-compile from Debian with MinGW-w64**

```bash
sudo apt install make python3 g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 zstd curl
sh build-env/windows-libs.sh
make PLATFORM=windows -j4
x86_64-w64-mingw32-objdump -p build/windows/MailArchiver.exe | grep 'DLL Name'
```

If several compiler variants are installed, choose the POSIX variants of gcc and g++ with `update-alternatives`.

### Tests

`python3 tools/smoke.py build/linux/MailArchiver` runs the full test on Linux; with Wine installed, `python3 tools/smoke.py build/windows/MailArchiver.exe` tests the Windows build. `python3 tools/check_docs.py` checks that the Italian and English documentation match.

## Releases and publishing

Use a clean checkout on Linux x86_64 with Linux and Windows build tools, dpkg-deb, Docker, curl and objdump (on Debian `sudo apt install dpkg docker.io curl binutils desktop-file-utils`) and check Docker access. `build-env/rocky.sh` builds the RPM in Rocky Linux 9: the Dockerfile checks source hashes, builds libsodium and readpst with static libpst, uses Rocky's libcurl and runs rpmbuild with automatic ELF dependency detection. To rebuild the RPM alone:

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

The script increments the patch version, rebuilds and tests Linux and, when Wine is installed, Windows. It creates `dist/vX.Y.Z/` with SHA256SUMS and documentation, preserves existing versions and restores VERSION on failure. Add the changes to [CHANGELOG.md](CHANGELOG.md). Standard Linux builds depend on the build system’s libraries including libsodium and libstdc++; early releases used Debian 12 headers, static libstdc++ and libsodium, plus `build-env/compat-arc.c` with `-Wl,--wrap=arc4random` for glibc 2.34. To include a Mac build, set VERSION to the next patch on the Mac, build there, copy the executable to `build/macos/MailArchiver` on Linux and run `python3 tools/release.py --mac` instead of `make release`.

**Publishing to Gitea and GitHub** — For maintainers, the `origin` remote points to Gitea over HTTPS and `github` to the public GitHub repository. Use Python 3.10+, `requests` and an authenticated GitHub CLI. Provide the Gitea token at the prompt or via `GITEA_TOKEN`; keep credentials out of URLs. After building packages and tagging the current commit on `main`, check the files and publish with release notes stored outside the repository. The first command only checks local files. If an upload stops, repeat the second command with the same files and notes. The two hosts are updated separately.

```sh
python3 tools/publish.py
python3 tools/publish.py --publish ../notes.md
python3 tools/publish.py --verify
```

## Source layout

| File | Purpose |
|---|---|
| `src/main.cpp` | startup, single instance, job registration and browser launch |
| `src/config.*` | read MailArchiver.ini and find external tools |
| `src/db.*` | SQLite schema, one connection per thread and WAL |
| `src/mime.*` | offset-based MIME parsing (RFC 5322/2045/2047/2231) |
| `src/store.*` | byte-exact storage: compressed skeleton, deduplicated attachments, SHA-256 verification |
| `src/cfb.h`, `src/oldoffice.*` | OLE Compound File reader and Office 97–2003 text extraction |
| `src/importer.*`, `src/msg.*` | import EML, EMLX, MBOX, Takeout, ZIP, TAR, TGZ and PST, parse MSG using CFB/MAPI |
| `src/extract.*` | attachment indexing and OCR workers, external tools |
| `src/imap.*` | IMAP client over libcurl, sync, remote deletion and Microsoft OAuth2 |
| `src/imap_server.*` | IMAP deposit server |
| `src/search.*` | keyword and advanced search, FTS5 and trigram substring matching |
| `src/filters.*` | automatic filters and action queues |
| `src/jobs.*` | job queue, scheduling and job list cleanup |
| `src/archive.*` | folders, trash, exports, backups and compaction |
| `src/web.*` | HTTP server and JSON API |
| `ui/` | embedded HTML, JS, CSS and translations |

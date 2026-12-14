# Mail Archiver Win

Archivio di posta locale per Windows in **un solo file `MailArchiver.exe`**: niente installazione, niente
servizi, niente database esterni. Compilato in C++ con MinGW-w64 e librerie statiche: dipende solo dalle DLL di
Windows. Si usa dal browser (http://127.0.0.1:8765), con la stessa interfaccia del progetto *mailarchive*.

- Importa **EML, EMLX, MSG, MBOX** (anche Google Takeout, con le etichette come cartelle), **ZIP, TAR, TGZ**,
  intere cartelle in modo ricorsivo, **PST/OST** (con readpst).
- Sincronizza account **IMAP** (Gmail, Microsoft 365 con OAuth2, qualsiasi server IMAP); può cancellare dal server
  le email già archiviate, dopo aver verificato che l'archivio le ricostruisce byte per byte.
- Conserva ogni email **identica all'originale** (verifica con SHA-256); gli allegati uguali sono salvati una volta sola.
- Ricerca libera e avanzata (AND/OR, "non contiene", per campo, date, cartelle) anche **dentro gli allegati**:
  PDF, Word/Excel/PowerPoint (docx/xlsx/pptx e doc/xls/ppt), OpenDocument, RTF, HTML, testo, SVG, DXF, EPS/PS,
  email allegate, zip, e **OCR** di immagini e PDF scansionati.
- Cartelle virtuali (crea, sposta, trascina), filtri automatici con coda di azioni, cestino locale,
  esportazione mbox/zip, copia completa del database.

Il database è un unico file SQLite (`dati\archivio.sqlite`) con indici di ricerca FTS5.

Il **manuale per l'utente** è [`Manuale MailArchiver.rtf`](Manuale%20MailArchiver.rtf) (si apre con WordPad o Word).

---

## 1. Uso rapido

1. Copia `dist\MailArchiver.exe` in una cartella, per esempio `C:\MailArchiver\`.
2. Avvialo con un doppio clic. Al primo avvio crea `MailArchiver.ini` e le cartelle `dati`, `esportazioni`,
   `temp`, `importa`, poi apre il browser su http://127.0.0.1:8765.
3. La finestra nera è il programma: **chiudila per uscire**. Contiene anche il registro (copiato in `dati\mailarchiver.log`).

Tutte le impostazioni, con il valore predefinito e la spiegazione, sono in
[`MailArchiver.esempio.ini`](MailArchiver.esempio.ini): copialo accanto all'exe come `MailArchiver.ini`
(ogni voce è commentata, quindi valgono i predefiniti) e togli il `;` solo alle righe che vuoi cambiare.
Un commento deve stare su una riga sua: `porta = 9000 ; nota` non funziona.

Windows SmartScreen può avvisare che l'exe non è firmato: *Ulteriori informazioni → Esegui comunque*.

Senza programmi aggiuntivi funzionano già: importazione, sincronizzazione IMAP, ricerca nel testo delle email e in
allegati di testo, HTML, RTF, docx/xlsx/pptx, odt/ods/odp, SVG, DXF, zip, email allegate.
Per PDF, OCR, PostScript, vecchi formati Office e PST servono i programmi del capitolo 2.

---

## 2. Programmi esterni (facoltativi)

Il programma li cerca in quest'ordine:

1. il percorso indicato in `MailArchiver.ini`, sezione `[strumenti]`;
2. la cartella **`strumenti`** accanto all'exe, in qualsiasi sottocartella (fino a 5 livelli);
3. i percorsi di installazione standard (`C:\Program Files\…`) per Tesseract e Ghostscript.

All'avvio la finestra del programma elenca cosa ha trovato (`tesseract: …` oppure `(non trovato)`).
La soluzione più semplice e "portabile" è mettere tutto dentro `strumenti`:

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

| Programma | Serve per | Dove si scarica | Cosa mettere in `strumenti` |
|---|---|---|---|
| **Poppler** (pdftotext, pdftoppm) | testo dei PDF; pagine dei PDF scansionati da passare all'OCR | https://github.com/oschwartz10612/poppler-windows/releases → `Release-<versione>.zip` | estrai lo zip in `strumenti\poppler` (gli exe sono in `Library\bin`) |
| **Tesseract OCR** | OCR di immagini e PDF scansionati | https://github.com/UB-Mannheim/tesseract/wiki → `tesseract-ocr-w64-setup-<versione>.exe` | installalo normalmente (viene trovato in `C:\Program Files\Tesseract-OCR`) **oppure** copia quella cartella in `strumenti\tesseract` |
| Lingue di Tesseract | riconoscimento in italiano, francese, tedesco… | nell'installazione scegli *Additional language data*, oppure scarica i file da https://github.com/tesseract-ocr/tessdata_fast (`ita.traineddata`, `eng.traineddata`, `fra.traineddata`, `deu.traineddata`, …) | metti i `.traineddata` nella cartella `tessdata` di Tesseract (o indica `tessdata =` nell'ini) |
| **Ghostscript** | testo e OCR di file EPS/PS | https://ghostscript.com/releases/gsdnld.html → *Ghostscript AGPL Release*, Windows 64 bit | installalo (viene trovato in `C:\Program Files\gs\gs<versione>\bin\gswin64c.exe`) **oppure** copia la cartella `gs<versione>` in `strumenti\gs` |
| **readpst** (libpst) | importazione di archivi Outlook `.pst/.ost` | non ha un sito Windows ufficiale: cerca il pacchetto *libpst/readpst* in **Cygwin** (https://cygwin.com, installer → pacchetto `readpst`) o in **MSYS2** (`pacman -Ss libpst`); copia `readpst.exe` con le DLL che usa (per Cygwin: `cygwin1.dll` e le altre `cyg*.dll` indicate) | `strumenti\readpst\readpst.exe` con le sue DLL; in alternativa apri il PST con Outlook ed esporta/trascina le email in una cartella (`.msg`), poi importa quella cartella |

I vecchi formati Office **`.doc .xls .ppt`** (97-2003) non richiedono nessun programma: il testo viene estratto
direttamente dall'exe (anche se il file ha l'estensione sbagliata). LibreOffice **non serve**; se è già installato
viene usato solo per formati rari come WordPerfect `.wpd`, Publisher `.pub` e Visio `.vsd`.

Dopo aver aggiunto o cambiato un programma **riavvia MailArchiver** e, se vuoi riprocessare gli allegati già
saltati, usa *Esporta / Manutenzione → Indicizzazione → Reindicizza*.

### Percorsi espliciti nell'ini

Se preferisci indicare i percorsi a mano (vince sempre su tutto il resto):

```ini
[strumenti]
tesseract   = C:\Program Files\Tesseract-OCR\tesseract.exe
tessdata    = C:\Program Files\Tesseract-OCR\tessdata
pdftotext   = C:\MailArchiver\strumenti\poppler\Library\bin\pdftotext.exe
pdftoppm    = C:\MailArchiver\strumenti\poppler\Library\bin\pdftoppm.exe
ghostscript = C:\Program Files\gs\gs10.05.1\bin\gswin64c.exe
readpst     = C:\MailArchiver\strumenti\readpst\readpst.exe
```

Le lingue dell'OCR e del riconoscimento si impostano in `[indicizzazione] lingue = it,en,fr,de`
(servono i rispettivi `.traineddata`).

### Microsoft 365 / Outlook.com (OAuth2)

Microsoft non accetta più la password per IMAP: serve l'ID (`client_id`) di un'applicazione registrata presso Microsoft.

- **Stesso ID della versione Docker**: se nella versione Docker usi un `MS_CLIENT_ID` (per esempio quello di
  Thunderbird), copialo in `MailArchiver.ini`:
  ```ini
  [microsoft]
  client_id = <lo stesso valore di MS_CLIENT_ID>
  ```
  e riavvia il programma.
- Nella pagina *Account IMAP* crea l'account con provider *Microsoft 365* e premi **Autorizza Microsoft**: si apre
  la pagina di accesso Microsoft nel browser; dopo l'accesso Microsoft rimanda il browser a
  `http://localhost:8765/api/oauth/ms/callback` (cioè a Mail Archiver) e l'account risulta collegato.
  È lo stesso metodo usato da Thunderbird e dalla versione Docker.
- Se cambi `porta`, l'indirizzo di ritorno cambia di conseguenza; si può forzare con `redirect_uri =` nella sezione
  `[microsoft]` (deve essere un indirizzo ammesso dalla registrazione dell'app: con l'ID di Thunderbird va bene
  `http://localhost:<porta>/…`).
- In alternativa, nella stessa finestra, c'è l'accesso con **codice dispositivo** (microsoft.com/devicelogin): funziona
  solo con un'app registrata con *"Consenti flussi client pubblici"*; con l'ID di Thunderbird probabilmente no.

Per registrare un'app propria: https://entra.microsoft.com → *Registrazioni app → Nuova registrazione*
(account di qualsiasi organizzazione e personali) → *Autenticazione → Aggiungi piattaforma → App per dispositivi mobili
e desktop* con URI di reindirizzamento `http://localhost` → *Autorizzazioni API → Office 365 Exchange Online →
delegata → IMAP.AccessAsUser.All*; copia l'*ID applicazione (client)* in `client_id`.

Per **Gmail**: attiva la verifica in due passaggi e crea una *password per le app*
(https://myaccount.google.com/apppasswords); usala come password dell'account.

---

### Server IMAP di deposito (facoltativo)

Si accende dalla pagina **Importa** ("Attiva il server IMAP di deposito"). Nel client di posta (Thunderbird, Outlook…)
aggiungi un account IMAP con server `127.0.0.1`, porta `1143`, **nessuna crittografia**, e utente/password mostrati
nella pagina (la password si genera al primo avvio; si può fissare nell'ini). Le cartelle appaiono sempre vuote:
copiando o spostando email in INBOX o in cartelle create dal client, vengono archiviate byte per byte nella cartella
`IMAP/<nome>`; il server conferma al client solo dopo il salvataggio, quindi uno "sposta" non perde messaggi.

```ini
[imap_deposito]
porta = 1143
; 0.0.0.0 per accettare altri PC della rete (connessione NON cifrata)
indirizzo = 127.0.0.1
utente = archivio
; vuoto = generata automaticamente
password =
```

## 3. Compilazione

Il codice è C++17. Tutte le librerie sono nel repository (`third_party/`) e vengono collegate in modo statico:

| Libreria | Versione | Licenza | Uso |
|---|---|---|---|
| SQLite (amalgamation) | 3.55.0 | pubblico dominio | database, ricerca FTS5 |
| cpp-httplib | 0.70.0 | MIT | server web |
| nlohmann/json | 3.12.0 | MIT | JSON |
| miniz | 3.1.2 | MIT | deflate/zip |
| libcurl (statica, TLS Schannel di Windows) | 8.24.0 | curl (MIT-like) | connessioni IMAP/HTTPS |

`third_party/curl-win/` contiene libcurl già compilata; si ricompila con `build-env/build-curl.sh`
(che scarica i sorgenti da curl.se se mancano). L'interfaccia web (`ui/`) viene incorporata nell'exe da
`tools/embed.py` durante la compilazione.

### 3a. Su Windows con MSYS2 (consigliato su Windows)

1. Scarica e installa MSYS2 da **https://www.msys2.org/** (installer `msys2-x86_64-<data>.exe`, cartella
   predefinita `C:\msys64`).
2. Dal menu Start apri **"MSYS2 MINGW64"** (non "MSYS2 MSYS" né "UCRT64").
3. Aggiorna e installa compilatore e strumenti:
   ```bash
   pacman -Syu
   ```
   (se la finestra si chiude, riaprila e ripeti `pacman -Syu`), poi:
   ```bash
   pacman -S --needed git make python mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
   ```
4. Scarica il progetto e compila:
   ```bash
   cd /c/
   git clone https://nasraid2.tail8dd8c9.ts.net/gitea/renzo.dambrosi/mailarchiver-win.git
   cd mailarchiver-win
   sh build-env/build-curl.sh --force   # ricompila libcurl con il tuo compilatore (1-2 minuti)
   make CROSS= -j4
   ```
5. Il risultato è `dist/MailArchiver.exe` (cioè `C:\mailarchiver-win\dist\MailArchiver.exe`).

`CROSS=` (vuoto) dice al Makefile di usare `g++`, `gcc` e `windres` di MSYS2 invece del cross-compilatore Linux.

### 3b. Su Linux con Docker (come viene compilato l'exe del repository)

L'immagine `build-env/Dockerfile` (Debian trixie) contiene MinGW-w64 (`g++-mingw-w64-x86-64-posix`), cmake,
ninja, python3 e wine per provare l'exe.

```bash
git clone https://nasraid2.tail8dd8c9.ts.net/gitea/renzo.dambrosi/mailarchiver-win.git
cd mailarchiver-win
docker build -t mawin-build build-env
# solo se manca third_party/curl-win/lib/libcurl.a (o per ricompilarla: aggiungi --force)
docker run --rm -u $(id -u):$(id -g) -v "$PWD":/src -w /src mawin-build sh build-env/build-curl.sh
docker run --rm -u $(id -u):$(id -g) -v "$PWD":/src -w /src mawin-build make -j8
```

Prova sotto wine (facoltativa):

```bash
docker run --rm -it -u $(id -u):$(id -g) -e HOME=/tmp -e WINEPREFIX=/tmp/.wine -v "$PWD":/src -w /src/dist mawin-build \
  wine MailArchiver.exe --no-browser
```

### 3c. Su Debian/Ubuntu senza Docker

```bash
sudo apt install g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix mingw-w64-tools cmake ninja-build make python3 curl xz-utils
sudo update-alternatives --set x86_64-w64-mingw32-g++ /usr/bin/x86_64-w64-mingw32-g++-posix
sudo update-alternatives --set x86_64-w64-mingw32-gcc /usr/bin/x86_64-w64-mingw32-gcc-posix
sh build-env/build-curl.sh      # solo se serve ricompilare libcurl
make -j8
```

Serve la variante **posix** di MinGW (thread `std::thread`/`std::mutex`); la variante *win32* non compila.

### Controllo

```bash
x86_64-w64-mingw32-objdump -p dist/MailArchiver.exe | grep "DLL Name"   # (in MSYS2: objdump -p …)
```

devono comparire solo DLL di sistema (KERNEL32, USER32, SHELL32, WS2_32, CRYPT32, bcrypt, Secur32, IPHLPAPI,
Normaliz, msvcrt).

`make clean` cancella i file intermedi.

---

## 4. Struttura del codice

| File | Contenuto |
|---|---|
| `src/main.cpp` | avvio, istanza unica, registrazione dei lavori, apertura del browser |
| `src/config.*` | lettura di `MailArchiver.ini`, ricerca dei programmi esterni |
| `src/db.*` | SQLite (una connessione per thread, WAL), schema |
| `src/mime.*` | analisi MIME per posizioni (RFC 5322/2045/2047/2231) |
| `src/store.*` | archiviazione byte-esatta: scheletro compresso + allegati deduplicati, verifica SHA-256 |
| `src/cfb.h`, `src/oldoffice.*` | lettore OLE (Compound File); testo da Word/Excel/PowerPoint 97-2003 |
| `src/importer.*`, `src/msg.*` | import EML/EMLX/MBOX/Takeout/ZIP/TAR/TGZ/PST, lettore MSG (CFB/MAPI) |
| `src/extract.*` | indicizzazione degli allegati e OCR (thread dedicati, programmi esterni) |
| `src/imap.*` | client IMAP su libcurl, sincronizzazione, cancellazione dal server, OAuth2 Microsoft |
| `src/imap_server.*` | server IMAP "di deposito" per archiviare email copiandole dal client di posta |
| `src/search.*` | ricerca libera e avanzata (FTS5 parole + trigrammi per "contiene") |
| `src/filters.*` | filtri automatici con coda di azioni |
| `src/archive.*` | cartelle, cestino locale, esportazioni, copia del database, compattazione |
| `src/web.*` | server HTTP e API JSON |
| `ui/` | interfaccia web (HTML/JS/CSS) incorporata nell'exe |

### Differenze rispetto a *mailarchive* (versione Docker)

- database SQLite invece di PostgreSQL; nessun Tika: l'estrazione usa codice interno e i programmi del capitolo 2;
- "Esporta l'intero archivio" crea una copia `.sqlite` del database (si ripristina sostituendo `dati\archivio.sqlite`
  a programma chiuso); le esportazioni di selezioni e filtri sono `.mbox` o `.zip` con file EML;
- il server IMAP di deposito è solo in chiaro (niente STARTTLS/IMAPS) e per questo ascolta di base solo su `127.0.0.1`;
- i corpi RTF compressi dei file `.msg` (messaggi salvati solo in RTF) non vengono decodificati.

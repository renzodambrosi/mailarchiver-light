# Mail Archiver Light

**Italiano** · [English](README.en.md) · [Manuale](Manuale%20MailArchiver.rtf) · [Esempio INI](MailArchiver.esempio.ini)

Il codice originale di Mail Archiver Light è distribuito con licenza [GPL-3.0-only](LICENSE). I componenti di terze parti mantengono le rispettive licenze.

Archivio di posta monoutente in C++17 con SQLite FTS5 integrato e interfaccia web locale.
Deriva da Mail Archiver Win. La versione corrente si legge in [VERSION](VERSION) e nella barra dell’applicazione.

**Language / Lingua** — Select **IT** or **EN** next to the theme icon to override the browser language. **Auto** uses Italian when the browser prefers Italian (including it-IT and it-CH), and English otherwise. Reload after changing the preferred language. The language does not affect archived mail, saved filter values or OCR settings.

Accanto all’icona del tema scegli **IT** o **EN** per forzare la lingua. **Auto** segue la lingua preferita del browser. Se è italiano, anche regionale, usa l’italiano. Altrimenti usa l’inglese. Dopo una modifica ricarica la pagina. La lingua di indicizzazione e OCR resta indipendente.

Per trovare il file di configurazione, apri **Importa**. La voce **File di configurazione in uso** mostra il percorso completo di `MailArchiver.ini`. Un clic seleziona il percorso per copiarlo.
Quando manca il corpo testuale, il visualizzatore mostra direttamente le immagini BMP, PNG, JPEG, GIF, WebP e AVIF supportate dal browser. Funziona anche sui messaggi già archiviati.


## 1.5.0

Anteprima PDF e Office con download originale. Deposito IMAP con STARTTLS opzionale e filtri in blocco, manuali o automatici. Importazione in streaming di tar.bz2, tbz2 e tar.xz. Apache Tika come parser facoltativo e decodifica isolata delle immagini con ImageMagick. Per le anteprime Office serve LibreOffice. Per Tika servono Java e il JAR completo.

## 1.4.3

Sincronizzazione IMAP. Quando lasci il campo data, se manca l’ora, Da assume 00:00:00 e Fino a assume 23:59:59 nel fuso del browser. Gli orari espliciti vengono mantenuti. Gli estremi sono inclusivi al secondo. Un campo data e ora interamente vuoto lascia aperto quel lato dell’intervallo.

## 1.4.2

OCR delle immagini. I TIFF classici con blocchi di dati troncati vengono segnalati in errore e la coda prosegue. Il limite per ciascuna immagine, anche nei documenti Office, è di 30 secondi e comprende il secondo passaggio linguistico. Puoi regolarlo in [indicizzazione] con ocr_timeout_immagine = 30 (1–3600 secondi). Per immagini molto grandi o TIFF multipagina aumenta il limite. Gli originali restano invariati. In Windows le attese per i processi esterni sono limitate anche se un altro processo mantiene aperto il canale di uscita.

## 1.4.1

In Account IMAP, accanto a Gmail, scegli «Associa archivio Takeout esistente». Seleziona una cartella, incluse le sottocartelle, e avvia Anteprima. Vengono contati una sola volta i messaggi importati da file con X-Gmail-Labels, escluso il cestino locale. Controlla account e completezza: le intestazioni non provano a chi appartiene la posta. La data proposta è l’ultima ricezione Google meno 48 ore. Puoi correggerla in ora locale. Conferma entro un’ora per sostituire il punto di ripresa. I messaggi più vecchi saranno esclusi dalla sincronizzazione incrementale. Non vengono creati UID IMAP, scaricate email o eseguite cancellazioni. Per account diversi usa cartelle separate. Se hai una sincronizzazione attiva attendi che finisca.

## 1.4.0

Dopo un arresto ripartono importazioni da percorso e sincronizzazioni interrotte, escluse le operazioni distruttive. Gli mbox diretti ripartono dal blocco salvato. Per cartelle e archivi compressi si rilegge il prefisso verificato senza archiviare due volte. Conserva invariata la sorgente. In Esporta scegli Verifica integrità archivio per controllare EML e allegati SHA-256 e ottenere un CSV. Durante il controllo evita modifiche. Esportando SQLite con credenziali scegli una password portabile di almeno 12 caratteri per Light 1.4 e Server 1.9. La posta resta in chiaro. Usa solo copie fidate e proteggi il file. Su Server inserisci la password nella migrazione, su Light apri la copia offline come archivio e sblocca le credenziali da Esporta. Controlla gli account prima di riattivarli.

## 1.3.0

In Account IMAP scegli Riconcilia Gmail. Cerca in Tutti i messaggi tramite Message-ID e X-GM-MSGID. Collega gli UID solo con SHA-256 identico e copia locale verificata, senza cancellare o spostare la data di sincronizzazione. Nel riepilogo UID + indica i collegamenti verificati rispetto ai candidati. Differenze anche minime tra Takeout e Gmail lasciano il messaggio scollegato. La verifica Takeout controlla sequenza dei volumi numerati, errori di lettura e file ignorati prima di aggiornare la data. Senza un manifesto non può rilevare un ultimo volume assente. Conferma sempre la completezza.

## Installare su Linux con il gestore pacchetti

Dalla [pagina Release](https://github.com/renzodambrosi/mailarchiver-light/releases)
scarica il pacchetto x86_64 adatto e apri il terminale nella cartella del download.
Nella barra dei menu seleziona l’icona circolare del tema. Automatico segue il sistema anche quando cambia, Chiaro e Scuro mantengono la scelta. La preferenza viene salvata in questo browser per questo indirizzo.

Esegui solo il comando per il tuo sistema. I nomi seguenti sono quelli della 1.2.2.

**Debian 12/13 e Ubuntu 22.04/24.04**

```bash
sudo apt update
sudo apt install ./mailarchiver-light_1.2.2-1_amd64.deb
```

**Fedora e Rocky Linux 9/10**

```bash
sudo dnf install ./mailarchiver-light-1.2.2-1.x86_64.rpm
```

Usa APT o DNF per risolvere le dipendenze dai repository abilitati. I pacchetti locali non sono firmati.
Verifica le impronte con SHA256SUMS della release. APT e DNF installano libcurl, certificati, supporto
desktop, Poppler, Ghostscript e Tesseract con italiano, inglese, francese e tedesco.
Per i PST, APT installa pst-utils. Dalla versione 1.0.3 il pacchetto RPM contiene
`/usr/libexec/mailarchiver-light/readpst` (libpst 0.6.76), utilizzabile anche senza EPEL.
Se hai impostato `readpst` in MailArchiver.ini, il tuo percorso ha precedenza. Lascia la voce vuota
per utilizzare la copia inclusa. Il comando non viene aggiunto al PATH di sistema.
La licenza si trova in /usr/share/licenses/mailarchiver-light/COPYING.libpst.
Il sorgente completo e non modificato è disponibile come libpst_0.6.76.orig.tar.gz nella stessa release.
LibreOffice rimane facoltativo.

### Avvio, dati e aggiornamenti

Apri **Applicazioni → Mail Archiver Light** (categoria Rete/Internet). Il collegamento usa il terminale
predefinito del desktop per mostrare il registro e avvia il browser. Lascia aperto il terminale
durante l’uso e premi Ctrl+C per uscire. In alternativa esegui `mailarchiver-light` senza sudo.
Con `mailarchiver-light --no-browser` puoi aprire manualmente http://127.0.0.1:8765.

Il pacchetto usa **~/.local/share/mailarchiver-light/** (oppure $XDG_DATA_HOME/mailarchiver-light/).
Qui trovi MailArchiver.ini, dati/, esportazioni/, importa/ e temp/. Per passare dalla versione portatile
chiudi l’app e fai una copia di sicurezza. Prima di avviare il pacchetto copia INI e tutta la cartella
dati, inclusa credentials.key, nella directory personale indicata. Non unire due database.
La documentazione installata si trova in /usr/share/doc/mailarchiver-light/.

Per aggiornare chiudi l’app e ripeti il comando di installazione con il nuovo file. La rimozione
con `sudo apt remove mailarchiver-light` o `sudo dnf remove mailarchiver-light` lascia intatti i dati personali.

## Riprendere la sincronizzazione Gmail dopo Google Takeout

1. Crea l’account scegliendo **Gmail**. Per la prima importazione lascia disattivata la sincronizzazione automatica.
2. In **Importa**, scegli l’account sotto **Google Takeout** e conferma solo se l’esportazione contiene tutta la posta di quell’account. Per più volumi metti tutti i file in una cartella dedicata e importa la cartella in una sola attività. Per esportazioni parziali lascia **Nessuna associazione**.
3. Se conosci l’inizio dell’esportazione, indica quella data e ora nel fuso del browser. Evita la data del download. Altrimenti il programma stima il punto di ripresa dalla ricezione Google più recente nei messaggi con X-Gmail-Labels e torna indietro di 48 ore. Non usa la data dichiarata dal mittente. Senza una data attendibile, se non ci sono messaggi importati o riconosciuti come duplicati, oppure in caso di errori di importazione rilevati, il punto resta invariato.
4. Al termine verifica il log dell’attività. Avvia la sincronizzazione con la data proposta oppure scegli **Dall’ultima sincronizzazione** per i controlli automatici. Si ricontrolla un’ora in più per sicurezza. Un intervallo automatico esplicito ha la precedenza.

Il collegamento vale per questa importazione. Non dimostra la completezza dell’archivio e non assegna UID IMAP ipotetici. La verifica incrementale può saltare messaggi più vecchi mancanti o aggiunti in seguito con data arretrata. Scegli **Tutto** per ricontrollare l’intera casella, soprattutto prima di attivare la pulizia del server remoto.

## Scaricare e aggiornare la versione portatile

Apri [dist](dist) e scegli la versione desiderata. Ogni cartella contiene le impronte SHA-256, il manuale RTF,
un esempio di configurazione e i programmi compilati per quella versione.

| Sistema | File da copiare | Requisiti della prima release |
|---|---|---|
| Windows 10/11 x64 | `windows-x86_64/MailArchiver.exe` | DLL di sistema. Compilazione statica MinGW-w64 |
| Linux x86_64 | `linux-x86_64/MailArchiver` | glibc ≥ 2.34, libgcc_s, libcurl.so.4. SQLite, libstdc++ e libsodium integrate nella 1.0.0 |
| macOS | compilazione locale sperimentale | nessun binario Mac verificato nella 1.0.0 |

Usa una cartella privata scrivibile. Per aggiornare, esegui prima una copia completa da **Esporta**,
chiudi il programma e sostituisci solo il file eseguibile. Non avviare il programma direttamente dentro
lo storico se vuoi mantenere lo stesso archivio tra versioni. Per tornare a una versione precedente usa anche
il backup corrispondente in una cartella separata.

**Linux** — per esempio dalla radice del repository, con la release 1.2.2:

```bash
(cd dist/v1.2.2 && sha256sum -c SHA256SUMS)
mkdir -p "$HOME/MailArchiver"
install -m 755 dist/v1.2.2/linux-x86_64/MailArchiver "$HOME/MailArchiver/"
cd "$HOME/MailArchiver"
./MailArchiver
```

Per evitare l’apertura del browser usa `./MailArchiver --no-browser`. Apri http://127.0.0.1:8765.
Termina con Ctrl+C. Non è necessario avviare il programma come root.
Al primo avvio viene creato `MailArchiver.ini`. Su Linux e macOS l’importazione predefinita legge da
`importa` accanto al programma. Per aggiungere altri percorsi:

```ini
[importazione]
cartella1 = /home/mario/Posta
cartella2 = /mnt/backup/Takeout
```

Gli strumenti vengono cercati nel percorso configurato in `[strumenti]`, poi in `strumenti/` accanto al
programma, nel PATH e infine in /opt/homebrew/bin e /usr/local/bin. Per esempio `ghostscript = /usr/bin/gs`.
Lascia `tessdata` vuoto per usare i modelli installati dal sistema. Controlla il registro all’avvio.

### Credenziali e backup

Per impostazione predefinita il backup SQLite esclude password e token OAuth. Dopo il ripristino dovrai reinserire le password e autorizzare nuovamente gli account OAuth. Per salvare anche le credenziali cifrate seleziona Includi credenziali degli account prima di ciascuna esportazione. Su Windows sono legate al profilo utente. Su Linux e macOS conserva separatamente dati/credentials.key. Email, allegati e impostazioni degli account restano leggibili. Senza credenziali serve temporaneamente spazio nella cartella dati per una copia del database.

Windows usa DPAPI. Linux e macOS usano libsodium (secretbox) con chiave in `dati/credentials.key`,
creata al primo salvataggio di credenziali, permessi 0600. Il backup SQLite non contiene la chiave:
conservala separatamente in luogo protetto. Se cambi piattaforma, reinserisci le password e riautorizza
gli account OAuth. I messaggi e gli allegati nel database non sono cifrati. Mantieni i servizi su localhost.

## Compilazione e dipendenze su Linux

Per ottenere i sorgenti con un account abilitato al repository:

```bash
git clone https://github.com/renzodambrosi/mailarchiver-light.git
cd mailarchiver-light
```

Le build locali usano libcurl e libsodium di sistema. SQLite, miniz e l’interfaccia sono inclusi.
I pacchetti per OCR, PDF, EPS e PST sono facoltativi. Se la distribuzione è troppo vecchia per il binario,
compila sul sistema di destinazione con un g++ recente.

### Debian 12/13 e Ubuntu 22.04/24.04

```bash
sudo apt update
# Solo per eseguire il binario 1.0.0 (su Ubuntu 24.04 e Debian 13 libcurl4t64)
sudo apt install ca-certificates libgcc-s1 xdg-utils
sudo apt install libcurl4t64 || sudo apt install libcurl4
# Per compilare
sudo apt install git build-essential python3 libcurl4-openssl-dev libsodium-dev libssl-dev liblzma-dev libbz2-dev
# Strumenti facoltativi
sudo apt install poppler-utils ghostscript pst-utils tesseract-ocr \
  tesseract-ocr-ita tesseract-ocr-eng tesseract-ocr-fra tesseract-ocr-deu
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

### Fedora e Rocky Linux 9/10

Su **Rocky** abilita prima CRB ed EPEL per i pacchetti aggiuntivi, se consentiti sul sistema:

```bash
sudo dnf install dnf-plugins-core
sudo dnf config-manager --set-enabled crb
sudo dnf install epel-release
```

Su **Fedora** e **Rocky**, usa quindi:

```bash
sudo dnf install ca-certificates libgcc libcurl xdg-utils
sudo dnf install git make gcc gcc-c++ python3 libcurl-devel libsodium-devel openssl-devel xz-devel bzip2-devel
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

Per PDF e OCR installa i pacchetti disponibili nella tua versione. Se hai già libcurl-minimal, verifica
prima con `ldd build/linux/MailArchiver` se risolve libcurl.so.4. Per PST cerca il pacchetto che fornisce readpst.

```bash
sudo dnf install poppler-utils ghostscript tesseract
sudo dnf install tesseract-langpack-ita tesseract-langpack-eng tesseract-langpack-fra tesseract-langpack-deu
dnf provides '*/readpst'
sudo dnf install libpst   # se è il pacchetto indicato da dnf
tesseract --list-langs
```

Se mancano i [modelli OCR](https://packages.fedoraproject.org/pkgs/tesseract-tessdata/tesseract-langpack-ita/),
scarica i file .traineddata indicati nella sezione Windows in una cartella e imposta `tessdata` al suo percorso.
Per formati rari come WPD, PUB e VSD puoi installare anche LibreOffice dal gestore pacchetti.

### macOS sperimentale

Su un Mac installa gli strumenti Apple con `xcode-select --install`, poi [Homebrew](https://brew.sh/).
Dalla cartella del progetto:

```bash
brew install python libsodium openssl xz
brew install poppler tesseract tesseract-lang ghostscript libpst
make -j4 PLATFORM=macos CXX=clang++ CC=clang
./build/macos/MailArchiver
```

La seconda riga aggiunge i parser facoltativi, incluso [libpst](https://formulae.brew.sh/formula/libpst).
L’eseguibile è per l’architettura del Mac usato. Non è firmato né notarizzato. Il port non è stato testato su macOS.

## Funzioni comuni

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

### Importare da Thunderbird

Chiudi Thunderbird e lavora su una copia della cartella dell’account in `Mail` o `ImapMail`. Indicala in `[importazione]`, riavvia e scegli **Importa l’intera cartella corrente**. Per una sola casella puoi selezionare `Inbox` o `Inbox.msf`. Il programma identifica automaticamente il formato di ogni casella, anche in un’esportazione mista.

- **mbox** — `Inbox` è un file che contiene più messaggi.
- **Maildir** — `Inbox` è una cartella. I messaggi in `Inbox/cur` e `Inbox/new` confluiscono nella stessa casella. La cartella `new` è facoltativa. Il programma ignora `tmp` e i file nascosti. I nomi dei file dei messaggi possono anche essere privi di estensione. Per importare una casella puoi entrare in `Inbox` e scegliere **Importa l’intera cartella corrente**.

L’indice `.msf` da solo non basta. Durante l’importazione ricorsiva ogni casella viene letta una sola volta e `Clienti.sbd/Rossi` diventa `Clienti/Rossi` sotto la destinazione scelta.

Il riepilogo in **Attività** conta gli indici senza posta locale e i messaggi ignorati perché già contrassegnati come eliminati in `X-Mozilla-Status`. La copia di origine resta invariata.

Sono disponibili solo i messaggi scaricati localmente. Prima di copiare un profilo IMAP completa la sincronizzazione offline oppure usa la sincronizzazione IMAP diretta. In Maildir vengono esclusi anche i messaggi con flag T. I flag S e F indicano i messaggi letti e quelli contrassegnati. Vedi la [documentazione di Thunderbird](https://source-docs.thunderbird.net/en/latest/backend/folder_storage.html).

## 1. Windows • primo avvio

1. Copia `dist\v1.2.2\windows-x86_64\MailArchiver.exe` in una cartella, per esempio `C:\MailArchiver\`.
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
Per PDF, OCR, PostScript, formati rari e PST servono i programmi del capitolo 2.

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
direttamente dall'exe (anche se il file ha l'estensione sbagliata). LibreOffice è facoltativo. Se disponibile, riprova automaticamente i documenti compatibili quando il lettore interno fallisce o non trova testo. Gestisce anche WPD, PUB e VSD. Lascia vuota la voce libreoffice per il rilevamento automatico e riavvia il programma.

Le immagini allegate vengono mostrate anche sotto il testo delle email se il browser le supporta. Le immagini già inserite nel corpo tramite CID non sono duplicate. Tesseract indicizza anche le immagini incorporate in DOCX, XLSX, PPTX e OpenDocument. Per DOC, XLS e PPT serve anche LibreOffice. Clicca «Con OCR» per vedere le parti elaborate, 100 per pagina. Puoi selezionare «Solo Office e OpenDocument» e filtrare per tipo MIME. Ogni documento conta una volta anche se contiene più immagini. Valgono la soglia ocr_min_byte e il limite ocr_max_immagini_office nella sezione [indicizzazione]. Per gli allegati già archiviati scegli «Reindicizza solo Office e OpenDocument» in Indicizzazione. Include i documenti che hanno già testo. Sono esclusi quelli in coda, in elaborazione o oltre il limite di dimensione.

Dopo aver aggiunto o cambiato un programma **riavvia MailArchiver** e, se vuoi riprocessare gli allegati già
saltati, usa *Esporta / Manutenzione → Indicizzazione → Riprova le parti senza testo*. Clicca sul conteggio «senza testo» per vedere gli allegati, filtrarli per tipo MIME e aprire le email. Seleziona un tipo e premi «Riprova solo questo tipo MIME» per rielaborare tutte le pagine del filtro senza coinvolgere altri formati. Sono inclusi anche gli allegati saltati o in errore senza testo. Anche «In errore» mostra 100 parti per pagina. Il filtro MIME e il pulsante dedicato agiscono su tutte le pagine degli errori del tipo scelto. Restano esclusi i corpi dei messaggi, le firme digitali, i file vuoti o fuori dai limiti di dimensione e le parti già in coda o in lavorazione.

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

Il programma crea questa sezione al primo avvio. Per i [valori di tenant](https://learn.microsoft.com/en-us/entra/identity-platform/v2-protocols-oidc) scegli una delle seguenti opzioni.

| tenant | Account ammessi |
|---|---|
| `organizations` (predefinito anche se vuoto) | Aziendali o scolastici |
| `consumers` | Microsoft personali, compresi Outlook.com e Hotmail |
| `common` | Entrambi i tipi di account |
| GUID della directory o dominio verificato, per esempio `contoso.onmicrosoft.com` | Una sola organizzazione Microsoft Entra |

```ini
[microsoft]
client_id = 9e5f94bc-e8a4-4e73-b8be-63364c29d753
redirect_uri = https://localhost
tenant = organizations
```

L’ID pubblico appartiene a Thunderbird. La schermata Microsoft può mostrare quel nome e le regole aziendali
possono impedire l’accesso. In **Account IMAP** aggiungi Microsoft 365 e premi **Autorizza Microsoft**.
Con il redirect predefinito il browser può fermarsi su `https://localhost/?code=…`. Anche se la pagina è
irraggiungibile, copia l’intero indirizzo nella finestra di autorizzazione di Mail Archiver e premi **Completa**.
Non inviare a nessuno il codice o l’URL. Un INI esistente non viene riscritto. Per applicare i nuovi valori,
sostituisci la sezione e riavvia. Per un’app Entra propria configura il relativo client_id e un redirect registrato
come `http://localhost:8765/api/oauth/ms/callback` per il ritorno automatico. Il codice dispositivo richiede
che l’app ammetta quel flusso.

Per registrare un'app propria: https://entra.microsoft.com → *Registrazioni app → Nuova registrazione*
(account di qualsiasi organizzazione e personali) → *Autenticazione → Aggiungi piattaforma → App per dispositivi mobili
e desktop* con URI di reindirizzamento `http://localhost:8765/api/oauth/ms/callback` → *Autorizzazioni API → Office 365 Exchange Online →
delegata → IMAP.AccessAsUser.All*; copia l'*ID applicazione (client)* in `client_id`.

Per **Gmail**: attiva la verifica in due passaggi e crea una *password per le app*
(https://myaccount.google.com/apppasswords); usala come password dell'account.

---

### Server IMAP di deposito (facoltativo)

Si accende dalla pagina **Importa** ("Attiva il server IMAP di deposito"). Nel client di posta (Thunderbird, Outlook…)
aggiungi un account IMAP con server `127.0.0.1`, porta `1143`, **STARTTLS se configurato**, e utente/password mostrati
nella pagina (la password si genera al primo avvio; si può fissare nell'ini). Le cartelle appaiono sempre vuote:
copiando o spostando email in INBOX o in cartelle create dal client, vengono archiviate byte per byte nella cartella
`IMAP/<nome>`; il server conferma al client solo dopo il salvataggio, per prudenza prova prima con una copia.

```ini
[imap_deposito]
certificato =
chiave =
porta = 1143
; Imposta entrambi i percorsi per richiedere STARTTLS
indirizzo = 127.0.0.1
utente = archivio
; vuoto = generata automaticamente
password =
```

### Anteprime e importazione

Clicca un PDF o un documento Office per scegliere **Anteprima** o **Scarica originale**. LibreOffice genera una copia PDF temporanea per i documenti Office compatibili. Il download conserva i byte originali anche in caso di errore di conversione. I file TAR compressi con BZip2 o XZ (`.tar.bz2`, `.tbz2`, `.tar.xz`) vengono letti a flusso.

Per le immagini, anche quelle incorporate nei documenti, [ImageMagick](https://imagemagick.org/script/download.php) esegue la decodifica in un processo separato con limiti di risorse prima di Tesseract. Senza ImageMagick l’OCR usa direttamente Tesseract. Su Debian/Ubuntu installa `imagemagick libreoffice`, su Fedora `ImageMagick libreoffice`. Su Rocky ImageMagick può richiedere EPEL. Su Windows metti gli strumenti in `strumenti` con le loro librerie o specifica i percorsi in `[strumenti]`.

Per estrarre testo quando i parser abituali non trovano contenuto, installa Java 17 e [Tika App](https://repo.maven.apache.org/maven2/org/apache/tika/tika-app/3.4.0/) completo (provato con `tika-app-3.4.0.jar`). Salvalo in `strumenti/tika-app.jar` oppure imposta `tika`. La conversione avviene localmente e avvia una JVM per ogni ricorso a Tika. Non occorre Tika Server.

```ini
[strumenti]
tika =
java =
magick =
libreoffice =
```

Per il deposito usa `certificato` e `chiave` con la catena PEM e la chiave privata PEM senza passphrase. Limita la lettura della chiave all’utente del programma. Riavvia e seleziona STARTTLS nel client. Con un solo percorso o dati non validi il servizio non parte. Senza entrambi i percorsi resta in chiaro, da usare solo su localhost.

Con filtri attivi, le nuove email del deposito vengono raggruppate in Attività per l’anteprima e la conferma. In Importa puoi attivare l’esecuzione automatica per i nuovi depositi. Il controllo periodico avvia il blocco dopo almeno 15 secondi senza nuovi arrivi. Anche le eliminazioni configurate saranno automatiche.

## 3. Compilazione Windows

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
   pacman -S --needed git make python mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-openssl mingw-w64-x86_64-bzip2 mingw-w64-x86_64-xz
   ```
4. Scarica il progetto e compila:
   ```bash
   cd /c/
   git clone https://github.com/renzodambrosi/mailarchiver-light.git
   cd mailarchiver-light
   sh build-env/build-curl.sh --force   # ricompila libcurl con il tuo compilatore (1-2 minuti)
   make PLATFORM=windows CROSS= -j4
   ```
5. Il risultato è `build/windows/MailArchiver.exe` (cioè `C:\mailarchiver-light\build\windows\MailArchiver.exe`).

`CROSS=` (vuoto) dice al Makefile di usare `g++`, `gcc` e `windres` di MSYS2 invece del cross-compilatore Linux.

### 3b. Da Debian con MinGW-w64

```bash
sudo apt install make python3 g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 zstd curl
sh build-env/windows-libs.sh
make PLATFORM=windows -j4
x86_64-w64-mingw32-objdump -p build/windows/MailArchiver.exe | grep 'DLL Name'
```

Se sono presenti più varianti del compilatore, seleziona la variante posix di gcc e g++ con
`update-alternatives`. Per il test con Wine avvia `python3 tools/smoke.py build/windows/MailArchiver.exe`.
Su Linux il comando corrispondente è `python3 tools/smoke.py build/linux/MailArchiver`.

### Pubblicare una nuova release

Usa un checkout pulito su Linux x86_64 con gli strumenti di compilazione Linux e Windows.
Servono anche dpkg-deb, Docker, curl e objdump. Su Debian installali con
`sudo apt install dpkg docker.io curl binutils desktop-file-utils` e verifica l’accesso a Docker.
La compilazione del pacchetto RPM avviene in Rocky Linux 9 mediante build-env/rocky.sh.
Il Dockerfile verifica gli hash dei sorgenti e compila libsodium e readpst (libpst statica).
Il container compila l’app con il libcurl di Rocky ed esegue rpmbuild con dipendenze ELF automatiche.
Per ricostruire solo l’RPM dalla radice del progetto:
```bash
mkdir -p build/rpm-out
python3 tools/manuale.py "build/rpm-out/Manuale MailArchiver.rtf"
python3 tools/manuale.py "build/rpm-out/MailArchiver Manual.rtf" --en
bash build-env/rocky.sh build/rpm-out
```
`make` da solo non modifica VERSION. Per una release coordinata:

```bash
make release
python3 tools/bundles.py  # pacchetti per Gitea in build/bundles/vX.Y.Z
git add VERSION dist "Manuale MailArchiver.rtf" "MailArchiver Manual.rtf"
git commit -m "Mail Archiver Light v$(cat VERSION)"
git tag "v$(cat VERSION)"
git push origin main "v$(cat VERSION)"
```

Lo script incrementa la patch (1.0.0 → 1.0.1), ricompila, prova Linux e, se presente Wine, anche Windows.
Genera `dist/vX.Y.Z/` senza sovrascrivere cartelle esistenti, con SHA256SUMS e documentazione.
In caso di errore ripristina VERSION. Le nuove build Linux standard dipendono dalle librerie del sistema
di compilazione, incluse libsodium e libstdc++. La prima release usa gli header Debian 12, libstdc++ e
libsodium statiche e `build-env/compat-arc.c` con `-Wl,--wrap=arc4random` per glibc 2.34.
Per includere in futuro una build Mac, compila sul Mac impostando VERSION alla prossima patch,
copia l’eseguibile in `build/macos/MailArchiver` sul computer Linux ed esegui `python3 tools/release.py --mac`
al posto di `make release`.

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

## Esportazione e limiti dei formati

- "Esporta l'intero archivio" usa SQLite come formato predefinito e crea una copia `.sqlite` del database (si ripristina sostituendo `dati\archivio.sqlite`
  a programma chiuso);
- Scegli EML divisi in cartelle o un mbox per cartella per scaricare uno ZIP con la gerarchia originale. Ogni messaggio compare in tutte le cartelle assegnate. Il mbox unico, anche compresso con gzip, contiene ogni messaggio una volta sola. Questi quattro formati escludono il cestino locale privo di contenuto, gli indici dei testi e i risultati OCR di immagini e PDF. Alla reimportazione servirà ripetere l’indicizzazione. Per il backup completo scegli SQLite.
- Il deposito usa STARTTLS quando configurato. Per IMAPS configura porta_tls.
- i corpi RTF compressi dei file `.msg` (messaggi salvati solo in RTF) non vengono decodificati.

## Ricerca booleana ed espressioni regolari

La guida ⓘ è disponibile sia in **Cerca ovunque** sia in **Testo**. Il primo cerca anche tra intestazioni e allegati indicizzati, il secondo soltanto nel corpo del messaggio.

* `scontrino & pagamento` richiede entrambe le parole nella stessa email. In Cerca ovunque possono essere in campi diversi.
* `scontrino | pagamento` richiede almeno una delle due.
* `(scappato & (cavallo | cane))` richiede scappato e almeno un animale. Prima si valuta `&`, poi `|`. Sono ammessi 32 termini e 16 livelli di parentesi. Le virgolette proteggono le frasi dagli operatori.

Attivando **Regex** sul singolo campo, il modello viene interpretato da [RE2](https://github.com/google/re2) (versione 2022-06-01 incorporata, licenza in third_party/re2/LICENSE). Scrivi ad esempio `scontrino\s+\d+` senza delimitatori per trovare Scontrino 123. Ogni campo viene confrontato separatamente. La ricerca distingue gli accenti e ignora le maiuscole, salvo prefisso `(?-i)`. Il limite è 2048 byte. Lookaround e riferimenti all'indietro non sono supportati. Le scansioni regex possono essere lente, soprattutto senza limiti di data o cartella.

I filtri ricordano le caselle Regex. I filtri precedenti alla 1.1.0 conservano la sintassi originale per evitare modifiche involontarie alle azioni automatiche. Modificando il testo e creando un nuovo filtro si usa la nuova sintassi.

## Importazioni, sincronizzazioni IMAP e azioni dei filtri

Di norma, quando una sincronizzazione IMAP o un’importazione di file o cartelle aggiunge email e almeno un filtro attivo ha azioni, l’attività resta in attesa anche dopo un riavvio. In Attività scegli Applica filtri per usare le regole attive al momento della conferma solo sulle nuove email di quella attività, escludendo i duplicati. Vale il primo filtro corrispondente in ordine di priorità, anche senza azioni. Le ricerche sul contenuto attendono l’indicizzazione. Ogni azione di esportazione produce un file per filtro e attività, disponibile in Esporta / Manutenzione. La stessa attività passa a completata alla fine delle azioni. Concludi senza filtri conserva le email senza eseguire azioni. Il deposito IMAP resta automatico. Applica adesso nella pagina Filtri cerca invece in tutto l’archivio.

Per le email selezionate, tutti i risultati e le azioni dei filtri puoi scegliere un unico .mbox, un .mbox.gz compresso, EML divisi per cartella in uno ZIP o un mbox per cartella in uno ZIP. SQLite è disponibile solo per l’intero archivio.

### Rilevamento IMAP

**Pausa delle attività e importazione TGZ** — In Attività usa Pausa e Riprendi su importazioni e sincronizzazioni IMAP in corso. Attendi lo stato In pausa. Può essere necessario completare il blocco corrente o la conversione esterna. Lascia aperto il programma. La pausa occupa un esecutore. Annulla interrompe il lavoro al primo punto sicuro. I messaggi già archiviati rimangono nel database. TAR, TAR.GZ e TGZ vengono letti in sequenza. Gli mbox vengono importati un messaggio alla volta. EML, EMLX, MSG, Maildir ed etichette Takeout sono letti direttamente. La percentuale segue i byte letti dal file di origine. La memoria dipende dal messaggio più grande. Non viene scritta una copia della casella estratta. PST, OST, ZIP e archivi annidati possono richiedere spazio temporaneo. In caso di errore i messaggi già registrati restano in archivio. Ripeti l’importazione per saltare i duplicati. Durante l’importazione TAR, Attività mostra i MB/s letti (compressi per i TGZ), le email elaborate al secondo inclusi i duplicati e il tempo residuo stimato. La stima esclude l’indicizzazione degli allegati.

**Indirizzi** — Tutti riunisce mittenti e destinatari. Conta una sola volta una stessa email anche quando un indirizzo compare in entrambi i ruoli. Il clic imposta Email esatta. Seleziona un indirizzo per cercare quella casella esatta. I destinatari comprendono A, CC e CCN. Raggruppa per dominio è indipendente per ciascuna scheda. Ogni email conta una volta per dominio anche con più destinatari. Clicca un dominio per cercarlo nel ruolo scelto. I sottodomini restano separati. La freccia mostra gli indirizzi con i conteggi, 50 per pagina. Clicca su un indirizzo per cercarne le email. Una stessa email può comparire nei conteggi di più indirizzi del dominio. Esporta CSV del dominio scarica tutti gli indirizzi del dominio aperto con i conteggi della scheda attiva, anche oltre la prima pagina. Ogni messaggio conta una volta per ruolo e indirizzo, escluso il cestino locale. SQLite costruisce il primo indice in background e riprende al riavvio. I conteggi sono parziali fino al completamento. Le importazioni e le eliminazioni aggiornano i conteggi automaticamente. Clicca Indirizzo o Email per ordinare e clicca di nuovo per invertire. Esporta CSV scarica tutte le pagine della ricerca nella scheda scelta, con conteggi e ordinamento correnti (UTF-8, separatore virgola). Attendi la fine dell’indicizzazione per avere conteggi completi. Un apostrofo protegge gli indirizzi che iniziano con un carattere di formula per fogli di calcolo.

In Account IMAP inserisci l’indirizzo email, lascia vuoto Server e premi Rileva impostazioni IMAP. Il programma cerca prima fra i provider integrati, poi nei file Autoconfig HTTPS del dominio e nel catalogo Thunderbird ISPDB. Se necessario consulta i record DNS SRV e usa i record MX per riconoscere alcuni provider, poi verifica imap.dominio e mail.dominio. Le ricerche esterne ricevono il dominio, senza indirizzo completo o password. Se specifichi un server, controlla direttamente le porte 993 e 143. Verifica la fonte e il nome del server prima di scegliere una proposta. Dopo il salvataggio premi Prova.

**Pulizia IMAP** — Disattivata per impostazione iniziale. Scegli le sincronizzazioni manuali, automatiche o entrambe e una soglia in giorni (90 suggeriti). Dopo una sincronizzazione riuscita, prima dei filtri, controlla i messaggi archiviati nelle cartelle sincronizzate anche fuori intervallo. Usa la data di ricezione sul server, riscarica i candidati e confronta lo SHA-256 con la copia locale integra. La scelta predefinita sposta nel cestino e richiede MOVE e un cestino riconoscibile. L’eliminazione definitiva è irreversibile, avviene senza ulteriori conferme e richiede UIDPLUS. Su Gmail servono anche MOVE e una seconda verifica nel cestino. Se questa verifica fallisce, il messaggio resta nel cestino. La pulizia conserva le copie locali. I filtri possono cancellarle e il provider può svuotare il cestino.

### Connessione e accesso

Preferisci SSL/TLS o STARTTLS con verifica del certificato. STARTTLS interrompe la connessione se il server rifiuta la cifratura. Con Nessuna, email e password normale viaggiano in chiaro. Puoi usare la password normale o per app, OAuth2 Microsoft, SCRAM-SHA-256 con credenziali ASCII oppure un certificato client TLS con SASL EXTERNAL se supportato dal server. Indica il percorso del file .p12 o .pfx sul computer che esegue il programma e la sua password nel campo Password. Conserva il file separatamente dal backup. NTLM e Kerberos/GSSAPI non sono disponibili.

### Controllo periodico

Attiva la sincronizzazione automatica per ciascun account, imposta da 1 a 10080 minuti e scegli Dall’ultima sincronizzazione (predefinito), Tutto, Ultime 24 ore, Ultimi 7 giorni o Ultimi 30 giorni. Il programma deve restare aperto. Il primo controllo parte dopo l’intervallo scelto. Dall’ultima sincronizzazione importa tutto se manca una data precedente, poi usa un’ora di margine e ignora i duplicati. Un controllo in coda o in corso impedisce di avviarne un altro per lo stesso account. Un controllo automatico senza novità né errori non resta nell’elenco.

### Date e fusi orari

L’header Date originale resta nel messaggio. L’archivio memorizza l’istante in UTC e visualizza le email nel fuso del sistema che esegue il programma. Lo stesso fuso vale per la ricerca per data. Un fuso mancante o sconosciuto è interpretato come UTC. La sincronizzazione usa la ricezione IMAP (INTERNALDATE). Gli orari inseriti a mano partono dal fuso del browser. Le finestre mobili durano 24, 168 o 720 ore.

### Anteprima filtri

In Attività premi Applica filtri. Se serve, attendi l’indicizzazione. L’anteprima conta ogni nuova email nel primo filtro attivo corrispondente, comprese le eccezioni senza azioni. Controlla l’elenco, le quantità e le azioni in ordine. Conferma e applica avvia la coda, incluse eventuali eliminazioni. Annulla lascia l’attività in attesa. Se regole o corrispondenze cambiano, riapri l’anteprima.

### Filtri senza conferma

In Account IMAP abilita la sincronizzazione automatica e seleziona Applica automaticamente i filtri in blocco a fine sincronizzazione. La casella è disattivata per impostazione predefinita. Il programma applica le regole attive solo alle nuove email della singola sincronizzazione programmata. Se necessario attende l’indicizzazione. Ogni azione di esportazione produce un file per filtro. Anche le eliminazioni locali e sul server vengono eseguite senza anteprima o conferma. Le attività già in attesa, le sincronizzazioni manuali e le importazioni da file mantengono la conferma.

### Calendari Exchange

Dalla 1.2.26 la sincronizzazione e la ricerca per la cancellazione IMAP saltano le radici calendario Microsoft 365 conosciute e i relativi rami, prima di aprirli. Gli inviti in Posta in arrivo restano email. Per una radice personalizzata aggiungi ad esempio `Agenda aziendale/*` a **Cartelle escluse**. Se una cartella di posta omonima viene ignorata, inserisci `+Calendar` nello stesso campo per disattivare il riconoscimento su quell'account.

## Pubblicazione su Gitea e GitHub

Per i manutentori, il remote `origin` punta a Gitea via HTTPS e `github` al repository pubblico su GitHub. Servono Python 3.10+, `requests` e GitHub CLI autenticato. Per Gitea usa il prompt o la variabile d’ambiente `GITEA_TOKEN`. Non inserire credenziali negli URL.

Dopo aver creato i pacchetti e il tag sul commit corrente di `main`, controlla i file e pubblica con le note salvate fuori dal repository. Il primo comando verifica solo i file locali. Se un invio si interrompe, ripeti il secondo comando mantenendo gli stessi file e le stesse note. Le due piattaforme vengono aggiornate separatamente.

```sh
python3 tools/publish.py
python3 tools/publish.py --publish ../notes.md
python3 tools/publish.py --verify
```

## 1.5.1

Importa direttamente mbox.gz e mbx.gz. Il limite OCR vale per ogni pagina PDF ed EPS. Nel backup SQLite puoi includere attività sospese e conservare lo stato dei filtri anche con password portabile. Le attività vengono congelate senza riavviare azioni distruttive.

## 1.6.0

Deposito IMAPS con TLS diretto, esportazioni EML in TAR.GZ, download EML e allegati a blocchi. Supporto facoltativo per Tika Server locale e conversioni isolate con Docker o Podman.

In [imap_deposito] configura certificato e chiave PEM e porta_tls = 1993 per affiancare IMAPS a STARTTLS. In [strumenti] usa tika_porta = 9998 per Tika Server già in ascolto su 127.0.0.1. Per isolare LibreOffice esegui dalla radice dei sorgenti docker build -f build-env/Dockerfile.office -t mailarchiver-office:1 . e imposta office_container = docker (oppure usa podman per entrambi). Il container non ha rete e vede solo il documento e la destinazione temporanea. In caso di errore non ripiega su LibreOffice locale. Lascia spazio per la copia temporanea dei download.

## 1.6.1 – Attività trasferite e spazio temporaneo

In Attività usa Riavvia per le importazioni, le sincronizzazioni e le verifiche di integrità sospese. Seleziona di nuovo la sorgente in Importa o abilita l’account corrispondente. Rivedi lotto apre le azioni sui messaggi già acquisiti. Chiudi attività conserva i messaggi.

Per un MBOX originale con punto di ripresa portabile, il programma verifica il prefisso prima di ripartire. I parametri trasferiti escludono percorsi assoluti, segreti e comandi di cancellazione.

Ripresa rapida archivi compressi è facoltativa. Riserva spazio locale per tutti i messaggi decompressi. Dopo la preparazione, un riavvio sulla stessa installazione può saltare i blocchi già acquisiti. Se la preparazione si interrompe va ripetuta. Senza questa opzione il programma legge direttamente il flusso.

Verifica servizi prova Tika Server e il contenitore LibreOffice. Per messaggi molto grandi tieni spazio temporaneo per un EML. Oltre 8 MiB di corpo codificato l’anteprima è parziale. Scarica l’originale per leggerlo tutto.

## 1.7.0 – Protezione dati e pianificazione

In Esporta apri Protezione dati e pianificazione. Imposta gli intervalli in ore per backup e verifica SHA-256 di messaggi e allegati. Entrambi sono inizialmente disattivati (0). Al primo avvio della pianificazione il programma accoda una attività alla volta. Lascia il programma in esecuzione. Gli intervalli decorrono dall’ultimo avvio programmato.

Ogni backup SQLite viene riaperto per controllare la struttura e i riferimenti. Questo controllo non sostituisce la verifica periodica SHA-256. I backup automatici escludono le credenziali. Dopo la verifica di una nuova copia vengono rimosse solo le copie automatiche registrate in eccesso (3 da conservare per impostazione iniziale). Conserva una copia separata su un altro supporto.

Sotto la riserva di spazio (256 MiB iniziali) le operazioni controllate possono fermarsi con errore. L’indicizzazione attende che torni spazio disponibile. La riserva è una soglia di controllo, non una prenotazione. Per importare o esportare file grandi considera anche il volume temporaneo.

La soglia iniziale di 100 messaggi vale per ciascuna pulizia IMAP e per i lotti con filtri di eliminazione automatica. Il conteggio preventivo può includere messaggi che verrebbero poi esclusi. Se la soglia è superata controlla le attività prima di procedere manualmente. Le operazioni manuali restano sotto il tuo controllo.

Dopo un arresto durante i filtri controlla il lotto sospeso e le operazioni già effettuate sul server remoto prima di confermare altre azioni. Una importazione con errori CRC o troncamenti può aver già salvato alcuni messaggi. Correggi la sorgente e riprova. Gli avvisi nella pagina principale si aggiornano ogni minuto e mostrano fino a dieci attività. Non vengono inviati messaggi esterni.

## 1.7.1 – Prestazioni della rubrica

L’ordinamento per numero di messaggi crescente usa un indice dedicato, con indirizzo in ordine alfabetico in caso di parità. Dopo l’aggiornamento la creazione dell’indice può richiedere spazio e tempo al primo avvio. Il file BENCHMARK.md nel repository descrive le prove con messaggi sintetici e le condizioni di misura.

## 1.8.0 – Dashboard e ricerca allegati

Apri Dashboard per consultare gli ultimi 12 mesi con messaggi per data della mail, la dimensione degli EML originali, quella del database e i totali per account IMAP. Una mail in più cartelle conta una volta per account. La stima del risparmio considera i riferimenti ripetuti a contenuti condivisi ed esclude la compressione.

Cerca duplicati raggruppa i messaggi attivi con lo stesso Message-ID non vuoto e lo stesso mittente. Confronta apre il gruppo in Archivio. SHA-256 diversi indicano originali diversi. Verifica le mail e seleziona le singole copie prima di eliminarle localmente. La ricerca non cancella nulla. Le copie già unite in fase di importazione non compaiono separatamente.

In ricerca avanzata inserisci pdf o .pdf in Estensione, oppure un tipo MIME esatto come image/jpeg. La ricerca ignora maiuscole e minuscole. Due condizioni sulla stessa mail possono corrispondere ad allegati diversi.

## 1.9.0 – Spazio, conversazioni e ripristino

In Dashboard apri Allegati più grandi. Apri l’email per controllarla oppure scegli Elimina email e conferma la modalità. Viene rimosso l’intero messaggio. Lo spazio dei contenuti condivisi è recuperabile solo dopo l’ultima copia e quello del database può essere riutilizzato internamente.

In Ricerca avanzata imposta limiti inclusivi in KiB (1 KiB = 1024 byte). Ogni criterio sugli allegati verifica se almeno un allegato lo soddisfa. Criteri diversi possono riferirsi ad allegati diversi.

Dal lettore scegli Conversazione. La ricerca segue Message-ID, References e In-Reply-To anche per risposte indirette. Con Salva ricerca sopra l’albero crei una cartella dinamica. Ogni apertura ripete la ricerca. La × elimina solo la ricerca.

Per il ripristino configura l’account di destinazione in Account IMAP e crea prima la cartella sul server remoto. Da Azioni sui selezionati o su tutti i risultati scegli Ripristina su IMAP, indica l’ID account e il nome della cartella e controlla la destinazione. APPEND copia i messaggi con i flag letto e speciale. La data di ricezione sul server può cambiare. Se interrompi, le copie già caricate rimangono. Ripetere può creare duplicati.

La Dashboard può controllare GitHub una volta al giorno mentre resta aperta l’applicazione. L’opzione è disattivata all’inizio. Per installare gli aggiornamenti firmati consulta il README.

GPG · D4FE FC84 A0C6 428B 9466 CBE3 C4AC BDC0 E367 5DF2

Esegui python3 tools/update.py per controllare le release. Pianifica lo stesso comando con --apply tramite cron o Utilità di pianificazione per installare automaticamente. Servono Python 3.12+, GnuPG e accesso a GitHub. Gli aggiornamenti verificano la firma del manifesto con la chiave prevista. Prima esegui un backup. Per gli archivi portabili esegui update.py accanto all’eseguibile a programma chiuso. Il binario precedente viene conservato. Per le installazioni di sistema usa il repository firmato seguente. Verifica l’impronta prima di considerare attendibile la chiave.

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

## 1.9.1 – Ricerca sullo stesso allegato

In ricerca avanzata attiva Condizioni sullo stesso allegato per combinare estensione, tipo MIME, dimensione e nome o testo indicizzato. I criteri sugli allegati formano un gruppo nella posizione del primo criterio di questo tipo. AND, OR e NOT interni al gruppo si applicano a ciascun allegato. Almeno un allegato deve soddisfare il gruppo. Cercando PDF e dimensione minima 10240 KiB, una mail con un piccolo PDF e un JPEG grande viene esclusa. Lascia disattivata l’opzione per mantenere le corrispondenze indipendenti. Filtri e cartelle dinamiche conservano la scelta.

Le operazioni massive non si fermano più a due milioni di ID. Per selezioni molto grandi serve memoria sufficiente a contenere gli identificativi. Per trasferire le cartelle dinamiche in entrambe le direzioni tramite SQLite usa Server 1.14.1 o successivo.

## 1.10.0 – Ripristino e organizzazione della posta

Sul desktop, Conversazioni raggruppa tutta la ricerca prima di suddividerla in pagine, usando Message-ID, References e In-Reply-To. Espandi una riga per selezionare singole email. Le azioni su tutti i risultati riguardano ogni email corrispondente. Su ricerche molto grandi il raggruppamento richiede memoria aggiuntiva.

Salva la ricerca come Gruppo/Nome per creare una sottocartella dinamica. Apri Conteggio e modifica per vedere il conteggio aggiornato, riordinare o rinominare. Per cambiare i criteri apri la cartella, modifica la ricerca e scegli Usa ricerca corrente.

Ripristina su IMAP accetta una destinazione unica o un prefisso seguito da /* per ricreare la struttura visibile in archivio. Usa /* da solo per partire dalla radice. Una mail in più cartelle può essere copiata in ciascuna. In assenza della data di ricezione viene usata la data del messaggio e infine quella del server. Si saltano solo copie di pari dimensione IMAP e identiche byte per byte. I provider che riscrivono i messaggi possono generare duplicati. Riprendi IMAP in Attività continua il piano salvato dopo annullamento o errore. Pulire l’attività elimina il punto di ripresa.

In Panoramica, Scegli automaticamente propone le copie da eliminare in un gruppo di duplicati secondo dimensione, numero di allegati o data. Controlla prima di confermare perché le copie possono differire. Rimuovi allegato modifica definitivamente l’EML locale conservando testo e dati condivisi. Le firme possono perdere validità. Esporta prima gli originali. Sono escluse le parti in elaborazione e quelle che costituiscono l’intero messaggio. Lo spazio è riutilizzabile internamente fino alla compattazione.

In Esporta scegli Ripristina per un backup affidabile mailarchive-*.sqlite nella cartella di esportazione. Digita RESTORE e riavvia Light dopo la verifica. Si sostituisce tutto il database inclusi account e filtri. Lascia spazio per la copia in preparazione e per before-restore-*.sqlite nella cartella dati privata. Proteggi questa copia come il database originale. Il file INI e le chiavi esterne restano separati.

## 1.11.0 – Spazio, IMAP e aggiornamenti

Conversazioni usa un indice temporaneo privato su disco per collegare i messaggi. Solo i gruppi della pagina richiesta vengono restituiti con gli ID dei membri. Ogni pagina richiede spazio temporaneo e una scansione delle intestazioni corrispondenti. Trascina una ricerca salvata sopra un gruppo o una ricerca per annidarla. Trascinala su Salva ricerca per tornare alla radice. I conteggi si aggiornano all’apertura e ogni cinque minuti con la pagina visibile.

Nel ripristino IMAP con /* puoi usare l’albero locale o le cartelle di origine IMAP, anche se nascoste. Le nuove sincronizzazioni ricordano percorsi ed etichette. Per le vecchie email la cartella registrata può non conservare il separatore originale o le etichette. Senza dati IMAP si usa il percorso in archivio. Il confronto facoltativo per Message-ID ignora differenze di fine riga e nelle intestazioni Received, Return-Path, Delivered-To e X-Original-To. Può quindi saltare messaggi distinti solo per questi dati. Scegli il confronto esatto per copie fedeli. Questi confronti non autorizzano cancellazioni remote.

Nella Dashboard scegli Tutti i gruppi per classificare i duplicati per dimensione, numero di allegati o data. Controlla gli ID proposti e deseleziona le eccezioni prima della cancellazione locale. Le copie possono differire. Il lettore permette di rimuovere un allegato. I menu di selezione e risultati mostrano in anteprima tutti gli allegati idonei dei messaggi corrispondenti, anche quelli estranei al termine cercato. Deseleziona i file da conservare. Ogni email viene salvata separatamente. Tieni aperta la pagina. Annullamenti ed errori non annullano le modifiche già applicate. L’EML cambia definitivamente e le firme possono perdere validità. Fai prima un backup. Gli hash delle email originali ora sopravvivono alle migrazioni in entrambe le direzioni per riconoscerle quando vengono reimportate.

La Dashboard offre file e checksum della release GitHub. Richiedi aggiornamento firmato registra solo la versione scelta. Se desideri installarla configura il programma di aggiornamento esterno sul computer. Prima di installare verifica versione più recente, firma e checksum. Se cambia la versione disponibile occorre confermare di nuovo. Fai prima un backup.

Solo copie portatili. Chiudi prima il programma. Usa il percorso dati effettivo, ad esempio python3 update.py --requested ./dati/update.request. Per i pacchetti usa apt o dnf.

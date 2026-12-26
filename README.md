# Mail Archiver Light

**Italiano** · [English](README.en.md) · [Manuale](Manuale%20MailArchiver.rtf) · [Esempio INI](MailArchiver.esempio.ini) · [Novità](CHANGELOG.md)

Archivio di posta monoutente in C++17: un solo eseguibile con SQLite FTS5 integrato e interfaccia web locale su http://127.0.0.1:8765. Funziona su Windows e Linux, con un port sperimentale per macOS. Deriva da Mail Archiver Win. La versione corrente è in [VERSION](VERSION) e nella barra dell’applicazione. Le novità di ogni versione sono in [CHANGELOG.md](CHANGELOG.md).

Per più utenti, accesso remoto e PostgreSQL esiste [Mail Archiver Server](https://github.com/renzodambrosi/mailarchiver-server), che può importare e restituire un archivio Light.

Il codice originale è distribuito con licenza [GPL-3.0-only](LICENSE). I componenti di terze parti mantengono le rispettive licenze ([THIRD-PARTY.txt](THIRD-PARTY.txt)).

## Indice

1. [Funzioni principali](#funzioni-principali)
2. [Installazione](#installazione)
3. [Primo avvio e configurazione](#primo-avvio-e-configurazione)
4. [Programmi esterni facoltativi](#programmi-esterni-facoltativi)
5. [Account di posta e sincronizzazione IMAP](#account-di-posta-e-sincronizzazione-imap)
6. [Importazione](#importazione)
7. [Ricerca e organizzazione](#ricerca-e-organizzazione)
8. [Filtri e attività](#filtri-e-attività)
9. [Dashboard, duplicati e spazio](#dashboard-duplicati-e-spazio)
10. [Esportazione, backup e ripristino](#esportazione-backup-e-ripristino)
11. [Aggiornamenti](#aggiornamenti)
12. [Compilazione](#compilazione)
13. [Release e pubblicazione](#release-e-pubblicazione)
14. [Struttura del codice](#struttura-del-codice)

## Funzioni principali

- Importa **EML, EMLX, MSG, MBOX** (anche mbox.gz, Google Takeout con le etichette come cartelle e cartelle Thunderbird), **ZIP, TAR, TGZ, TAR.BZ2, TAR.XZ**, intere cartelle in modo ricorsivo e **PST/OST** con readpst.
- Sincronizza account **IMAP** (Gmail, Microsoft 365 con OAuth2, qualsiasi server IMAP) e può cancellare dal server le email già archiviate dopo aver verificato che l’archivio le ricostruisce byte per byte.
- Conserva ogni email **identica all’originale** con verifica SHA-256. Gli allegati uguali sono salvati una volta sola.
- Ricerca libera e avanzata con AND, OR, NOT, regex RE2, date, cartelle e dimensioni, anche **dentro gli allegati**: PDF, Word, Excel, PowerPoint (anche 97-2003), OpenDocument, RTF, HTML, testo, SVG, DXF, EPS/PS, email allegate, ZIP e **OCR** di immagini e PDF scansionati.
- Cartelle virtuali, cartelle dinamiche (ricerche salvate), conversazioni, rubrica di mittenti e destinatari, filtri automatici con coda di azioni e cestino locale.
- Server IMAP di deposito: copia le email dal tuo client di posta direttamente nell’archivio.
- Dashboard con statistiche, duplicati, allegati più grandi e rimozione di allegati.
- Esportazione in mbox, EML o ZIP, backup SQLite completo con verifica, backup e controlli programmati, ripristino su IMAP.
- Interfaccia in italiano e inglese, tema chiaro, scuro o automatico.

Il database è un unico file SQLite (`dati/archivio.sqlite`) con indici di ricerca FTS5. Il **manuale per l’utente** è [`Manuale MailArchiver.rtf`](Manuale%20MailArchiver.rtf) e si apre con WordPad, Word o LibreOffice.

## Installazione

### Linux con il repository firmato (consigliato)

Il repository APT e RPM è firmato con la chiave GPG `D4FE FC84 A0C6 428B 9466 CBE3 C4AC BDC0 E367 5DF2`. Scarica la chiave e verifica l’impronta prima di considerarla attendibile:

```bash
base=https://raw.githubusercontent.com/renzodambrosi/mailarchiver-light/main/packages
curl -fsSLo release-key.asc "$base/release-key.asc"
gpg --show-keys --fingerprint release-key.asc
```

**Debian 12/13 e Ubuntu 22.04/24.04**

```bash
sudo install -m 644 release-key.asc /usr/share/keyrings/mailarchiver.asc
echo "deb [signed-by=/usr/share/keyrings/mailarchiver.asc] $base/apt/ ./" | sudo tee /etc/apt/sources.list.d/mailarchiver.list
sudo apt update && sudo apt install mailarchiver-light
```

**Fedora e Rocky Linux 9/10**

```bash
sudo install -m 644 release-key.asc /etc/pki/rpm-gpg/mailarchiver.asc
printf '%s\n' '[mailarchiver]' 'name=Mail Archiver' "baseurl=$base/rpm/" 'enabled=1' 'gpgcheck=1' 'repo_gpgcheck=1' 'gpgkey=file:///etc/pki/rpm-gpg/mailarchiver.asc' | sudo tee /etc/yum.repos.d/mailarchiver.repo
sudo dnf install mailarchiver-light
```

Gli aggiornamenti arrivano poi con `apt upgrade` o `dnf upgrade`.

### Linux con il pacchetto scaricato

In alternativa scarica il pacchetto x86_64 dalla [pagina Release](https://github.com/renzodambrosi/mailarchiver-light/releases), apri il terminale nella cartella del download ed esegui solo il comando per il tuo sistema.

```bash
sudo apt install ./mailarchiver-light_*_amd64.deb
```

```bash
sudo dnf install ./mailarchiver-light-*.x86_64.rpm
```

I pacchetti locali non sono firmati singolarmente: verifica le impronte con `SHA256SUMS` e `SHA256SUMS.asc` della release. APT e DNF installano libcurl, certificati, supporto desktop, Poppler, Ghostscript e Tesseract con italiano, inglese, francese e tedesco.

Per i PST, APT installa `pst-utils`. Il pacchetto RPM contiene `/usr/libexec/mailarchiver-light/readpst` (libpst 0.6.76), utilizzabile anche senza EPEL. Se hai impostato `readpst` in MailArchiver.ini, il tuo percorso ha precedenza. Lascia la voce vuota per usare la copia inclusa, che non viene aggiunta al PATH di sistema. La licenza è in `/usr/share/licenses/mailarchiver-light/COPYING.libpst`; il sorgente completo e non modificato è `libpst_0.6.76.orig.tar.gz` nella stessa release. LibreOffice rimane facoltativo.

### Avvio, dati e rimozione del pacchetto

Apri **Applicazioni → Mail Archiver Light** (categoria Rete/Internet). Il collegamento usa il terminale predefinito del desktop per mostrare il registro e avvia il browser. Lascia aperto il terminale durante l’uso e premi Ctrl+C per uscire. In alternativa esegui `mailarchiver-light` senza sudo; con `mailarchiver-light --no-browser` apri a mano http://127.0.0.1:8765.

Il pacchetto usa **~/.local/share/mailarchiver-light/** (oppure `$XDG_DATA_HOME/mailarchiver-light/`). Qui trovi MailArchiver.ini, `dati/`, `esportazioni/`, `importa/` e `temp/`. Per passare dalla versione portatile chiudi l’app e fai una copia di sicurezza, poi copia INI e tutta la cartella `dati`, inclusa `credentials.key`, nella directory indicata prima di avviare il pacchetto. Non unire due database. La documentazione installata è in `/usr/share/doc/mailarchiver-light/`.

Per aggiornare un pacchetto scaricato chiudi l’app e ripeti il comando di installazione con il nuovo file. La rimozione con `sudo apt remove mailarchiver-light` o `sudo dnf remove mailarchiver-light` lascia intatti i dati personali.

### Versione portatile (Windows, Linux, macOS)

Apri [dist](dist) e scegli la versione. Ogni cartella contiene le impronte SHA-256 firmate, il manuale RTF, gli esempi di configurazione e i programmi compilati per quella versione.

| Sistema | File da copiare | Requisiti |
|---|---|---|
| Windows 10/11 x64 | `windows-x86_64/MailArchiver.exe` | solo DLL di sistema (compilazione statica MinGW-w64) |
| Linux x86_64 | `linux-x86_64/MailArchiver` | glibc ≥ 2.34, libgcc_s, libcurl.so.4, libsodium e libstdc++ del sistema |
| macOS | compilazione locale sperimentale | nessun binario Mac verificato |

Usa una cartella privata e scrivibile. Non avviare il programma direttamente dentro `dist` se vuoi mantenere lo stesso archivio tra versioni. Per tornare a una versione precedente usa anche il backup corrispondente in una cartella separata.

**Linux** — dalla radice del repository, con l’ultima versione:

```bash
v=$(cat VERSION)
(cd dist/v$v && sha256sum -c SHA256SUMS)
mkdir -p "$HOME/MailArchiver"
install -m 755 dist/v$v/linux-x86_64/MailArchiver "$HOME/MailArchiver/"
cd "$HOME/MailArchiver"
./MailArchiver
```

Con `./MailArchiver --no-browser` il browser non si apre: usa http://127.0.0.1:8765. Termina con Ctrl+C. Non serve root.

**Windows**

1. Copia `windows-x86_64\MailArchiver.exe` della versione scelta in una cartella scrivibile, per esempio `C:\MailArchiver\`.
2. Avvialo con un doppio clic. Al primo avvio crea `MailArchiver.ini` e le cartelle `dati`, `esportazioni`, `temp` e `importa`, poi apre il browser su http://127.0.0.1:8765.
3. La finestra della console è il programma: **chiudila per uscire**. Contiene anche il registro, copiato in `dati\mailarchiver.log`.

Windows SmartScreen può avvisare che l’exe non è firmato: verifica provenienza e impronta, poi scegli *Ulteriori informazioni → Esegui comunque*.

## Primo avvio e configurazione

Senza programmi aggiuntivi funzionano già importazione, sincronizzazione IMAP e ricerca nel testo delle email e negli allegati di testo, HTML, RTF, docx/xlsx/pptx, doc/xls/ppt, odt/ods/odp, SVG, DXF, ZIP ed email allegate. Per PDF, OCR, PostScript, formati rari e PST servono i [programmi esterni](#programmi-esterni-facoltativi).

**Lingua e tema** — Accanto all’icona del tema scegli **IT** o **EN** per forzare la lingua. **Auto** usa l’italiano quando il browser preferisce l’italiano, anche regionale (it-IT, it-CH), altrimenti l’inglese. Dopo una modifica della lingua del browser ricarica la pagina. La lingua dell’interfaccia non cambia email archiviate, valori dei filtri e lingue OCR. L’icona circolare del tema alterna Automatico (segue il sistema anche quando cambia), Chiaro e Scuro; la scelta è salvata nel browser per questo indirizzo.

**File di configurazione** — In **Importa**, la voce **File di configurazione in uso** mostra il percorso completo di `MailArchiver.ini`; un clic lo seleziona per copiarlo. Tutte le impostazioni, con valore predefinito e spiegazione, sono in [`MailArchiver.esempio.ini`](MailArchiver.esempio.ini): copialo accanto al programma come `MailArchiver.ini` (ogni voce è commentata, quindi valgono i predefiniti) e togli il `;` solo alle righe da cambiare. Un commento deve stare su una riga sua: `porta = 9000 ; nota` non funziona.

**Cartelle da importare** — Di norma l’importazione legge da `importa` accanto al programma. Per aggiungere altri percorsi:

```ini
[importazione]
cartella1 = /home/mario/Posta
cartella2 = /mnt/backup/Takeout
```

**Credenziali** — Windows usa DPAPI, legata al profilo utente. Linux e macOS usano libsodium (secretbox) con chiave in `dati/credentials.key`, creata con permessi 0600 al primo salvataggio di credenziali. Conserva la chiave separatamente in luogo protetto. Se cambi piattaforma reinserisci le password e riautorizza gli account OAuth. Messaggi e allegati nel database non sono cifrati: mantieni i servizi su localhost.

## Programmi esterni facoltativi

Il programma li cerca in quest’ordine:

1. il percorso indicato in `MailArchiver.ini`, sezione `[strumenti]`;
2. la cartella **`strumenti`** accanto al programma, in qualsiasi sottocartella fino a 5 livelli;
3. il PATH, `/opt/homebrew/bin` e `/usr/local/bin` su Linux e macOS, i percorsi standard `C:\Program Files\…` per Tesseract e Ghostscript su Windows.

All’avvio il registro elenca cosa ha trovato (`tesseract: …` oppure `(non trovato)`). Su Linux e macOS installa i programmi con il gestore pacchetti (vedi [Compilazione](#compilazione)). Su Windows la soluzione più semplice e portabile è mettere tutto dentro `strumenti`:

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
| **Poppler** (pdftotext, pdftoppm) | testo dei PDF e pagine dei PDF scansionati da passare all’OCR | [poppler-windows](https://github.com/oschwartz10612/poppler-windows/releases), `Release-<versione>.zip` | estrai lo zip in `strumenti\poppler` (gli exe sono in `Library\bin`) |
| **Tesseract OCR** | OCR di immagini e PDF scansionati | [UB Mannheim](https://github.com/UB-Mannheim/tesseract/wiki), `tesseract-ocr-w64-setup-<versione>.exe` | installalo normalmente (`C:\Program Files\Tesseract-OCR`) **oppure** copia quella cartella in `strumenti\tesseract` |
| Lingue di Tesseract | riconoscimento in italiano, francese, tedesco… | *Additional language data* nell’installazione, oppure `ita`, `eng`, `fra`, `deu.traineddata` da [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast) | i `.traineddata` nella cartella `tessdata` di Tesseract (o `tessdata =` nell’ini) |
| **Ghostscript** | testo e OCR di file EPS/PS | [Ghostscript AGPL Release](https://ghostscript.com/releases/gsdnld.html), Windows 64 bit | installalo (`C:\Program Files\gs\gs<versione>\bin\gswin64c.exe`) **oppure** copia `gs<versione>` in `strumenti\gs` |
| **readpst** (libpst) | archivi Outlook `.pst/.ost` | pacchetto *libpst/readpst* di [Cygwin](https://cygwin.com) o di MSYS2 (`pacman -Ss libpst`) | `strumenti\readpst\readpst.exe` con le sue DLL (per Cygwin `cygwin1.dll` e le `cyg*.dll` richieste); in alternativa trascina le email da Outlook in una cartella come `.msg` e importala |

I vecchi formati Office **`.doc .xls .ppt`** (97-2003) sono letti direttamente dal programma, anche con l’estensione sbagliata. LibreOffice è facoltativo: se disponibile riprova automaticamente i documenti compatibili quando il lettore interno fallisce o non trova testo, e gestisce anche WPD, PUB e VSD. Lascia vuota la voce `libreoffice` per il rilevamento automatico.

### Percorsi espliciti nell’ini

I percorsi indicati a mano vincono su tutto il resto:

```ini
[strumenti]
tesseract   = C:\Program Files\Tesseract-OCR\tesseract.exe
tessdata    = C:\Program Files\Tesseract-OCR\tessdata
pdftotext   = C:\MailArchiver\strumenti\poppler\Library\bin\pdftotext.exe
pdftoppm    = C:\MailArchiver\strumenti\poppler\Library\bin\pdftoppm.exe
ghostscript = C:\Program Files\gs\gs10.05.1\bin\gswin64c.exe
readpst     = C:\MailArchiver\strumenti\readpst\readpst.exe
```

Su Linux, per esempio, `ghostscript = /usr/bin/gs`. Lascia `tessdata` vuoto per usare i modelli installati dal sistema. Le lingue dell’OCR si impostano in `[indicizzazione]` con `lingue = it,en,fr,de` (servono i rispettivi `.traineddata`).

### Anteprime, Tika, ImageMagick e conversioni isolate

Clicca un PDF o un documento Office per scegliere **Anteprima** o **Scarica originale**. LibreOffice genera una copia PDF temporanea per i documenti Office compatibili; il download conserva i byte originali anche se la conversione fallisce. Oltre 8 MiB di corpo codificato l’anteprima dell’email è parziale: scarica l’originale per leggerla tutta. Per i messaggi molto grandi serve spazio temporaneo per un EML.

Per le immagini, anche quelle incorporate nei documenti, [ImageMagick](https://imagemagick.org/script/download.php) esegue la decodifica in un processo separato con limiti di risorse prima di Tesseract. Senza ImageMagick l’OCR usa direttamente Tesseract. Su Debian/Ubuntu installa `imagemagick libreoffice`, su Fedora `ImageMagick libreoffice`; su Rocky ImageMagick può richiedere EPEL.

Quando i parser abituali non trovano testo, il programma può ricorrere ad Apache Tika: installa Java 17 e [Tika App](https://repo.maven.apache.org/maven2/org/apache/tika/tika-app/3.4.0/) completo (provato con `tika-app-3.4.0.jar`), salvalo in `strumenti/tika-app.jar` oppure imposta `tika`. Ogni ricorso avvia una JVM locale. In alternativa, con `tika_porta = 9998` usa un Tika Server già in ascolto su 127.0.0.1.

```ini
[strumenti]
tika =
java =
magick =
libreoffice =
```

Per isolare LibreOffice in un container senza rete, dalla radice dei sorgenti esegui `docker build -f build-env/Dockerfile.office -t mailarchiver-office:1 .` e imposta `office_container = docker` (oppure usa podman per entrambi). Il container vede solo il documento e la destinazione temporanea; in caso di errore non ripiega su LibreOffice locale. **Esporta / Manutenzione → Verifica servizi** prova Tika Server e il container.

### OCR e nuova indicizzazione

Le immagini allegate compaiono sotto il testo dell’email se il browser le supporta; quelle già inserite nel corpo tramite CID non sono duplicate. Quando manca il corpo testuale il visualizzatore mostra direttamente le immagini BMP, PNG, JPEG, GIF, WebP e AVIF. Tesseract indicizza anche le immagini incorporate in DOCX, XLSX, PPTX e OpenDocument; per DOC, XLS e PPT serve anche LibreOffice. Valgono `ocr_min_byte` e `ocr_max_immagini_office` in `[indicizzazione]`.

Ogni immagine ha un limite di 30 secondi, compreso il secondo passaggio linguistico (`ocr_timeout_immagine`, 1–3600 secondi); per PDF ed EPS il limite vale per pagina. Aumentalo per immagini molto grandi o TIFF multipagina. I TIFF con blocchi di dati troncati vengono segnalati in errore e la coda prosegue.

Dopo aver aggiunto o cambiato un programma **riavvia Mail Archiver**. In **Esporta / Manutenzione → Indicizzazione**:

- **Riprova le parti senza testo** rielabora gli allegati saltati o in errore. Clicca sul conteggio «senza testo» per vederli, filtrarli per tipo MIME e aprire le email; «Riprova solo questo tipo MIME» rielabora tutte le pagine del filtro senza toccare altri formati. Anche «In errore» mostra 100 parti per pagina. Restano esclusi corpi dei messaggi, firme digitali, file vuoti o fuori dai limiti e parti già in coda.
- **Con OCR** elenca le parti elaborate, 100 per pagina, con filtro «Solo Office e OpenDocument» e per tipo MIME. Ogni documento conta una volta anche con più immagini.
- **Reindicizza solo Office e OpenDocument** rielabora gli allegati già archiviati, anche quelli che hanno già testo, esclusi quelli in coda, in elaborazione o oltre il limite di dimensione.

## Account di posta e sincronizzazione IMAP

### Rilevamento delle impostazioni

In **Account IMAP** inserisci l’indirizzo email, lascia vuoto Server e premi **Rileva impostazioni IMAP**. Il programma cerca prima fra i provider integrati, poi nei file Autoconfig HTTPS del dominio e nel catalogo Thunderbird ISPDB. Se necessario consulta i record DNS SRV, usa i record MX per riconoscere alcuni provider e verifica `imap.dominio` e `mail.dominio`. Le ricerche esterne ricevono solo il dominio, mai l’indirizzo completo o la password. Se specifichi un server controlla direttamente le porte 993 e 143. Verifica fonte e nome del server prima di scegliere una proposta, salva e premi **Prova**.

### Connessione e accesso

Preferisci SSL/TLS o STARTTLS con verifica del certificato. STARTTLS interrompe la connessione se il server rifiuta la cifratura. Con Nessuna, email e password normale viaggiano in chiaro. Puoi usare password normale o per app, OAuth2 Microsoft, SCRAM-SHA-256 con credenziali ASCII oppure un certificato client TLS con SASL EXTERNAL, se supportato dal server: indica il percorso del file .p12 o .pfx sul computer che esegue il programma e la sua password nel campo Password, e conserva il file separatamente dal backup. NTLM e Kerberos/GSSAPI non sono disponibili.

### Microsoft 365 e Outlook.com (OAuth2)

Il programma crea questa sezione al primo avvio. Scegli uno dei [valori di tenant](https://learn.microsoft.com/en-us/entra/identity-platform/v2-protocols-oidc):

| tenant | Account ammessi |
|---|---|
| `organizations` (predefinito anche se vuoto) | aziendali o scolastici |
| `consumers` | Microsoft personali, compresi Outlook.com e Hotmail |
| `common` | entrambi i tipi |
| GUID della directory o dominio verificato, per esempio `contoso.onmicrosoft.com` | una sola organizzazione Microsoft Entra |

```ini
[microsoft]
client_id = 9e5f94bc-e8a4-4e73-b8be-63364c29d753
redirect_uri = https://localhost
tenant = organizations
```

L’ID pubblico appartiene a Thunderbird: la schermata Microsoft può mostrare quel nome e le regole aziendali possono impedire l’accesso. In **Account IMAP** aggiungi Microsoft 365 e premi **Autorizza Microsoft**. Con il redirect predefinito il browser può fermarsi su `https://localhost/?code=…`: anche se la pagina è irraggiungibile, copia l’intero indirizzo nella finestra di autorizzazione di Mail Archiver e premi **Completa**. Non inviare a nessuno il codice o l’URL. Un INI esistente non viene riscritto: per applicare nuovi valori sostituisci la sezione e riavvia.

Per un’app Entra propria, con ritorno automatico:

1. In [Microsoft Entra](https://entra.microsoft.com) scegli **Registrazioni app → Nuova registrazione** con account di qualsiasi organizzazione e personali.
2. In **Autenticazione → Aggiungi piattaforma → App per dispositivi mobili e desktop** registra `http://localhost:8765/api/oauth/ms/callback`.
3. In **Autorizzazioni API → Office 365 Exchange Online** aggiungi la delega `IMAP.AccessAsUser.All` e copia l’*ID applicazione (client)* in `client_id`.

Il codice dispositivo richiede che l’app ammetta quel flusso.

**Calendari Exchange** — La sincronizzazione e la ricerca per la cancellazione IMAP saltano le radici calendario Microsoft 365 conosciute, anche localizzate, prima di aprirle. Gli inviti in Posta in arrivo restano email. Per una radice personalizzata aggiungi per esempio `Agenda aziendale/*` a **Cartelle escluse**. Se una cartella di posta omonima viene ignorata, inserisci `+Calendar` nello stesso campo per disattivare il riconoscimento su quell’account. I messaggi sostitutivi di Exchange «Retrieval using the IMAP4 protocol failed» non vengono archiviati.

### Gmail

Attiva la verifica in due passaggi e crea una [password per le app](https://myaccount.google.com/apppasswords) da usare come password dell’account.

**Riprendere la sincronizzazione dopo Google Takeout**

1. Crea l’account scegliendo **Gmail** e lascia disattivata la sincronizzazione automatica per la prima importazione.
2. In **Importa** scegli l’account sotto **Google Takeout** e conferma solo se l’esportazione contiene tutta la posta di quell’account. Per più volumi metti tutti i file in una cartella dedicata e importala in una sola attività. Per esportazioni parziali lascia **Nessuna associazione**.
3. Se conosci l’inizio dell’esportazione indica data e ora nel fuso del browser, non la data del download. Altrimenti il programma stima il punto di ripresa dalla ricezione Google più recente nei messaggi con X-Gmail-Labels e torna indietro di 48 ore, ignorando la data dichiarata dal mittente. Senza una data attendibile, senza messaggi importati o riconosciuti come duplicati, oppure con errori di importazione, il punto resta invariato.
4. Al termine controlla il log dell’attività, poi sincronizza dalla data proposta oppure scegli **Dall’ultima sincronizzazione** per i controlli automatici. Si ricontrolla un’ora in più per sicurezza; un intervallo automatico esplicito ha la precedenza.

La verifica Takeout controlla sequenza dei volumi numerati, errori di lettura e file ignorati prima di aggiornare la data, ma senza un manifesto non può rilevare un ultimo volume assente: conferma sempre la completezza. Il collegamento non assegna UID IMAP ipotetici e la verifica incrementale può saltare messaggi più vecchi mancanti o aggiunti in seguito con data arretrata. Scegli **Tutto** per ricontrollare l’intera casella, soprattutto prima di attivare la pulizia del server.

**Takeout già importato** — In Account IMAP, accanto a Gmail, scegli **Associa archivio Takeout esistente**, seleziona una cartella (incluse le sottocartelle) e avvia Anteprima. I messaggi importati da file con X-Gmail-Labels sono contati una volta sola, escluso il cestino locale. Le intestazioni non provano a chi appartiene la posta: controlla account e completezza. La data proposta è l’ultima ricezione Google meno 48 ore, modificabile in ora locale; conferma entro un’ora per sostituire il punto di ripresa. Non vengono creati UID IMAP, scaricate email o eseguite cancellazioni. Usa cartelle separate per account diversi e attendi la fine di una sincronizzazione attiva.

**Riconcilia Gmail** — Cerca in Tutti i messaggi tramite Message-ID e X-GM-MSGID e collega gli UID solo con SHA-256 identico e copia locale verificata, senza cancellare o spostare la data di sincronizzazione. Nel riepilogo, UID + indica i collegamenti verificati rispetto ai candidati. Differenze anche minime tra Takeout e Gmail lasciano il messaggio scollegato.

### Controllo periodico

Attiva la sincronizzazione automatica per ciascun account, imposta da 1 a 10080 minuti e scegli Dall’ultima sincronizzazione (predefinito), Tutto, Ultime 24 ore, Ultimi 7 giorni o Ultimi 30 giorni. Il programma deve restare aperto. Il primo controllo parte dopo l’intervallo scelto. Dall’ultima sincronizzazione importa tutto se manca una data precedente, poi usa un’ora di margine e ignora i duplicati. Un controllo in coda o in corso impedisce di avviarne un altro per lo stesso account. Un controllo automatico senza novità né errori non resta nell’elenco delle attività; per gli altri vedi [Pulizia automatica dell’elenco](#pulizia-dellelenco-delle-attività).

### Date e fusi orari

L’header Date originale resta nel messaggio. L’archivio memorizza l’istante in UTC e visualizza le email nel fuso del sistema che esegue il programma; lo stesso fuso vale per la ricerca per data. Un fuso mancante o sconosciuto è interpretato come UTC. La sincronizzazione usa la ricezione IMAP (INTERNALDATE). Gli orari inseriti a mano partono dal fuso del browser: se manca l’ora, Da assume 00:00:00 e Fino a 23:59:59, gli estremi sono inclusivi al secondo e un campo vuoto lascia aperto quel lato. Le finestre mobili durano 24, 168 o 720 ore.

### Pulizia del server IMAP

Disattivata per impostazione iniziale. Scegli le sincronizzazioni manuali, automatiche o entrambe e una soglia in giorni (90 suggeriti). Dopo una sincronizzazione riuscita, prima dei filtri, il programma controlla i messaggi archiviati nelle cartelle sincronizzate anche fuori intervallo, usa la data di ricezione sul server, riscarica i candidati e confronta lo SHA-256 con la copia locale integra.

La scelta predefinita sposta nel cestino e richiede MOVE e un cestino riconoscibile. L’eliminazione definitiva è irreversibile, avviene senza ulteriori conferme e richiede UIDPLUS. Su Gmail servono anche MOVE e una seconda verifica nel cestino; se fallisce il messaggio resta nel cestino. La pulizia conserva le copie locali, ma i filtri possono cancellarle e il provider può svuotare il cestino. Per sicurezza la pulizia si ferma se le email da togliere superano **Massimo email da cancellare per volta** (100 iniziali), in Account IMAP sotto l’elenco degli account. Il registro dell’attività indica quante sono: per procedere alza il valore e poi riportalo basso. Il limite vale per tutti gli account e per i filtri automatici che cancellano. Il conteggio preventivo può includere messaggi poi esclusi.

Se il server rifiuta un comando o chiude la connessione durante una sincronizzazione o una pulizia, l’attività aspetta e riprende da sola dal punto in cui era: dopo 5 secondi, poi 1, 5, 15 e 30 minuti, infine ogni ora per circa un giorno. Si può annullare anche durante l’attesa. Per prevenire le interruzioni la connessione viene rinnovata ogni 30 minuti: cambia il valore con `riconnessione_minuti` in `MailArchiver.ini` (0 per non rinnovarla), sezione `[imap]`, e riavvia.

Se la copia in archivio arriva da Google Takeout e differisce da quella sul server solo per fine riga, intestazioni X-GM-THRID e X-Gmail-Labels e marcatura mbox, oppure perché Takeout ha sostituito con � i caratteri non UTF-8 (per esempio le lettere accentate di vecchie email), prima della cancellazione viene sostituita con l’originale esatto del server; testi estratti, OCR e cartelle restano. Con qualsiasi altra differenza l’email resta sul server.

La cancellazione manuale dal server segue le stesse regole: il Message-ID serve solo a trovare le email, che vengono cancellate se il contenuto coincide con la copia in archivio. Fanno eccezione quelle nel cestino locale, il cui contenuto è già stato eliminato dall’archivio.

## Importazione

Metti file e cartelle in `importa` (o in un percorso di `[importazione]`), apri **Importa**, scegli la cartella e avvia l’importazione. Gli archivi TAR, TAR.GZ, TGZ, TAR.BZ2, TBZ2 e TAR.XZ e gli mbox, anche `mbox.gz` e `mbx.gz`, vengono letti in sequenza un messaggio alla volta, senza scrivere una copia estratta; EML, EMLX, MSG, Maildir ed etichette Takeout sono letti direttamente. La memoria dipende dal messaggio più grande. PST, OST, ZIP e archivi annidati possono richiedere spazio temporaneo. In caso di errore i messaggi già registrati restano: ripeti l’importazione per saltare i duplicati. I corpi RTF compressi dei file `.msg` salvati solo in RTF non vengono decodificati.

**Pausa, ripresa e riavvio** — In **Attività** usa Pausa e Riprendi su importazioni e sincronizzazioni in corso; attendi lo stato In pausa, che può richiedere la fine del blocco corrente o della conversione esterna. La pausa occupa un esecutore. Annulla interrompe al primo punto sicuro. Durante l’importazione TAR, Attività mostra i MB/s letti (compressi per i TGZ), le email al secondo inclusi i duplicati e il tempo residuo stimato, esclusa l’indicizzazione. Dopo un arresto ripartono importazioni da percorso e sincronizzazioni interrotte, escluse le operazioni distruttive: gli mbox diretti ripartono dal blocco salvato, per cartelle e archivi compressi si rilegge il prefisso verificato senza archiviare due volte. Conserva invariata la sorgente.

**Ripresa rapida degli archivi compressi** — Facoltativa: riserva spazio locale per tutti i messaggi decompressi. Dopo la preparazione un riavvio sulla stessa installazione può saltare i blocchi già acquisiti; se la preparazione si interrompe va ripetuta.

**Attività trasferite** — Le attività sospese provenienti da un backup o da Server compaiono in Attività: **Riavvia** riprende importazioni, sincronizzazioni e verifiche dopo aver selezionato di nuovo la sorgente o abilitato l’account; **Rivedi lotto** apre le azioni sui messaggi già acquisiti; **Chiudi attività** conserva i messaggi. Per un MBOX con punto di ripresa portabile il prefisso viene verificato prima di ripartire. I parametri trasferiti escludono percorsi assoluti, segreti e comandi di cancellazione.

### Importare da Thunderbird

Chiudi Thunderbird e lavora su una copia della cartella dell’account in `Mail` o `ImapMail`. Indicala in `[importazione]`, riavvia e scegli **Importa l’intera cartella corrente**. Per una sola casella seleziona `Inbox` o `Inbox.msf`. Il formato di ogni casella è riconosciuto automaticamente, anche in un’esportazione mista.

- **mbox** — `Inbox` è un file che contiene più messaggi.
- **Maildir** — `Inbox` è una cartella. I messaggi in `Inbox/cur` e `Inbox/new` confluiscono nella stessa casella; `new` è facoltativa. Il programma ignora `tmp` e i file nascosti. I file dei messaggi possono essere privi di estensione. Per una casella puoi entrare in `Inbox` e scegliere **Importa l’intera cartella corrente**.

L’indice `.msf` da solo non basta. Nell’importazione ricorsiva ogni casella viene letta una volta e `Clienti.sbd/Rossi` diventa `Clienti/Rossi` sotto la destinazione. Il riepilogo in **Attività** conta gli indici senza posta locale e i messaggi già eliminati secondo `X-Mozilla-Status`. In Maildir sono esclusi i messaggi con flag T; S e F indicano letti e contrassegnati. Sono disponibili solo i messaggi scaricati localmente: per un profilo IMAP completa prima la sincronizzazione offline oppure usa la sincronizzazione IMAP diretta. Vedi la [documentazione di Thunderbird](https://source-docs.thunderbird.net/en/latest/backend/folder_storage.html).

### Server IMAP di deposito

Si accende dalla pagina **Importa** («Attiva il server IMAP di deposito»). Nel client di posta (Thunderbird, Outlook…) aggiungi un account IMAP con server `127.0.0.1`, porta `1143`, **STARTTLS se configurato**, e utente e password mostrati nella pagina (la password è generata al primo avvio oppure fissata nell’ini). Le cartelle appaiono sempre vuote: copiando o spostando email in INBOX o in cartelle create dal client, vengono archiviate byte per byte in `IMAP/<nome>`. Il server conferma al client solo dopo il salvataggio; per prudenza prova prima con una copia.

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

Per STARTTLS imposta `certificato` e `chiave` con la catena PEM e la chiave privata PEM senza passphrase, leggibile solo dall’utente del programma, riavvia e seleziona STARTTLS nel client. Con `porta_tls = 1993` il deposito offre anche IMAPS con TLS diretto. Con un solo percorso o dati non validi il servizio non parte; senza entrambi resta in chiaro, da usare solo su localhost.

Con filtri attivi le nuove email del deposito vengono raggruppate in Attività per anteprima e conferma. In Importa puoi attivare l’esecuzione automatica: il controllo periodico avvia il blocco dopo almeno 15 secondi senza nuovi arrivi, eliminazioni configurate comprese.

## Ricerca e organizzazione

### Ricerca booleana ed espressioni regolari

La guida ⓘ è disponibile in **Cerca ovunque** e in **Testo**. Il primo cerca anche tra intestazioni e allegati indicizzati, il secondo solo nel corpo del messaggio.

- `scontrino & pagamento` richiede entrambe le parole nella stessa email; in Cerca ovunque possono essere in campi diversi.
- `scontrino | pagamento` richiede almeno una delle due.
- `(scappato & (cavallo | cane))` richiede scappato e almeno un animale. Prima si valuta `&`, poi `|`. Sono ammessi 32 termini e 16 livelli di parentesi. Le virgolette proteggono le frasi dagli operatori.

Attivando **Regex** sul singolo campo il modello è interpretato da [RE2](https://github.com/google/re2) (versione 2022-06-01 incorporata, licenza in `third_party/re2/LICENSE`). Scrivi per esempio `scontrino\s+\d+` senza delimitatori per trovare Scontrino 123. Ogni campo è confrontato separatamente. La ricerca distingue gli accenti e ignora le maiuscole, salvo prefisso `(?-i)`. Il limite è 2048 byte. Lookaround e riferimenti all’indietro non sono supportati. Le scansioni regex possono essere lente, soprattutto senza limiti di data o cartella. I filtri ricordano le caselle Regex; quelli creati prima della 1.1.0 conservano la sintassi originale finché non ne crei uno nuovo.

### Ricerca avanzata e allegati

- **Estensione** accetta `pdf` o `.pdf`, **Tipo MIME** un tipo esatto come `image/jpeg`; maiuscole e minuscole sono indifferenti.
- I limiti di dimensione di email e allegati sono inclusivi, in KiB (1 KiB = 1024 byte).
- Di norma ogni criterio sugli allegati è verificato da almeno un allegato, quindi criteri diversi possono riferirsi ad allegati diversi. Con **Condizioni sullo stesso allegato** estensione, tipo MIME, dimensione e nome o testo indicizzato formano un gruppo nella posizione del primo criterio di questo tipo, e AND, OR e NOT si applicano a ciascun allegato. Cercando PDF e dimensione minima 10240 KiB, una mail con un piccolo PDF e un JPEG grande viene esclusa. Filtri e cartelle dinamiche conservano la scelta.

### Conversazioni e cartelle dinamiche

Dal lettore scegli **Conversazione**: la ricerca segue Message-ID, References e In-Reply-To anche per risposte indirette. Sul desktop, **Conversazioni** raggruppa tutta la ricerca prima di dividerla in pagine, usando un indice temporaneo privato su disco; solo i gruppi della pagina richiesta vengono restituiti con gli ID dei membri. Ogni pagina richiede spazio temporaneo e una scansione delle intestazioni corrispondenti. Espandi una riga per selezionare singole email. Le azioni su tutti i risultati riguardano ogni email corrispondente.

Con **Salva ricerca** sopra l’albero crei una cartella dinamica, che ripete la ricerca a ogni apertura; la × elimina solo la ricerca. Salva come `Gruppo/Nome` per creare una sottocartella, oppure trascina una ricerca salvata sopra un gruppo o un’altra ricerca per annidarla e su Salva ricerca per riportarla alla radice. **Conteggio e modifica** mostra il conteggio aggiornato e permette di riordinare o rinominare; i conteggi si aggiornano all’apertura e ogni cinque minuti con la pagina visibile. Per cambiare i criteri apri la cartella, modifica la ricerca e scegli **Usa ricerca corrente**. Le cartelle dinamiche si trasferiscono in entrambe le direzioni con Server 1.14.1 o successivo.

### Indirizzi

**Tutti** riunisce mittenti e destinatari e conta una sola volta un’email anche quando un indirizzo compare in entrambi i ruoli; i destinatari comprendono A, CC e CCN. Clicca un indirizzo per cercare quella casella esatta. **Raggruppa per dominio** è indipendente per ciascuna scheda: clicca un dominio per cercarlo nel ruolo scelto (i sottodomini restano separati) o espandilo per vedere indirizzi e conteggi, 50 per pagina. Clicca Indirizzo o Email per ordinare, di nuovo per invertire.

**Esporta CSV** scarica tutte le pagine della ricerca con conteggi e ordinamento correnti (UTF-8, separatore virgola); **Esporta CSV del dominio** tutti gli indirizzi del dominio aperto. Ogni messaggio conta una volta per ruolo e indirizzo, escluso il cestino locale. Un apostrofo protegge gli indirizzi che iniziano con un carattere di formula. SQLite costruisce l’indice in background e riprende al riavvio: fino al completamento i conteggi sono parziali; importazioni ed eliminazioni li aggiornano automaticamente. Le prove di prestazione sono descritte in `BENCHMARK.md` nel repository.

## Filtri e attività

Di norma, quando una sincronizzazione IMAP o un’importazione di file o cartelle aggiunge email e almeno un filtro attivo ha azioni, l’attività resta in attesa anche dopo un riavvio. In Attività premi **Applica filtri**: l’anteprima conta ogni nuova email nel primo filtro attivo corrispondente in ordine di priorità, comprese le eccezioni senza azioni, ed esclude i duplicati. Le ricerche sul contenuto attendono l’indicizzazione. Controlla quantità e azioni in ordine: **Conferma e applica** avvia la coda, eliminazioni comprese; Annulla lascia l’attività in attesa. Se regole o corrispondenze cambiano, riapri l’anteprima. Ogni azione di esportazione produce un file per filtro e attività in Esporta / Manutenzione. **Concludi senza filtri** conserva le email senza azioni. **Applica adesso** nella pagina Filtri cerca invece in tutto l’archivio.

**Filtri senza conferma** — In Account IMAP, con la sincronizzazione automatica, seleziona **Applica automaticamente i filtri in blocco a fine sincronizzazione** (disattivato per impostazione predefinita). Le regole attive si applicano solo alle nuove email della singola sincronizzazione programmata, senza anteprima né conferma, eliminazioni locali e sul server comprese. Attività già in attesa, sincronizzazioni manuali e importazioni da file mantengono la conferma. Per sicurezza un lotto con eliminazioni attende la tua conferma oltre **Massimo email da cancellare per volta**, impostato in Account IMAP.

Dopo un arresto durante i filtri controlla il lotto sospeso e le operazioni già effettuate sul server prima di confermare altre azioni. Gli avvisi nella pagina principale si aggiornano ogni minuto e mostrano fino a dieci attività; non vengono inviati messaggi esterni.

### Pulizia dell’elenco delle attività

**Pulisci completate** e **Pulisci quelle in errore** tolgono le voci dall’elenco senza toccare email, file esportati e indicizzazione; le attività in corso o in coda restano. Con **Pulizia automatica delle completate** scegli dopo quanti giorni (1, 7, 30 o 90) le attività completate o annullate escono da sole dall’elenco: è utile con sincronizzazioni automatiche frequenti. Il controllo avviene all’avvio e ogni dieci minuti. Le attività in errore restano finché non le pulisci.

## Dashboard, duplicati e spazio

**Dashboard** mostra gli ultimi 12 mesi con messaggi per data della mail, dimensione degli EML originali e del database e i totali per account IMAP (una mail in più cartelle conta una volta per account). La stima del risparmio considera i riferimenti ripetuti a contenuti condivisi ed esclude la compressione.

**Duplicati** — Cerca duplicati raggruppa i messaggi attivi con lo stesso Message-ID non vuoto e lo stesso mittente; SHA-256 diversi indicano originali diversi. Le copie già unite in fase di importazione non compaiono separatamente. **Tutti i gruppi** classifica i duplicati per dimensione, numero di allegati o data e **Scegli automaticamente** propone le copie da eliminare: controlla gli ID e deseleziona le eccezioni prima della cancellazione locale, perché le copie possono differire. Non viene cancellato nulla senza conferma.

**Allegati più grandi** — Apri l’email per controllarla oppure scegli **Elimina email**: viene rimosso l’intero messaggio. **Rimuovi allegato**, dal lettore o dai menu di selezione e risultati, modifica definitivamente l’EML locale conservando testo e dati condivisi. L’anteprima mostra tutti gli allegati idonei dei messaggi corrispondenti, anche quelli estranei al termine cercato: deseleziona i file da conservare. Ogni email è salvata separatamente, quindi tieni aperta la pagina; annullamenti ed errori non disfano le modifiche già applicate. Le firme possono perdere validità e sono escluse le parti in elaborazione e quelle che costituiscono l’intero messaggio. Esporta prima gli originali. Lo spazio dei contenuti condivisi si libera solo dopo l’ultima copia ed è riutilizzato internamente fino alla compattazione.

## Esportazione, backup e ripristino

### Formati

- **Esporta l’intero archivio** usa SQLite come formato predefinito e crea una copia `.sqlite` del database, che si ripristina da Esporta oppure sostituendo `dati/archivio.sqlite` a programma chiuso. È l’unico formato con indici, OCR, account e filtri.
- Per le email selezionate, tutti i risultati e le azioni dei filtri puoi scegliere un unico `.mbox`, un `.mbox.gz`, EML divisi per cartella in ZIP o TAR.GZ, oppure un mbox per cartella in ZIP. Nei formati per cartella ogni messaggio compare in tutte le cartelle assegnate; nel mbox unico una volta sola. Questi formati escludono il cestino locale, gli indici dei testi e i risultati OCR: alla reimportazione servirà ripetere l’indicizzazione.
- EML e allegati si scaricano a blocchi; lascia spazio per la copia temporanea.

### Credenziali nel backup

Per impostazione predefinita il backup SQLite esclude password e token OAuth: dopo il ripristino reinserisci le password e autorizza di nuovo gli account OAuth. Per salvare anche le credenziali cifrate seleziona **Includi credenziali degli account** prima di ogni esportazione. Su Windows sono legate al profilo utente, su Linux e macOS a `dati/credentials.key`, da conservare separatamente. In alternativa scegli una password portabile di almeno 12 caratteri, valida anche per Server: la posta resta in chiaro, quindi usa solo copie fidate e proteggi il file. Su Server inserisci la password nella migrazione; su Light apri la copia offline come archivio e sblocca le credenziali da Esporta. Controlla gli account prima di riattivarli. Senza credenziali serve temporaneamente spazio nella cartella dati per una copia del database. Il backup può includere anche le attività sospese e lo stato dei filtri: vengono congelate senza riavviare azioni distruttive.

### Verifica dell’integrità

In Esporta scegli **Verifica integrità archivio** per controllare EML e allegati con SHA-256 e ottenere un CSV. Durante il controllo evita modifiche. Gli hash delle email originali sopravvivono alle migrazioni con Server in entrambe le direzioni, così gli stessi originali sono riconosciuti alla reimportazione.

### Protezione dati e pianificazione

In **Esporta → Protezione dati e pianificazione**:

- **Backup e verifica SHA-256** di messaggi e allegati: intervalli in ore, inizialmente disattivati (0). Il programma accoda una attività alla volta e deve restare aperto; gli intervalli decorrono dall’ultimo avvio programmato. Ogni backup SQLite viene riaperto per controllarne struttura e riferimenti, senza sostituire la verifica SHA-256. I backup automatici escludono le credenziali. Dopo la verifica di una nuova copia vengono rimosse solo le copie automatiche registrate in eccesso (3 da conservare inizialmente). Conserva una copia separata su un altro supporto.
- **Riserva di spazio** (256 MiB iniziali): sotto questa soglia le operazioni controllate possono fermarsi con errore e l’indicizzazione attende. È una soglia di controllo, non una prenotazione: per file grandi considera anche il volume temporaneo.

Un’importazione con errori CRC o troncamenti può aver già salvato alcuni messaggi: correggi la sorgente e riprova.

### Ripristino di un backup SQLite

In Esporta scegli **Ripristina** per un backup affidabile `mailarchive-*.sqlite` nella cartella di esportazione, digita RESTORE e riavvia Light dopo la verifica. Si sostituisce tutto il database, inclusi account e filtri. Lascia spazio per la copia in preparazione e per `before-restore-*.sqlite` nella cartella dati privata, e proteggi questa copia come il database originale. Il file INI e le chiavi esterne restano separati.

### Ripristino su IMAP

Configura l’account di destinazione in Account IMAP e crea prima la cartella sul server. Da Azioni sui selezionati o su tutti i risultati scegli **Ripristina su IMAP**, indica l’ID account e la cartella e controlla la destinazione. APPEND copia i messaggi con i flag letto e speciale. Una destinazione seguita da `/*` ricrea la struttura (da sola, `/*` parte dalla radice): puoi usare l’albero locale o le cartelle IMAP di origine, anche nascoste. Le sincronizzazioni recenti ricordano percorsi ed etichette; per email più vecchie senza questi dati si usa il percorso in archivio. Una mail in più cartelle può essere copiata in ciascuna. La data di ricezione è quella originale, altrimenti la data del messaggio e infine quella del server.

Si saltano le copie di pari dimensione IMAP e identiche byte per byte. Il confronto tollerante facoltativo usa il Message-ID e ignora fine riga e le intestazioni Received, Return-Path, Delivered-To e X-Original-To, quindi può saltare messaggi distinti solo per questi dati; per copie fedeli scegli il confronto esatto. Questi confronti non autorizzano mai cancellazioni remote. I provider che riscrivono i messaggi possono generare duplicati. **Riprendi IMAP** in Attività continua il piano salvato dopo annullamento o errore; pulire l’attività elimina il punto di ripresa.

## Aggiornamenti

- **Pacchetti dal repository firmato**: `apt upgrade` o `dnf upgrade`.
- **Copia portatile**: esegui prima un backup completo da **Esporta**, chiudi il programma e sostituisci solo l’eseguibile. In alternativa usa `update.py`, presente in ogni release, che verifica il manifesto firmato con la chiave GPG prevista e il checksum, conserva il binario precedente e richiede Python 3.12+, GnuPG e accesso a GitHub.

```bash
python3 tools/update.py
python3 update.py --requested ./dati/update.request
```

Il primo comando controlla se c’è una nuova release; pianificalo con `--apply` tramite cron o Utilità di pianificazione per installare automaticamente. La Dashboard può controllare GitHub una volta al giorno mentre l’applicazione è aperta (opzione inizialmente disattivata) e offre file e checksum della release. **Richiedi aggiornamento firmato** registra solo la versione scelta: il secondo comando, eseguito accanto all’eseguibile a programma chiuso e con il percorso dati effettivo, la installa dopo aver verificato versione, firma e checksum. Se cambia la versione disponibile occorre confermare di nuovo.

## Compilazione

### Linux

Per ottenere i sorgenti:

```bash
git clone https://github.com/renzodambrosi/mailarchiver-light.git
cd mailarchiver-light
```

Le build locali usano libcurl e libsodium di sistema; SQLite, miniz, RE2 e l’interfaccia sono inclusi. I pacchetti per OCR, PDF, EPS e PST sono facoltativi. Se la distribuzione è troppo vecchia per il binario portatile, compila sul sistema di destinazione con un g++ recente.

**Debian 12/13 e Ubuntu 22.04/24.04**

```bash
sudo apt update
# Per eseguire il binario (su Ubuntu 24.04 e Debian 13 libcurl4t64)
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

**Fedora e Rocky Linux 9/10** — Su Rocky abilita prima CRB ed EPEL, se consentiti sul sistema:

```bash
sudo dnf install dnf-plugins-core
sudo dnf config-manager --set-enabled crb
sudo dnf install epel-release
```

Su Fedora e Rocky:

```bash
sudo dnf install ca-certificates libgcc libcurl xdg-utils
sudo dnf install git make gcc gcc-c++ python3 libcurl-devel libsodium-devel openssl-devel xz-devel bzip2-devel
make -j4 PLATFORM=linux CXX=g++
./build/linux/MailArchiver
```

Per PDF e OCR installa i pacchetti disponibili nella tua versione. Se hai già libcurl-minimal verifica con `ldd build/linux/MailArchiver` che libcurl.so.4 sia risolta. Per i PST cerca il pacchetto che fornisce readpst.

```bash
sudo dnf install poppler-utils ghostscript tesseract
sudo dnf install tesseract-langpack-ita tesseract-langpack-eng tesseract-langpack-fra tesseract-langpack-deu
dnf provides '*/readpst'
sudo dnf install libpst   # se è il pacchetto indicato da dnf
tesseract --list-langs
```

Se mancano i [modelli OCR](https://packages.fedoraproject.org/pkgs/tesseract-tessdata/tesseract-langpack-ita/) scarica i file `.traineddata` indicati nella tabella dei programmi esterni e imposta `tessdata`. Per WPD, PUB e VSD installa anche LibreOffice.

### macOS (sperimentale)

Installa gli strumenti Apple con `xcode-select --install`, poi [Homebrew](https://brew.sh/). Dalla cartella del progetto:

```bash
brew install python libsodium openssl xz
brew install poppler tesseract tesseract-lang ghostscript libpst
make -j4 PLATFORM=macos CXX=clang++ CC=clang
./build/macos/MailArchiver
```

La seconda riga aggiunge i parser facoltativi, incluso [libpst](https://formulae.brew.sh/formula/libpst). L’eseguibile è per l’architettura del Mac usato, non è firmato né notarizzato e il port non è stato provato su macOS.

### Windows

Il codice è C++17. Le librerie sono in `third_party/` e vengono collegate in modo statico:

| Libreria | Versione | Licenza | Uso |
|---|---|---|---|
| SQLite (amalgamation) | 3.55.0 | pubblico dominio | database, ricerca FTS5 |
| cpp-httplib | 0.70.0 | MIT | server web |
| nlohmann/json | 3.12.0 | MIT | JSON |
| miniz | 3.1.2 | MIT | deflate e ZIP |
| libcurl (statica, TLS Schannel di Windows) | 8.24.0 | curl (simile a MIT) | IMAP e HTTPS |
| RE2 | 2022-06-01 | BSD | espressioni regolari |

`third_party/curl-win/` contiene libcurl già compilata; si ricompila con `build-env/build-curl.sh`, che scarica i sorgenti da curl.se se mancano. L’interfaccia web (`ui/`) è incorporata nell’eseguibile da `tools/embed.py` durante la compilazione.

**Su Windows con MSYS2 (consigliato)**

1. Installa [MSYS2](https://www.msys2.org/) (`msys2-x86_64-<data>.exe`, cartella predefinita `C:\msys64`).
2. Dal menu Start apri **MSYS2 MINGW64** (non MSYS né UCRT64).
3. Aggiorna e installa compilatore e strumenti:
   ```bash
   pacman -Syu
   ```
   Se la finestra si chiude, riaprila e ripeti `pacman -Syu`, poi:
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
5. Il risultato è `build/windows/MailArchiver.exe`. `CROSS=` vuoto fa usare `g++`, `gcc` e `windres` di MSYS2 invece del cross-compilatore Linux.

**Da Debian con MinGW-w64**

```bash
sudo apt install make python3 g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 zstd curl
sh build-env/windows-libs.sh
make PLATFORM=windows -j4
x86_64-w64-mingw32-objdump -p build/windows/MailArchiver.exe | grep 'DLL Name'
```

Se sono presenti più varianti del compilatore seleziona la variante posix di gcc e g++ con `update-alternatives`.

### Prove

`python3 tools/smoke.py build/linux/MailArchiver` esegue la prova completa su Linux; con Wine installato `python3 tools/smoke.py build/windows/MailArchiver.exe` prova la versione Windows. `python3 tools/check_docs.py` controlla che documentazione italiana e inglese siano allineate.

## Release e pubblicazione

Usa un checkout pulito su Linux x86_64 con gli strumenti di compilazione Linux e Windows, dpkg-deb, Docker, curl e objdump (su Debian `sudo apt install dpkg docker.io curl binutils desktop-file-utils`) e verifica l’accesso a Docker. Il pacchetto RPM è compilato in Rocky Linux 9 da `build-env/rocky.sh`: il Dockerfile verifica gli hash dei sorgenti, compila libsodium e readpst con libpst statica, usa il libcurl di Rocky ed esegue rpmbuild con dipendenze ELF automatiche. Per ricostruire solo l’RPM:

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

Lo script incrementa la patch, ricompila e prova Linux e, se c’è Wine, Windows. Genera `dist/vX.Y.Z/` senza sovrascrivere cartelle esistenti, con SHA256SUMS e documentazione, e ripristina VERSION in caso di errore. Aggiungi le novità in [CHANGELOG.md](CHANGELOG.md). Le build Linux standard dipendono dalle librerie del sistema di compilazione, incluse libsodium e libstdc++; le prime release usavano gli header Debian 12, libstdc++ e libsodium statiche e `build-env/compat-arc.c` con `-Wl,--wrap=arc4random` per glibc 2.34. Per includere una build Mac compila sul Mac impostando VERSION alla patch successiva, copia l’eseguibile in `build/macos/MailArchiver` sul computer Linux ed esegui `python3 tools/release.py --mac` al posto di `make release`.

**Pubblicazione su Gitea e GitHub** — Per i manutentori il remote `origin` punta a Gitea via HTTPS e `github` al repository pubblico. Servono Python 3.10+, `requests` e GitHub CLI autenticato. Per Gitea usa il prompt o la variabile `GITEA_TOKEN`, mai credenziali negli URL. Dopo aver creato i pacchetti e il tag sul commit corrente di `main`, controlla i file e pubblica con le note salvate fuori dal repository. Il primo comando verifica solo i file locali. Se un invio si interrompe ripeti il secondo con gli stessi file e note. Le due piattaforme sono aggiornate separatamente.

```sh
python3 tools/publish.py
python3 tools/publish.py --publish ../notes.md
python3 tools/publish.py --verify
```

## Struttura del codice

| File | Contenuto |
|---|---|
| `src/main.cpp` | avvio, istanza unica, registrazione dei lavori, apertura del browser |
| `src/config.*` | lettura di `MailArchiver.ini`, ricerca dei programmi esterni |
| `src/db.*` | SQLite (una connessione per thread, WAL), schema |
| `src/mime.*` | analisi MIME per posizioni (RFC 5322/2045/2047/2231) |
| `src/store.*` | archiviazione byte-esatta: scheletro compresso e allegati deduplicati, verifica SHA-256 |
| `src/cfb.h`, `src/oldoffice.*` | lettore OLE (Compound File), testo da Word, Excel e PowerPoint 97-2003 |
| `src/importer.*`, `src/msg.*` | importazione EML, EMLX, MBOX, Takeout, ZIP, TAR, TGZ e PST, lettore MSG (CFB/MAPI) |
| `src/extract.*` | indicizzazione degli allegati e OCR (thread dedicati, programmi esterni) |
| `src/imap.*` | client IMAP su libcurl, sincronizzazione, cancellazione dal server, OAuth2 Microsoft |
| `src/imap_server.*` | server IMAP di deposito |
| `src/search.*` | ricerca libera e avanzata (FTS5 per parole, trigrammi per «contiene») |
| `src/filters.*` | filtri automatici con coda di azioni |
| `src/jobs.*` | coda delle attività, pianificazione e pulizia dell’elenco |
| `src/archive.*` | cartelle, cestino locale, esportazioni, copia del database, compattazione |
| `src/web.*` | server HTTP e API JSON |
| `ui/` | interfaccia web (HTML, JS, CSS e traduzioni) incorporata nell’eseguibile |

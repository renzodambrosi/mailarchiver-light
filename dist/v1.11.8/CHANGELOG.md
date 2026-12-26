# Mail Archiver Light

Novità di ogni versione. Le istruzioni d’uso sono in [README.md](README.md) e [README.en.md](README.en.md).
Changes in each version. Usage instructions are in the READMEs.

## 1.11.8

- Sincronizzazione e pulizia IMAP riprendono da sole se il server rifiuta un comando o chiude la connessione, con attese crescenti e per circa un giorno. Il registro riporta la risposta del server.
- IMAP sync and cleanup resume by themselves if the server refuses a command or closes the connection, with increasing waits and for about a day. The job log shows the server response.
- La connessione IMAP viene rinnovata ogni 30 minuti per evitare interruzioni. Il valore si cambia con `riconnessione_minuti`.
- The IMAP connection is renewed every 30 minutes to avoid interruptions. Change the value with `riconnessione_minuti`.
- Interfaccia inglese: tradotte alcune parole rimaste in italiano nei messaggi delle attività.
- English interface: some words left in Italian in job messages are now translated.

## 1.11.7

- La cancellazione manuale dal server IMAP confronta il contenuto prima di cancellare, non più solo il Message-ID. Le copie rovinate da Google Takeout vengono prima sostituite con l’originale; le email diverse restano sul server e sono indicate nel registro.
- Manual deletion from the IMAP server compares the content before deleting, no longer just the Message-ID. Copies damaged by Google Takeout are first replaced with the original; differing messages stay on the server and are listed in the job log.

## 1.11.6

- La pulizia IMAP recupera dal server le lettere accentate che Google Takeout ha sostituito con � nelle vecchie email: prima salva l’originale e aggiorna testo e ricerca, poi cancella. Finora queste email venivano saltate.
- IMAP cleanup recovers from the server the accented letters Google Takeout replaced with � in old messages: it first stores the original and updates text and search, then deletes. Until now these messages were skipped.

## 1.11.5

- Il registro spiega perché la pulizia IMAP salta un’email già mentre lavora, e i totali restano anche se annulli l’attività.
- The job log explains why IMAP cleanup skips a message while it is still running, and the totals are kept even if you cancel.

## 1.11.4

- La pulizia IMAP funziona anche per le email importate prima da Google Takeout: se differiscono solo per le modifiche di Takeout, l’archivio salva l’originale esatto del server e poi lo cancella.
- IMAP cleanup also works for messages first imported from Google Takeout: if they differ only by what Takeout alters, the archive stores the exact server original and then deletes it.
- La pulizia IMAP chiede prima al server quali email ha ancora: quelle non più visibili non vengono controllate né contate nella soglia.
- IMAP cleanup first asks the server which messages it still has: those no longer visible are neither checked nor counted towards the limit.
- L’avanzamento indica quante email vengono saltate e il registro spiega il motivo, con alcuni ID di esempio.
- Progress shows how many messages are skipped and the job log explains why, with a few sample IDs.

## 1.11.3

- Attività mostra l’avanzamento reale quando pulisce o cancella email dal server IMAP: email controllate, email tolte e percentuale. Prima la barra restava ferma fino alla fine.
- Jobs shows real progress while cleaning or deleting messages on the IMAP server: messages checked, messages removed and percentage. The bar used to stand still until the end.
- Se annulli una cancellazione a metà, l’archivio ricorda le email già tolte dal server.
- If you cancel a deletion halfway, the archive remembers the messages already removed from the server.

## 1.11.2

- Quando la pulizia IMAP o un filtro automatico supera la soglia di cancellazioni, il messaggio indica quante email ha trovato, la soglia e dove cambiarla. Un’email con più etichette Gmail conta una volta sola.
- When IMAP cleanup or an automatic filter exceeds the deletion limit, the message shows how many messages were found, the limit and where to change it. A message with several Gmail labels counts once.
- La soglia di cancellazioni passa da Esporta ad Account IMAP, sotto l’elenco degli account, e si chiama «Massimo email da cancellare per volta». Il valore già impostato resta valido.
- The deletion limit moves from Export to IMAP accounts, below the account list, and is now “Maximum messages deleted at a time”. Your current value is kept.

## 1.11.1

- Attività: pulizia automatica delle attività completate o annullate più vecchie di 1, 7, 30 o 90 giorni. Quelle in errore restano finché non le pulisci.
- Jobs: automatically clear completed or cancelled jobs older than 1, 7, 30 or 90 days. Failed jobs stay until you clear them.
- Il visualizzatore carica il corpo dell’email senza aggiungere passi alla cronologia del browser, così il tasto Indietro lascia la pagina invece di navigare dentro l’email.
- The message viewer loads the body without adding browser history entries, so Back leaves the page instead of navigating inside the message.
- README riorganizzati per argomento e note di versione spostate in questo file.
- READMEs reorganized by topic, with version notes moved to this file.

## 1.11.0

- Conversazioni con indice temporaneo su disco, annidamento delle ricerche salvate per trascinamento e conteggi aggiornati ogni cinque minuti.
- Ripristino IMAP con `/*` dall’albero locale o dalle cartelle IMAP di origine, confronto facoltativo tollerante per Message-ID.
- Dashboard: classifica di tutti i gruppi di duplicati, rimozione di allegati da selezioni e risultati, hash originali conservati nelle migrazioni con Server.
- Richiesta di aggiornamento firmato dalla Dashboard, installata da `update.py --requested`.
- Disk-backed conversations, drag-and-drop nesting of saved searches and counts refreshed every five minutes.
- IMAP restore with `/*` from the local tree or source IMAP folders, optional tolerant Message-ID comparison.
- Dashboard ranking of all duplicate groups, attachment removal from selections and results, original hashes preserved across Server migrations.
- Signed upgrade requests from Dashboard, installed by `update.py --requested`.

## 1.10.0

- Conversazioni raggruppate su tutta la ricerca, sottocartelle dinamiche `Gruppo/Nome`, modifica dei criteri con Usa ricerca corrente.
- Ripristino IMAP su prefisso `/*`, data di ricezione originale, ripresa del piano salvato.
- Scelta automatica delle copie duplicate, rimozione definitiva di un allegato, ripristino di un backup SQLite da Esporta.
- Conversations grouped across the whole search, `Group/Name` smart subfolders, Use current search to edit criteria.
- IMAP restore to a `/*` prefix, original reception time, resumable plan.
- Auto-select for duplicate copies, permanent attachment removal, SQLite backup restore from Export.

## 1.9.1

- Condizioni sullo stesso allegato nella ricerca avanzata. Le operazioni massive non si fermano più a due milioni di ID.
- Match conditions on the same attachment in advanced search. Bulk actions no longer stop at two million IDs.

## 1.9.0

- Allegati più grandi, limiti di dimensione in KiB, conversazioni, cartelle dinamiche e ripristino su IMAP.
- Controllo giornaliero delle release, aggiornamenti firmati con `update.py` e repository APT/RPM firmato.
- Largest attachments, size limits in KiB, conversations, smart folders and restore to IMAP.
- Daily release check, signed updates with `update.py` and a signed APT/RPM repository.

## 1.8.0

- Dashboard, ricerca dei duplicati e ricerca per estensione e tipo MIME degli allegati.
- Dashboard, duplicate search and attachment search by extension and MIME type.

## 1.7.1

- Indice dedicato per ordinare la rubrica per numero di messaggi, benchmark e prove di guasto (`BENCHMARK.md` nel repository).
- Dedicated index for sorting the address directory by message count, benchmarks and failure tests.

## 1.7.0

- Protezione dati: backup e verifiche SHA-256 programmati, rotazione delle copie verificate, riserva di spazio, soglia di messaggi per eliminazioni automatiche e avvisi.
- Data protection: scheduled backups and SHA-256 checks, rotation of verified copies, free space reserve, message limit for automatic deletions and alerts.

## 1.6.1

- Riavvio delle attività trasferite, ripresa rapida facoltativa degli archivi compressi, anteprima parziale dei messaggi molto grandi e verifica dei servizi.
- Restart of transferred jobs, optional fast recovery for compressed archives, partial preview of very large messages and service checks.

## 1.6.0

- Deposito IMAPS con TLS diretto, esportazioni EML in TAR.GZ, download a blocchi, Tika Server locale e conversioni Office isolate con Docker o Podman.
- Implicit TLS for the IMAP deposit, TAR.GZ exports, streamed downloads, local Tika Server and isolated Office conversion with Docker or Podman.

## 1.5.1

- Importazione diretta di mbox.gz e mbx.gz, limite OCR per pagina PDF ed EPS, attività sospese e stato dei filtri nei backup SQLite.
- Direct mbox.gz and mbx.gz import, per-page OCR budget for PDF and EPS, suspended jobs and filter state in SQLite backups.

## 1.5.0

- Anteprima PDF e Office con download originale, deposito IMAP con STARTTLS e filtri in blocco, TAR.BZ2 e TAR.XZ in streaming, Apache Tika e ImageMagick facoltativi.
- Licenza GPL-3.0-only e pubblicazione delle release su Gitea e GitHub.
- PDF and Office preview with original download, IMAP deposit with STARTTLS and filter batches, streamed TAR.BZ2 and TAR.XZ, optional Apache Tika and ImageMagick.
- GPL-3.0-only license and release publishing to Gitea and GitHub.

## 1.4.3

- Intervalli IMAP: senza ora, Da vale 00:00:00 e Fino a 23:59:59 nel fuso del browser.
- IMAP ranges: without a time, From is 00:00:00 and Until 23:59:59 in the browser time zone.

## 1.4.2

- Controllo dei TIFF troncati e limite OCR per immagine configurabile (`ocr_timeout_immagine`).
- Truncated TIFF detection and configurable per-image OCR timeout (`ocr_timeout_immagine`).

## 1.4.1

- Associazione a Gmail di un archivio Takeout già importato.
- Link an already imported Takeout archive to Gmail.

## 1.4.0

- Ripresa persistente di importazioni e sincronizzazioni, verifica SHA-256 dell’archivio e credenziali portabili con password.
- Persistent resume of imports and syncs, SHA-256 archive verification and password-protected portable credentials.

## 1.3.0

- Riconciliazione Gmail per Message-ID e X-GM-MSGID e controllo della sequenza dei volumi Takeout.
- Gmail reconciliation by Message-ID and X-GM-MSGID and Takeout volume sequence checks.

## 1.2.0 – 1.2.27

- 1.2.27: ripresa della sincronizzazione Gmail dopo Google Takeout. / Resume Gmail sync after Google Takeout.
- 1.2.26: calendari Microsoft 365 localizzati esclusi prima di aprirli. / Localized Microsoft 365 calendars skipped before opening.
- 1.2.23 – 1.2.25: OCR delle immagini nei documenti Office, reindicizzazione selettiva ed elenco OCR filtrabile. / OCR of images in Office documents, selective reindexing and filterable OCR list.
- 1.2.18 – 1.2.22: recupero del testo con LibreOffice e nuovi tentativi sulle parti senza testo, anche per tipo MIME. / LibreOffice text fallback and retries of parts without text, also by MIME type.
- 1.2.13 – 1.2.17: indice degli indirizzi, ordinamento, raggruppamento per dominio ed esportazione CSV; velocità e tempo residuo delle importazioni TAR. / Address index, sorting, grouping by domain and CSV export; TAR import speed and remaining time.
- 1.2.9 – 1.2.12: pausa e ripresa di importazioni e sincronizzazioni, importazione diretta TGZ, intestazioni TAR estese. / Pause and resume of imports and syncs, direct TGZ import, extended TAR headers.
- 1.2.5 – 1.2.8: conferma dei filtri in blocco, rilevamento IMAP, STARTTLS, SCRAM, certificati client, controlli periodici e pulizia IMAP per età. / Bulk filter confirmation, IMAP detection, STARTTLS, SCRAM, client certificates, periodic checks and age-based IMAP cleanup.
- 1.2.3 – 1.2.4: esportazione per cartella in EML o mbox e credenziali facoltative nel backup SQLite. / Per-folder EML or mbox export and optional credentials in SQLite backups.
- 1.2.0 – 1.2.2: interfaccia bilingue, cartelle Thunderbird mbox e Maildir. / Bilingual interface, Thunderbird mbox and Maildir folders.

## 1.0.0 – 1.1.2

- 1.1.0 – 1.1.2: ricerca booleana e regex nei filtri, temi chiaro, scuro e automatico. / Boolean and regex search in filters, light, dark and automatic themes.
- 1.0.4 – 1.0.7: percorso dell’INI in uso, anteprima delle immagini, guide per tenant Microsoft, OAuth2 aziendale e password per app Gmail. / Active INI path, image preview, guides for Microsoft tenants, work OAuth2 and Gmail app passwords.
- 1.0.1 – 1.0.3: tenant Microsoft `organizations` predefinito, pacchetti DEB e RPM con readpst incluso. / Default `organizations` Microsoft tenant, DEB and RPM packages with bundled readpst.
- 1.0.0: prima release per Linux e Windows, derivata da Mail Archiver Win. / First release for Linux and Windows, derived from Mail Archiver Win.

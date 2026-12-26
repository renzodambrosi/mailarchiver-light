import sys
from pathlib import Path
out = sys.argv[1]
DOC = r"""
#Mail Archiver Light – Manuale
!Archivio di posta locale · versione @VERSION@
=Attività trasferite e spazio temporaneo
In Attività usa Riavvia per le importazioni, le sincronizzazioni e le verifiche di integrità sospese. Seleziona di nuovo la sorgente in Importa o abilita l’account corrispondente. Rivedi lotto apre le azioni sui messaggi già acquisiti. Chiudi attività conserva i messaggi.
Per un MBOX originale con punto di ripresa portabile, il programma verifica il prefisso prima di ripartire. I parametri trasferiti escludono percorsi assoluti, segreti e comandi di cancellazione.
Ripresa rapida archivi compressi è facoltativa. Riserva spazio locale per tutti i messaggi decompressi. Dopo la preparazione, un riavvio sulla stessa installazione può saltare i blocchi già acquisiti. Se la preparazione si interrompe va ripetuta. Senza questa opzione il programma legge direttamente il flusso.
Verifica servizi prova Tika Server e il contenitore LibreOffice. Per messaggi molto grandi tieni spazio temporaneo per un EML. Oltre 8 MiB di corpo codificato l’anteprima è parziale. Scarica l’originale per leggerlo tutto.
=Protezione dati e pianificazione
In Esporta apri Protezione dati e pianificazione. Imposta gli intervalli in ore per backup e verifica SHA-256 di messaggi e allegati. Entrambi sono inizialmente disattivati (0). Al primo avvio della pianificazione il programma accoda una attività alla volta. Lascia il programma in esecuzione. Gli intervalli decorrono dall’ultimo avvio programmato.
Ogni backup SQLite viene riaperto per controllare la struttura e i riferimenti. Questo controllo non sostituisce la verifica periodica SHA-256. I backup automatici escludono le credenziali. Dopo la verifica di una nuova copia vengono rimosse solo le copie automatiche registrate in eccesso (3 da conservare per impostazione iniziale). Conserva una copia separata su un altro supporto.
Sotto la riserva di spazio (256 MiB iniziali) le operazioni controllate possono fermarsi con errore. L’indicizzazione attende che torni spazio disponibile. La riserva è una soglia di controllo, non una prenotazione. Per importare o esportare file grandi considera anche il volume temporaneo.
In Account IMAP, sotto l’elenco degli account, Massimo email da cancellare per volta (100 iniziali) vale per ciascuna pulizia IMAP e per i lotti con filtri di eliminazione automatica. Il conteggio preventivo può includere messaggi che verrebbero poi esclusi. Se la soglia è superata controlla le attività prima di procedere manualmente. Le operazioni manuali restano sotto il tuo controllo.
Dopo un arresto durante i filtri controlla il lotto sospeso e le operazioni già effettuate sul server remoto prima di confermare altre azioni. Una importazione con errori CRC o troncamenti può aver già salvato alcuni messaggi. Correggi la sorgente e riprova. Gli avvisi nella pagina principale si aggiornano ogni minuto e mostrano fino a dieci attività. Non vengono inviati messaggi esterni.
=Prestazioni della rubrica
L’ordinamento per numero di messaggi crescente usa un indice dedicato, con indirizzo in ordine alfabetico in caso di parità. Dopo l’aggiornamento la creazione dell’indice può richiedere spazio e tempo al primo avvio. Il file BENCHMARK.md nel repository descrive le prove con messaggi sintetici e le condizioni di misura.
=Dashboard e ricerca allegati
Apri Dashboard per consultare gli ultimi 12 mesi con messaggi per data della mail, la dimensione degli EML originali, quella del database e i totali per account IMAP. Una mail in più cartelle conta una volta per account. La stima del risparmio considera i riferimenti ripetuti a contenuti condivisi ed esclude la compressione.
Cerca duplicati raggruppa i messaggi attivi con lo stesso Message-ID non vuoto e lo stesso mittente. Confronta apre il gruppo in Archivio. SHA-256 diversi indicano originali diversi. Verifica le mail e seleziona le singole copie prima di eliminarle localmente. La ricerca non cancella nulla. Le copie già unite in fase di importazione non compaiono separatamente.
In ricerca avanzata inserisci pdf o .pdf in Estensione, oppure un tipo MIME esatto come image/jpeg. La ricerca ignora maiuscole e minuscole. Due condizioni sulla stessa mail possono corrispondere ad allegati diversi.
=Spazio, conversazioni e ripristino
In Dashboard apri Allegati più grandi. Apri l’email per controllarla oppure scegli Elimina email e conferma la modalità. Viene rimosso l’intero messaggio. Lo spazio dei contenuti condivisi è recuperabile solo dopo l’ultima copia e quello del database può essere riutilizzato internamente.
In Ricerca avanzata imposta limiti inclusivi in KiB (1 KiB = 1024 byte). Ogni criterio sugli allegati verifica se almeno un allegato lo soddisfa. Criteri diversi possono riferirsi ad allegati diversi.
Dal lettore scegli Conversazione. La ricerca segue Message-ID, References e In-Reply-To anche per risposte indirette. Con Salva ricerca sopra l’albero crei una cartella dinamica. Ogni apertura ripete la ricerca. La × elimina solo la ricerca.
Per il ripristino configura l’account di destinazione in Account IMAP e crea prima la cartella sul server remoto. Da Azioni sui selezionati o su tutti i risultati scegli Ripristina su IMAP, indica l’ID account e il nome della cartella e controlla la destinazione. APPEND copia i messaggi con i flag letto e speciale. La data di ricezione sul server può cambiare. Se interrompi, le copie già caricate rimangono. Ripetere può creare duplicati.
La Dashboard può controllare GitHub una volta al giorno mentre resta aperta l’applicazione. L’opzione è disattivata all’inizio. Per installare gli aggiornamenti firmati consulta il README.
=Ricerca sullo stesso allegato
In ricerca avanzata attiva Condizioni sullo stesso allegato per combinare estensione, tipo MIME, dimensione e nome o testo indicizzato. I criteri sugli allegati formano un gruppo nella posizione del primo criterio di questo tipo. AND, OR e NOT interni al gruppo si applicano a ciascun allegato. Almeno un allegato deve soddisfare il gruppo. Cercando PDF e dimensione minima 10240 KiB, una mail con un piccolo PDF e un JPEG grande viene esclusa. Lascia disattivata l’opzione per mantenere le corrispondenze indipendenti. Filtri e cartelle dinamiche conservano la scelta.
Le operazioni massive non si fermano più a due milioni di ID. Per selezioni molto grandi serve memoria sufficiente a contenere gli identificativi. Per trasferire le cartelle dinamiche in entrambe le direzioni tramite SQLite usa Server 1.14.1 o successivo.
=Ripristino e organizzazione della posta
Sul desktop, Conversazioni raggruppa tutta la ricerca prima di suddividerla in pagine, usando Message-ID, References e In-Reply-To. Espandi una riga per selezionare singole email. Le azioni su tutti i risultati riguardano ogni email corrispondente. Su ricerche molto grandi il raggruppamento richiede memoria aggiuntiva.
Salva la ricerca come Gruppo/Nome per creare una sottocartella dinamica. Apri Conteggio e modifica per vedere il conteggio aggiornato, riordinare o rinominare. Per cambiare i criteri apri la cartella, modifica la ricerca e scegli Usa ricerca corrente.
Ripristina su IMAP accetta una destinazione unica o un prefisso seguito da /* per ricreare la struttura visibile in archivio. Usa /* da solo per partire dalla radice. Una mail in più cartelle può essere copiata in ciascuna. In assenza della data di ricezione viene usata la data del messaggio e infine quella del server. Si saltano solo copie di pari dimensione IMAP e identiche byte per byte. I provider che riscrivono i messaggi possono generare duplicati. Riprendi IMAP in Attività continua il piano salvato dopo annullamento o errore. Pulire l’attività elimina il punto di ripresa.
In Panoramica, Scegli automaticamente propone le copie da eliminare in un gruppo di duplicati secondo dimensione, numero di allegati o data. Controlla prima di confermare perché le copie possono differire. Rimuovi allegato modifica definitivamente l’EML locale conservando testo e dati condivisi. Le firme possono perdere validità. Esporta prima gli originali. Sono escluse le parti in elaborazione e quelle che costituiscono l’intero messaggio. Lo spazio è riutilizzabile internamente fino alla compattazione.
In Esporta scegli Ripristina per un backup affidabile mailarchive-*.sqlite nella cartella di esportazione. Digita RESTORE e riavvia Light dopo la verifica. Si sostituisce tutto il database inclusi account e filtri. Lascia spazio per la copia in preparazione e per before-restore-*.sqlite nella cartella dati privata. Proteggi questa copia come il database originale. Il file INI e le chiavi esterne restano separati.
=Spazio, IMAP e aggiornamenti
Conversazioni usa un indice temporaneo privato su disco per collegare i messaggi. Solo i gruppi della pagina richiesta vengono restituiti con gli ID dei membri. Ogni pagina richiede spazio temporaneo e una scansione delle intestazioni corrispondenti. Trascina una ricerca salvata sopra un gruppo o una ricerca per annidarla. Trascinala su Salva ricerca per tornare alla radice. I conteggi si aggiornano all’apertura e ogni cinque minuti con la pagina visibile.
Nel ripristino IMAP con /* puoi usare l’albero locale o le cartelle di origine IMAP, anche se nascoste. Le nuove sincronizzazioni ricordano percorsi ed etichette. Per le vecchie email la cartella registrata può non conservare il separatore originale o le etichette. Senza dati IMAP si usa il percorso in archivio. Il confronto facoltativo per Message-ID ignora differenze di fine riga e nelle intestazioni Received, Return-Path, Delivered-To e X-Original-To. Può quindi saltare messaggi distinti solo per questi dati. Scegli il confronto esatto per copie fedeli. Questi confronti non autorizzano cancellazioni remote.
Nella Dashboard scegli Tutti i gruppi per classificare i duplicati per dimensione, numero di allegati o data. Controlla gli ID proposti e deseleziona le eccezioni prima della cancellazione locale. Le copie possono differire. Il lettore permette di rimuovere un allegato. I menu di selezione e risultati mostrano in anteprima tutti gli allegati idonei dei messaggi corrispondenti, anche quelli estranei al termine cercato. Deseleziona i file da conservare. Ogni email viene salvata separatamente. Tieni aperta la pagina. Annullamenti ed errori non annullano le modifiche già applicate. L’EML cambia definitivamente e le firme possono perdere validità. Fai prima un backup. Gli hash delle email originali ora sopravvivono alle migrazioni in entrambe le direzioni per riconoscerle quando vengono reimportate.
La Dashboard offre file e checksum della release GitHub. Richiedi aggiornamento firmato registra solo la versione scelta. Se desideri installarla configura il programma di aggiornamento esterno sul computer. Prima di installare verifica versione più recente, firma e checksum. Se cambia la versione disponibile occorre confermare di nuovo. Fai prima un backup.
Solo copie portatili. Chiudi prima il programma. Usa il percorso dati effettivo, ad esempio python3 update.py --requested ./dati/update.request. Per i pacchetti usa apt o dnf.
=Pulizia dell’elenco delle attività
In Attività scegli Pulizia automatica delle completate per togliere dall’elenco, dopo 1, 7, 30 o 90 giorni, le attività completate o annullate. È utile con sincronizzazioni automatiche frequenti. Il controllo avviene all’avvio e ogni dieci minuti. Le attività in errore restano finché non le pulisci. Email, esportazioni e indici non vengono toccati. Il corpo dell’email nel lettore non aggiunge più passi alla cronologia del browser.
=1. Che cos'è
Mail Archiver conserva in un archivio locale le email dei tuoi account e dei file di posta (EML, MSG, MBOX, PST, Google Takeout, archivi ZIP). Ogni email è conservata identica all'originale e si ritrova con una ricerca anche nel testo degli allegati (PDF, Word, Excel, immagini con OCR…).
SQLite è integrato. Il programma si chiama MailArchiver.exe su Windows e MailArchiver su Linux e macOS. Si usa dal browser all'indirizzo http://127.0.0.1:8765, solo da questo computer (a meno che tu non cambi l'impostazione).
=2. Primo avvio
*Linux con pacchetto@Installa il file .deb con sudo apt install ./nomefile.deb oppure il file .rpm con sudo dnf install ./nomefile.rpm. Apri Mail Archiver Light dal menu Applicazioni. Lascia aperto il terminale con il registro e usa Ctrl+C per terminare. Il programma salva configurazione e archivio in ~/.local/share/mailarchiver-light/ o nella cartella XDG_DATA_HOME/mailarchiver-light/.
*Linux portatile@Copia MailArchiver in una cartella scrivibile, apri un terminale nella cartella ed esegui chmod +x MailArchiver e poi ./MailArchiver. Usa Ctrl+C per uscire. Per i pacchetti di Debian, Ubuntu, Fedora e Rocky Linux leggi README.md.
*Linux e macOS@Metti i file in importa oppure indica cartella1 nella sezione [importazione]. Gli strumenti come pdftotext sono cercati nel PATH. Conserva separatamente dati/credentials.key con permessi 600 se vuoi ripristinare le credenziali insieme al backup SQLite.
=Primo avvio su Windows
-Crea una cartella, per esempio C:\MailArchiver, e copia dentro MailArchiver.exe. Scegli un disco con spazio: l'archivio occupa circa quanto la posta originale.
-Fai doppio clic su MailArchiver.exe. Se Windows mostra «PC protetto da Windows», premi «Ulteriori informazioni» e poi «Esegui comunque» (il programma non è firmato digitalmente).
-Si apre una finestra nera (il programma) e il browser sulla pagina dell'archivio. Non chiudere la finestra nera mentre usi l'archivio: chiudendola il programma termina.
-Al primo avvio vengono creati il file di configurazione MailArchiver.ini e le cartelle dati (archivio), esportazioni, temp e importa.
Se fai di nuovo doppio clic con il programma già aperto, si apre solo il browser. Per avviarlo automaticamente all'accensione, metti un collegamento a MailArchiver.exe nella cartella Esecuzione automatica (tasti Windows+R, scrivi shell:startup).
=3. Le cartelle del programma
*MailArchiver.exe@il programma.
*MailArchiver.ini@Apri Importa per leggere e copiare il percorso completo del file di configurazione (si modifica con il Blocco note; dopo una modifica riavvia il programma).
*dati@l'archivio: archivio.sqlite (database con email, allegati e indici) e mailarchiver.log (registro). È la cartella da salvare nei backup.
*esportazioni@i file creati con «Esporta».
*temp@spazio di lavoro temporaneo per conversioni e OCR.
*importa@una cartella comoda in cui copiare i file da importare.
*strumenti@(da creare) i programmi aggiuntivi descritti nel capitolo 5.
=4. Configurazione (MailArchiver.ini)
Le righe che iniziano con punto e virgola sono commenti; un commento deve stare su una riga sua (scrivere «porta = 9000 ; nota» non funziona). Nella cartella del programma scaricata da Gitea c'è il file MailArchiver.esempio.ini con tutte le voci, ognuna con il suo valore predefinito e una spiegazione: puoi copiarlo come MailArchiver.ini e togliere il punto e virgola solo alle righe che vuoi cambiare. Le voci principali:
*[generale] porta@porta dell'interfaccia web (predefinita 8765).
*[generale] indirizzo@127.0.0.1 = solo da questo PC; 0.0.0.0 = anche da altri PC della rete (in questo caso imposta anche password_web; utente qualsiasi).
*[generale] apri_browser@si / no.
*[generale] cartella_dati, cartella_esportazioni, cartella_temporanea@dove mettere archivio, esportazioni e file temporanei (anche su un altro disco, per esempio D:\Archivio\dati).
*[generale] deduplica@message-id (consigliato: la stessa email trovata in più posti è conservata una volta) oppure hash (solo file identici).
*[importazione] cartella1 … cartella9@cartelle da cui importare. Se sono tutte vuote compaiono la cartella importa, la tua cartella utente e i dischi del computer.
*[indicizzazione] lingue@lingue dei documenti in ordine di priorità (it,en,fr,de…), usate per l'OCR.
*[indicizzazione] ocr@si / no.
*[indicizzazione] processi@quanti allegati elaborare in parallelo (2 va bene; di più su PC potenti).
*[indicizzazione] timeout@secondi massimi per un allegato.
*[imap] escludi_cartelle@cartelle da non sincronizzare (per esempio \Trash,\Junk o nomi di cartella).
*[imap] riconnessione_minuti@minuti dopo cui sincronizzazione e pulizia rinnovano la connessione (30; 0 = mai).
*[strumenti]@percorsi dei programmi aggiuntivi (capitolo 5); vuoto = ricerca automatica.
*[microsoft] client_id@per gli account Microsoft 365 / Outlook.com (capitolo 7).
=5. Programmi aggiuntivi da scaricare
Senza programmi aggiuntivi l'archivio funziona già: importazione, sincronizzazione, ricerca nelle email e negli allegati di testo, HTML, RTF, Word/Excel/PowerPoint sia moderni (docx, xlsx, pptx) sia vecchi (doc, xls, ppt), OpenDocument, SVG, DXF, ZIP ed email allegate. Per gli altri formati servono questi programmi gratuiti:
*OCR Office@Le immagini allegate vengono mostrate anche sotto il testo delle email se il browser le supporta. Le immagini già inserite nel corpo tramite CID non sono duplicate. Tesseract indicizza anche le immagini incorporate in DOCX, XLSX, PPTX e OpenDocument. Per DOC, XLS e PPT serve anche LibreOffice. Clicca «Con OCR» per vedere le parti elaborate, 100 per pagina. Puoi selezionare «Solo Office e OpenDocument» e filtrare per tipo MIME. Ogni documento conta una volta anche se contiene più immagini. Valgono la soglia ocr_min_byte e il limite ocr_max_immagini_office nella sezione [indicizzazione]. Per gli allegati già archiviati scegli «Reindicizza solo Office e OpenDocument» in Indicizzazione. Include i documenti che hanno già testo. Sono esclusi quelli in coda, in elaborazione o oltre il limite di dimensione.
*LibreOffice@LibreOffice è facoltativo. Se disponibile, riprova automaticamente i documenti compatibili quando il lettore interno fallisce o non trova testo. Gestisce anche WPD, PUB e VSD. Lascia vuota la voce libreoffice per il rilevamento automatico e riavvia il programma.
*Poppler (PDF)@https://github.com/oschwartz10612/poppler-windows/releases – scarica Release-<versione>.zip ed estrailo in C:\MailArchiver\strumenti\poppler. Serve per il testo dei PDF e per l'OCR dei PDF scansionati.
*Tesseract (OCR)@https://github.com/UB-Mannheim/tesseract/wiki – scarica tesseract-ocr-w64-setup-<versione>.exe e installalo; durante l'installazione, in «Additional language data», seleziona Italian e le altre lingue che ti servono. In alternativa copia la cartella installata in strumenti\tesseract. Altre lingue: file .traineddata da https://github.com/tesseract-ocr/tessdata_fast, da mettere nella cartella tessdata di Tesseract.
*Ghostscript (EPS/PS)@https://ghostscript.com/releases/gsdnld.html – versione AGPL per Windows 64 bit; installala normalmente.
*PST su Linux@Il pacchetto RPM contiene già readpst. Lascia vuota la voce readpst nel file INI per usarlo. Il pacchetto DEB installa pst-utils.
*readpst (PST su Windows)@non ha un sito Windows ufficiale: si trova come pacchetto «readpst» in Cygwin (https://cygwin.com). Copia readpst.exe con le sue DLL in strumenti\readpst. In alternativa apri il PST con Outlook, trascina le email in una cartella del disco (diventano file .msg) e importa quella cartella.
Il programma trova da solo i programmi nella cartella strumenti (anche in sottocartelle) e nelle installazioni standard in C:\Program Files. Se li hai messi altrove, scrivi il percorso completo nella sezione [strumenti] dell'ini, per esempio:
>tesseract = C:\Program Files\Tesseract-OCR\tesseract.exe
>pdftotext = D:\Programmi\poppler\Library\bin\pdftotext.exe
Dopo aver aggiunto un programma riavvia MailArchiver: nella finestra nera, all'avvio, è elencato cosa è stato trovato. Gli allegati elaborati prima (rimasti senza testo) si rielaborano da «Esporta / Manutenzione → Indicizzazione → Riprova le parti senza testo». Clicca sul conteggio «senza testo» per vedere gli allegati, filtrarli per tipo MIME e aprire le email. Seleziona un tipo e premi «Riprova solo questo tipo MIME» per rielaborare tutte le pagine del filtro senza coinvolgere altri formati. Sono inclusi anche gli allegati saltati o in errore senza testo. Anche «In errore» mostra 100 parti per pagina. Il filtro MIME e il pulsante dedicato agiscono su tutte le pagine degli errori del tipo scelto. Restano esclusi i corpi dei messaggi, le firme digitali, i file vuoti o fuori dai limiti di dimensione e le parti già in coda o in lavorazione.
Disposizione consigliata:
>C:\MailArchiver\MailArchiver.exe
>C:\MailArchiver\strumenti\poppler\Library\bin\pdftotext.exe
>C:\MailArchiver\strumenti\tesseract\tesseract.exe   (oppure installato in Program Files)
>C:\MailArchiver\strumenti\readpst\readpst.exe
=6. Importare file di posta
-Copia i file (o intere cartelle) in C:\MailArchiver\importa, oppure configura le tue cartelle nella sezione [importazione] dell'ini.
-Nella pagina «Importa» scegli la cartella, entra nelle sottocartelle e premi «Importa» accanto a un file, oppure «Importa l'intera cartella corrente».
-Facoltativo: indica la cartella di destinazione nell'archivio (per esempio Clienti/Rossi); le sottocartelle del file vengono create al suo interno.
-L'avanzamento si segue nella pagina «Attività». Le email già presenti vengono riconosciute e non duplicate.
Formati: .eml .emlx .msg .mbox (anche Google Takeout, con le etichette Gmail come cartelle), .zip .tar .tgz, .pst/.ost (con readpst), cartelle intere.
*1.3.0@In Account IMAP scegli Riconcilia Gmail. Cerca in Tutti i messaggi tramite Message-ID e X-GM-MSGID. Collega gli UID solo con SHA-256 identico e copia locale verificata, senza cancellare o spostare la data di sincronizzazione. Nel riepilogo UID + indica i collegamenti verificati rispetto ai candidati. Differenze anche minime tra Takeout e Gmail lasciano il messaggio scollegato. La verifica Takeout controlla sequenza dei volumi numerati, errori di lettura e file ignorati prima di aggiornare la data. Senza un manifesto non può rilevare un ultimo volume assente. Conferma sempre la completezza.
*1.4.0@Dopo un arresto ripartono importazioni da percorso e sincronizzazioni interrotte, escluse le operazioni distruttive. Gli mbox diretti ripartono dal blocco salvato. Per cartelle e archivi compressi si rilegge il prefisso verificato senza archiviare due volte. Conserva invariata la sorgente. In Esporta scegli Verifica integrità archivio per controllare EML e allegati SHA-256 e ottenere un CSV. Durante il controllo evita modifiche. Esportando SQLite con credenziali scegli una password portabile di almeno 12 caratteri per Light 1.4 e Server 1.9. La posta resta in chiaro. Usa solo copie fidate e proteggi il file. Su Server inserisci la password nella migrazione, su Light apri la copia offline come archivio e sblocca le credenziali da Esporta. Controlla gli account prima di riattivarli.
*1.4.1@In Account IMAP, accanto a Gmail, scegli «Associa archivio Takeout esistente». Seleziona una cartella, incluse le sottocartelle, e avvia Anteprima. Vengono contati una sola volta i messaggi importati da file con X-Gmail-Labels, escluso il cestino locale. Controlla account e completezza: le intestazioni non provano a chi appartiene la posta. La data proposta è l’ultima ricezione Google meno 48 ore. Puoi correggerla in ora locale. Conferma entro un’ora per sostituire il punto di ripresa. I messaggi più vecchi saranno esclusi dalla sincronizzazione incrementale. Non vengono creati UID IMAP, scaricate email o eseguite cancellazioni. Per account diversi usa cartelle separate. Se hai una sincronizzazione attiva attendi che finisca.
*1.4.2@OCR delle immagini. I TIFF classici con blocchi di dati troncati vengono segnalati in errore e la coda prosegue. Il limite per ciascuna immagine, anche nei documenti Office, è di 30 secondi e comprende il secondo passaggio linguistico. Puoi regolarlo in [indicizzazione] con ocr_timeout_immagine = 30 (1–3600 secondi). Per immagini molto grandi o TIFF multipagina aumenta il limite. Gli originali restano invariati. In Windows le attese per i processi esterni sono limitate anche se un altro processo mantiene aperto il canale di uscita.
*1.4.3@Sincronizzazione IMAP. Quando lasci il campo data, se manca l’ora, Da assume 00:00:00 e Fino a assume 23:59:59 nel fuso del browser. Gli orari espliciti vengono mantenuti. Gli estremi sono inclusivi al secondo. Un campo data e ora interamente vuoto lascia aperto quel lato dell’intervallo.
*1.5.0@Anteprima PDF e Office con download originale. Deposito IMAP con STARTTLS opzionale e filtri in blocco, manuali o automatici. Importazione in streaming di tar.bz2, tbz2 e tar.xz. Apache Tika come parser facoltativo e decodifica isolata delle immagini con ImageMagick. Per le anteprime Office serve LibreOffice. Per Tika servono Java e il JAR completo.
*Google Takeout e Gmail@Per un export completo seleziona in Importa il relativo account Gmail e conferma la completezza. Importa tutti i volumi insieme da una cartella. Specifica quando hai avviato l’esportazione. Senza data, il programma cerca la ricezione Google più recente e arretra di 48 ore. Verifica il log. La sincronizzazione incrementale include un’altra ora di margine. Per recuperare messaggi più vecchi usa Tutto. Non associare export parziali.
+Thunderbird (mbox e Maildir)
Il formato viene riconosciuto automaticamente per ogni casella. Se Inbox è un file viene letto come mbox. Se è una cartella Maildir vengono letti i singoli messaggi in cur e new, senza importare tmp né creare cartelle tecniche. Puoi scegliere anche Inbox.msf in entrambi i casi.
In Attività trovi il numero di indici senza posta locale e di messaggi saltati perché già contrassegnati come eliminati.
Chiudi Thunderbird e copia la cartella dell’account da Mail o ImapMail. Importa la cartella intera per conservare la gerarchia .sbd, oppure scegli Inbox o Inbox.msf per una sola casella. L’indice .msf richiede il file dei messaggi accanto. Per IMAP scarica prima le email per l’uso offline. I messaggi disponibili solo sul server non sono nella copia.
=7. Account IMAP (Gmail, Microsoft 365, altri)
Nella pagina «Account IMAP» aggiungi l'account e premi «Prova» per verificare la connessione, poi «Sincronizza». Si possono scaricare tutte le email o solo un intervallo di date; le sincronizzazioni successive scaricano solo le email nuove.
*Gmail@abilita la verifica in due passaggi e crea una «password per le app» su https://myaccount.google.com/apppasswords; usala come password. Le etichette Gmail diventano cartelle dell'archivio.
*Microsoft 365 / Outlook.com@Nella pagina Account IMAP scegli Microsoft 365 e premi «Autorizza Microsoft». Il profilo predefinito usa l’ID pubblico di Thunderbird e https://localhost. Il tenant predefinito è organizations. Per gli account personali imposta tenant = common. Dopo l’accesso, anche se la pagina locale non si apre, copia l’indirizzo completo di ritorno nella finestra di Mail Archiver e premi Completa. Non condividere il codice. Per registrare un’app propria vedi README.md.
*Pausa delle attività e importazione TGZ@In Attività usa Pausa e Riprendi su importazioni e sincronizzazioni IMAP in corso. Attendi lo stato In pausa. Può essere necessario completare il blocco corrente o la conversione esterna. Lascia aperto il programma. La pausa occupa un esecutore. Annulla interrompe il lavoro al primo punto sicuro. I messaggi già archiviati rimangono nel database. TAR, TAR.GZ e TGZ vengono letti in sequenza. Gli mbox vengono importati un messaggio alla volta. EML, EMLX, MSG, Maildir ed etichette Takeout sono letti direttamente. La percentuale segue i byte letti dal file di origine. La memoria dipende dal messaggio più grande. Non viene scritta una copia della casella estratta. PST, OST, ZIP e archivi annidati possono richiedere spazio temporaneo. In caso di errore i messaggi già registrati restano in archivio. Ripeti l’importazione per saltare i duplicati. Durante l’importazione TAR, Attività mostra i MB/s letti (compressi per i TGZ), le email elaborate al secondo inclusi i duplicati e il tempo residuo stimato. La stima esclude l’indicizzazione degli allegati.
*Indirizzi@Tutti riunisce mittenti e destinatari. Conta una sola volta una stessa email anche quando un indirizzo compare in entrambi i ruoli. Il clic imposta Email esatta. Seleziona un indirizzo per cercare quella casella esatta. I destinatari comprendono A, CC e CCN. Raggruppa per dominio è indipendente per ciascuna scheda. Ogni email conta una volta per dominio anche con più destinatari. Clicca un dominio per cercarlo nel ruolo scelto. I sottodomini restano separati. La freccia mostra gli indirizzi con i conteggi, 50 per pagina. Clicca su un indirizzo per cercarne le email. Una stessa email può comparire nei conteggi di più indirizzi del dominio. Esporta CSV del dominio scarica tutti gli indirizzi del dominio aperto con i conteggi della scheda attiva, anche oltre la prima pagina. Ogni messaggio conta una volta per ruolo e indirizzo, escluso il cestino locale. SQLite costruisce il primo indice in background e riprende al riavvio. I conteggi sono parziali fino al completamento. Le importazioni e le eliminazioni aggiornano i conteggi automaticamente. Clicca Indirizzo o Email per ordinare e clicca di nuovo per invertire. Esporta CSV scarica tutte le pagine della ricerca nella scheda scelta, con conteggi e ordinamento correnti (UTF-8, separatore virgola). Attendi la fine dell’indicizzazione per avere conteggi completi. Un apostrofo protegge gli indirizzi che iniziano con un carattere di formula per fogli di calcolo.
*Rilevamento IMAP@In Account IMAP inserisci l’indirizzo email, lascia vuoto Server e premi Rileva impostazioni IMAP. Il programma cerca prima fra i provider integrati, poi nei file Autoconfig HTTPS del dominio e nel catalogo Thunderbird ISPDB. Se necessario consulta i record DNS SRV e usa i record MX per riconoscere alcuni provider, poi verifica imap.dominio e mail.dominio. Le ricerche esterne ricevono il dominio, senza indirizzo completo o password. Se specifichi un server, controlla direttamente le porte 993 e 143. Verifica la fonte e il nome del server prima di scegliere una proposta. Dopo il salvataggio premi Prova.
*Pulizia IMAP@Disattivata per impostazione iniziale. Scegli le sincronizzazioni manuali, automatiche o entrambe e una soglia in giorni (90 suggeriti). Dopo una sincronizzazione riuscita, prima dei filtri, controlla i messaggi archiviati nelle cartelle sincronizzate anche fuori intervallo. Usa la data di ricezione sul server, riscarica i candidati e confronta lo SHA-256 con la copia locale integra. La scelta predefinita sposta nel cestino e richiede MOVE e un cestino riconoscibile. L’eliminazione definitiva è irreversibile, avviene senza ulteriori conferme e richiede UIDPLUS. Su Gmail servono anche MOVE e una seconda verifica nel cestino. Se questa verifica fallisce, il messaggio resta nel cestino. La pulizia conserva le copie locali. I filtri possono cancellarle e il provider può svuotare il cestino.
*Filtri senza conferma@In Account IMAP abilita la sincronizzazione automatica e seleziona Applica automaticamente i filtri in blocco a fine sincronizzazione. La casella è disattivata per impostazione predefinita. Il programma applica le regole attive solo alle nuove email della singola sincronizzazione programmata. Se necessario attende l’indicizzazione. Ogni azione di esportazione produce un file per filtro. Anche le eliminazioni locali e sul server vengono eseguite senza anteprima o conferma. Le attività già in attesa, le sincronizzazioni manuali e le importazioni da file mantengono la conferma.
*Connessione e accesso@Preferisci SSL/TLS o STARTTLS con verifica del certificato. STARTTLS interrompe la connessione se il server rifiuta la cifratura. Con Nessuna, email e password normale viaggiano in chiaro. Puoi usare la password normale o per app, OAuth2 Microsoft, SCRAM-SHA-256 con credenziali ASCII oppure un certificato client TLS con SASL EXTERNAL se supportato dal server. Indica il percorso del file .p12 o .pfx sul computer che esegue il programma e la sua password nel campo Password. Conserva il file separatamente dal backup. NTLM e Kerberos/GSSAPI non sono disponibili.
*Controllo periodico@Attiva la sincronizzazione automatica per ciascun account, imposta da 1 a 10080 minuti e scegli Dall’ultima sincronizzazione (predefinito), Tutto, Ultime 24 ore, Ultimi 7 giorni o Ultimi 30 giorni. Il programma deve restare aperto. Il primo controllo parte dopo l’intervallo scelto. Dall’ultima sincronizzazione importa tutto se manca una data precedente, poi usa un’ora di margine e ignora i duplicati. Un controllo in coda o in corso impedisce di avviarne un altro per lo stesso account. Un controllo automatico senza novità né errori non resta nell’elenco.
*Date e fusi orari@L’header Date originale resta nel messaggio. L’archivio memorizza l’istante in UTC e visualizza le email nel fuso del sistema che esegue il programma. Lo stesso fuso vale per la ricerca per data. Un fuso mancante o sconosciuto è interpretato come UTC. La sincronizzazione usa la ricezione IMAP (INTERNALDATE). Gli orari inseriti a mano partono dal fuso del browser. Le finestre mobili durano 24, 168 o 720 ore.
Su Windows le credenziali sono protette da DPAPI e legate all’utente. Se sposti l'archivio su un altro PC o utente, reinserisci le password degli account.
Dalla stessa pagina puoi eliminare dal server le email già archiviate (prima una simulazione, poi la conferma). Il programma elimina solo le email che riesce a ricostruire identiche dall'archivio.
+Server IMAP di deposito
Serve a portare nell'archivio email che hai nel client di posta (Thunderbird, Outlook), semplicemente trascinandole. Nella pagina «Importa» spunta «Attiva il server IMAP di deposito»: sotto compaiono i dati da usare. Nel client di posta aggiungi un nuovo account IMAP con server 127.0.0.1, porta 1143, nessuna crittografia (password normale), utente e password indicati nella pagina; per l'invio indica un server qualsiasi, non viene usato.
Le cartelle di questo account appaiono sempre vuote. Copia o sposta le email in INBOX o in cartelle che crei: vengono archiviate identiche nella cartella «IMAP/<nome cartella>» e il client riceve la conferma solo dopo il salvataggio, quindi anche uno «sposta» non perde messaggi.
[imap_deposito]
Per il deposito usa certificato e chiave con la catena PEM e la chiave privata PEM senza passphrase. Limita la lettura della chiave all’utente del programma. Riavvia e seleziona STARTTLS nel client. Con un solo percorso o dati non validi il servizio non parte. Senza entrambi i percorsi resta in chiaro, da usare solo su localhost.

Con filtri attivi, le nuove email del deposito vengono raggruppate in Attività per l’anteprima e la conferma. In Importa puoi attivare l’esecuzione automatica per i nuovi depositi. Il controllo periodico avvia il blocco dopo almeno 15 secondi senza nuovi arrivi. Anche le eliminazioni configurate saranno automatiche.
+Anteprime e indicizzazione
Per PDF e documenti Office scegli Anteprima o Scarica originale. Per Office installa LibreOffice. Sono supportati anche .tar.bz2, .tbz2 e .tar.xz. ImageMagick isola la decodifica delle immagini prima dell’OCR. Per altri formati è facoltativo Tika App con Java 17. Configura libreoffice, magick, tika e java in [strumenti].
=8. Cercare
Accanto all’icona del tema scegli IT o EN per forzare la lingua. Auto segue la lingua del browser. Italiano se la prima lingua è italiano, inglese negli altri casi. Ricarica dopo una modifica.
Choose IT or EN next to the theme icon. Auto follows your preferred browser language. Italian is used for Italian locales and English for all others. Reload after changing your preference.
Dall’icona circolare del tema puoi scegliere Automatico (segue il sistema), Chiaro o Scuro. Il browser ricorda la scelta per questo indirizzo.
Nei campi Cerca ovunque e Testo clicca su ⓘ per gli esempi. Testo cerca solo nel corpo.
*scontrino & pagamento@servono entrambe le parole, anche in campi diversi in Cerca ovunque.
*scontrino | pagamento@basta una delle due.
*(scappato & (cavallo | cane))@scappato insieme ad almeno uno dei due animali. Senza parentesi & precede |.
Attiva Regex per usare espressioni regolari RE2 nel singolo campo. Ad esempio scontrino [0-9]+ trova Scontrino 123. In questa modalità & è letterale. Le maiuscole sono ignorate, gli accenti contano. Su archivi grandi limita prima le date. I filtri salvano entrambe le opzioni.
Nella casella di ricerca scrivi parole qualsiasi: vengono cercate in oggetto, mittente, destinatari, testo e allegati. Le maiuscole e gli accenti non contano.
*"frase esatta"@tra virgolette.
*-parola@esclude le email che la contengono.
*parola1 or parola2@almeno una delle due.
La ricerca avanzata permette condizioni per campo (Da, A, CC, Oggetto, Testo, Allegati, Cartella) collegate con E / O, anche «non contiene», più intervallo di date e «solo con allegati». Da una ricerca avanzata puoi creare un filtro.
=9. Cartelle, filtri, cestino
*Cartelle@crea, rinomina e sposta le cartelle virtuali (anche trascinandole); assegna le email selezionate a una cartella.
*Anteprima filtri@In Attività premi Applica filtri. Se serve, attendi l’indicizzazione. L’anteprima conta ogni nuova email nel primo filtro attivo corrispondente, comprese le eccezioni senza azioni. Controlla l’elenco, le quantità e le azioni in ordine. Conferma e applica avvia la coda, incluse eventuali eliminazioni. Annulla lascia l’attività in attesa. Se regole o corrispondenze cambiano, riapri l’anteprima.
*Filtri@Di norma, quando una sincronizzazione IMAP o un’importazione di file o cartelle aggiunge email e almeno un filtro attivo ha azioni, l’attività resta in attesa anche dopo un riavvio. In Attività scegli Applica filtri per usare le regole attive al momento della conferma solo sulle nuove email di quella attività, escludendo i duplicati. Vale il primo filtro corrispondente in ordine di priorità, anche senza azioni. Le ricerche sul contenuto attendono l’indicizzazione. Ogni azione di esportazione produce un file per filtro e attività, disponibile in Esporta / Manutenzione. La stessa attività passa a completata alla fine delle azioni. Concludi senza filtri conserva le email senza eseguire azioni. Il deposito IMAP resta automatico. Applica adesso nella pagina Filtri cerca invece in tutto l’archivio.
*Cestino locale@«Elimina → solo dati» toglie corpo e allegati ma tiene i dati per riconoscere l'email e non riscaricarla; «completa» la cancella del tutto.
*Compatta database@(Esporta / Manutenzione) restituisce a Windows lo spazio liberato dopo molte eliminazioni.
=10. Esportare e fare il backup
*Selezione@Per le email selezionate, tutti i risultati e le azioni dei filtri puoi scegliere un unico .mbox, un .mbox.gz compresso, EML divisi per cartella in uno ZIP o un mbox per cartella in uno ZIP. SQLite è disponibile solo per l’intero archivio.
*Intero archivio@«Esporta l'intero archivio» usa SQLite come formato predefinito e crea in esportazioni un file mailarchive-<data>.sqlite: una copia completa e coerente fatta anche mentre il programma è in uso.
*Altri formati@Scegli EML divisi in cartelle o un mbox per cartella per scaricare uno ZIP con la gerarchia originale. Ogni messaggio compare in tutte le cartelle assegnate. Il mbox unico, anche compresso con gzip, contiene ogni messaggio una volta sola. Questi quattro formati escludono il cestino locale privo di contenuto, gli indici dei testi e i risultati OCR di immagini e PDF. Alla reimportazione servirà ripetere l’indicizzazione. Per il backup completo scegli SQLite.
*Credenziali@Per impostazione predefinita il backup SQLite esclude password e token OAuth. Dopo il ripristino dovrai reinserire le password e autorizzare nuovamente gli account OAuth. Per salvare anche le credenziali cifrate seleziona Includi credenziali degli account prima di ciascuna esportazione. Su Windows sono legate al profilo utente. Su Linux e macOS conserva separatamente dati/credentials.key. Email, allegati e impostazioni degli account restano leggibili. Senza credenziali serve temporaneamente spazio nella cartella dati per una copia del database.
*Backup@salva regolarmente la cartella dati (a programma chiuso) oppure le copie .sqlite create con l'esportazione.
*Ripristino@chiudi il programma, rinomina il file esportato in archivio.sqlite e mettilo al posto di dati\archivio.sqlite (cancella anche archivio.sqlite-wal e archivio.sqlite-shm se ci sono), poi riavvia.
=11. Problemi frequenti
*Il browser dice che la pagina non è raggiungibile@controlla che la finestra nera sia aperta; se la porta 8765 è occupata cambia «porta» nell'ini.
*I PDF non vengono trovati per contenuto@manca Poppler: vedi capitolo 5 e poi Reindicizza.
*Le immagini/scansioni non vengono lette@manca Tesseract o la lingua (.traineddata); controlla anche «ocr = si».
*Errori di indicizzazione@la pagina Esporta / Manutenzione mostra gli allegati non leggibili con il motivo (protetti da password, danneggiati, programma mancante). «Riprova quelli in errore» li rielabora.
*Gmail o Microsoft rifiutano l'accesso@per Gmail usa una password per le app; per Microsoft serve l'autorizzazione OAuth del capitolo 7.
*Dettagli@il registro completo è in dati\mailarchiver.log; il dettaglio di ogni attività si apre dalla pagina «Attività».
"""

def esc(s):
    o = []
    for ch in s:
        c = ord(ch)
        if ch in '\\{}': o.append('\\' + ch)
        elif c < 128: o.append(ch)
        else:
            if c > 32767: c -= 65536
            o.append('\\u%d?' % c)
    return ''.join(o)

hdr = (r"{\rtf1\ansi\ansicpg1252\deff0\deflang1040{\fonttbl{\f0\fswiss\fcharset0 Calibri;}{\f1\fmodern\fcharset0 Consolas;}}"
       r"{\colortbl;\red138\green74\blue31;\red90\green90\blue90;}"
       r"\paperw11906\paperh16838\margl1418\margr1418\margt1418\margb1418\f0\fs22" "\n")
if "--en" in sys.argv[2:]:
    DOC = Path(__file__).with_name("manual.en.txt").read_text(encoding="utf-8")
    hdr = hdr.replace(r"\deflang1040", r"\deflang1033")
body = []
n = 0
DOC=DOC.replace("@VERSION@",open("VERSION").read().strip())
for line in DOC.strip('\n').split('\n'):
    if not line.strip(): continue
    t, rest = line[0], line[1:]
    if t == '#':
        body.append(r"\pard\sa120\qc\b\fs40\cf1 " + esc(rest) + r"\b0\fs22\cf0\par")
    elif t == '!':
        body.append(r"\pard\sa360\qc\i\cf2 " + esc(rest) + r"\i0\cf0\par")
    elif t == '=':
        body.append(r"\pard\keepn\sb300\sa120\b\fs28\cf1 " + esc(rest) + r"\b0\fs22\cf0\par")
        n = 0
    elif t == '+':
        body.append(r"\pard\keepn\sb180\sa80\b " + esc(rest) + r"\b0\par")
    elif t == '-':
        n += 1
        body.append(r"\pard\fi-360\li720\sa80 " + str(n) + r".\tab " + esc(rest) + r"\par")
    elif t == '*':
        k, v = rest.split('@', 1)
        body.append(r"\pard\fi-360\li720\sa80 \u8226?\tab \b " + esc(k) + r"\b0 : " + esc(v) + r"\par")
    elif t == '>':
        body.append(r"\pard\li720\sa0\f1\fs19 " + esc(rest) + r"\f0\fs22\par")
    else:
        body.append(r"\pard\sa120 " + esc(line) + r"\par")
open(out, 'w', encoding='ascii').write(hdr + "\n".join(body) + "\n}")

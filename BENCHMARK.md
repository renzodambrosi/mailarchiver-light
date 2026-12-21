# Light · Prove di carico / Load tests

## Metodo / Method

Linux x86_64, 12 CPU logiche, 15 GiB RAM. Due importazioni attive sullo stesso host (Light e Server). Messaggi sintetici con ID e mittente univoci, 100 domini, corpo breve, un destinatario comune, 10% con oggetto invoice. Nessun allegato o OCR. Le dimensioni sono cumulative. Il cronometro parte alla richiesta di importazione del file locale e termina alla prima osservazione del completamento (polling 5 s). I tempi comprendono la contesa per le risorse.

Linux x86_64, 12 logical CPUs, 15 GiB RAM. Light and Server ran concurrently. Each message has a unique ID and sender, one of 100 domains, a common recipient and short text. One in ten subjects is invoice. No attachments or OCR. Counts are cumulative. Times include contention and polling (5 s), from the local import request until completion is detected.

| Totale / total | Nuovi / new | Durata lotto / batch (s) | VmHWM MiB |
|---:|---:|---:|---:|
|100,000|100,000|65.03|108.5|
|500,000|400,000|365.10|253.0|
|1,000,000|500,000|530.25|300.3|

## API · 1,000,000

Light 1.7.0. Tre richieste per prova, prima pagina con conteggio per le ricerche. / Three requests per test, first page including result count for search.

| Richiesta / request | Mediana / median ms |
|---|---:|
|invoice|1,523.70|
|report & (invoice &#124; missing)|2,408.95|
|Regex invo[i]ce|17,204.29|
|Mittenti / senders, first 50|0.63|
|d33.test, first 50|0.52|

100,000 email assegnate con un filtro in 21.07 s. Esportazione MBOX completa in 143.24 s (195,788,890 byte). Il processo usato per ricerca, filtro ed esportazione ha raggiunto 2,546 MiB RSS, incluse pagine SQLite mappate da più connessioni. Ripetendo il solo export con 1.7.1 in un processo nuovo, 138.09 s e circa 592 MiB RSS massimi osservati. Le pagine condivise possono essere contate più volte. La regex resta costosa.

The filter assigned 100,000 messages in 21.07 s. Full MBOX export took 143.24 s (195,788,890 bytes). The combined search/filter/export process reached 2,546 MiB RSS including mapped SQLite pages across connections. A fresh export-only run on 1.7.1 took 138.09 s with about 592 MiB peak observed RSS. Shared pages can be counted more than once. Regex search remains expensive.

## 1.7.1 · Indice / Index

500,000 indirizzi con uguale frequenza, primi 101 in ordine crescente, mediana di sette esecuzioni SQL. L’indice by_frequency_asc evita l’ordinamento temporaneo. Da 210.36 a 0.053 ms. Su un milione di mittenti il tempo mediano API per la prima pagina crescente è stato 0.949 ms.

500,000 equal-frequency addresses, first 101 in ascending order, median of seven SQL runs. The by_frequency_asc index avoids a temporary sort. From 210.36 to 0.053 ms. Across one million senders the ascending first page API median was 0.949 ms.

## Riproduzione / Reproduction

Da root del repository Linux, dopo la compilazione. Usare un percorso nuovo. Il test crea un profilo e conserva i risultati. La procedura ripete le ricerche anche ai due traguardi intermedi e mantiene aperto il processo, quindi i tempi possono variare.

From the Linux repository root after compilation. Use a new directory. The test retains the generated profile and outputs. The script also measures the two intermediate milestones and keeps the process running, so timings can vary.

```sh
python3 tools/load_test.py /tmp/ma-synthetic 100000 500000 1000000
python3 tools/bench_index.py
```

Guasti / Faults · tools/test_faults.py richiede un container Linux isolato con Python, binario Linux, dipendenze runtime e tmpfs dedicato di 512 KiB su /tiny. Usa SIGKILL durante l’acquisizione e un endpoint IMAP locale chiuso. L’export su disco pieno è fallito senza pubblicare un MBOX parziale. Tutti i 5.000 hash verificati.

Run tools/test_faults.py build/linux/MailArchiver only in an isolated Linux container with Python, runtime dependencies and a dedicated 512 KiB tmpfs on /tiny. SIGKILL during ingestion and an unavailable local IMAP endpoint simulate faults. The full-volume export failed without publishing a partial MBOX. All 5,000 hashes verified. Process termination does not simulate loss of hardware write caches.

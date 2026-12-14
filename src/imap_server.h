// Server IMAP "di deposito": si aggiunge al client di posta come un normale account; mostra INBOX e le
// cartelle create dal client, sempre vuote. Copiando o spostando email su queste cartelle il client esegue
// APPEND: il messaggio viene archiviato byte per byte e il server risponde OK solo dopo il salvataggio,
// quindi uno "sposta" non può perdere messaggi. La cartella IMAP diventa la cartella "IMAP/<nome>".
#pragma once
#include <string>

namespace imap_server {

void start_supervisor();          // thread che accende/spegne il server secondo l'impostazione salvata
bool is_enabled();
void set_enabled(bool on);
bool is_running();
std::string user();
std::string password();           // dall'ini oppure generata al primo avvio (salvata nel database)
std::string utf7_encode(const std::string& utf8);

}  // namespace imap_server

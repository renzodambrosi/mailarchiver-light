// Interfaccia web (pagine incorporate nell'exe) e API JSON.
#pragma once
#include <functional>

namespace web {
// Blocca finché il server è attivo. on_ready viene chiamata quando la porta è in ascolto.
bool run(const std::function<void()>& on_ready);
void stop();
}

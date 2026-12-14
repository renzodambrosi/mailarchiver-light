// Testo dai formati Office binari 97-2003 (Word .doc, Excel .xls, PowerPoint .ppt) senza programmi esterni.
#pragma once
#include <string>

namespace oldoffice {

// Riconosce il tipo dal contenuto del file OLE: "doc", "xls", "ppt" oppure "" se non è uno di questi.
std::string detect(const std::string& data);
// Estrae il testo; lancia std::runtime_error se il file è protetto da password o danneggiato.
std::string extract(const std::string& data, const std::string& kind);

}  // namespace oldoffice

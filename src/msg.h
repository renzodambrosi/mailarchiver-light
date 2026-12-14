// Outlook .msg (OLE Compound File + proprietà MAPI) -> EML (RFC 5322)
#pragma once
#include <string>

namespace msg {
std::string to_eml(const std::string& data);   // lancia std::runtime_error se il file non è un .msg valido
}

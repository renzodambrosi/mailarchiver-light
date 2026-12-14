// Analisi MIME (RFC 5322/2045/2047/2231) per posizioni nel messaggio originale: nessuna copia, nessuna modifica.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mime {

struct Header {
    std::string name;   // come nel messaggio
    std::string value;  // valore grezzo, righe ripiegate unite
};

struct Part {
    enum Kind { Leaf, Multipart, Message };
    Kind kind = Leaf;
    std::string path;               // "" = radice, "1", "1.2", ...
    size_t start = 0, end = 0;      // intervallo del nodo nel messaggio
    size_t body_start = 0, body_end = 0;
    std::vector<Header> headers;
    std::string content_type = "text/plain";
    std::string charset, filename, disposition, content_id, cte, boundary, content_location;
    std::vector<Part> children;

    bool is_attachment() const { return kind == Leaf && (!filename.empty() || disposition == "attachment"); }
    std::string maintype() const { return content_type.substr(0, content_type.find('/')); }
    const std::string* header(std::string_view name) const;          // primo con quel nome
    std::vector<const std::string*> header_all(std::string_view name) const;
    template <class F>
    void walk(F&& f) const { f(*this); for (auto& c : children) c.walk(f); }
};

// Analizza l'intero messaggio (raw deve restare valido finché si usa il risultato)
Part parse(std::string_view raw);
// Solo le intestazioni (per esempio di un'email nel cestino locale)
std::vector<Header> parse_headers(std::string_view header_block);

// Decodifica
std::string decode_body(std::string_view body, const std::string& cte);
std::string part_bytes(std::string_view raw, const Part& p);        // corpo decodificato
std::string part_text(std::string_view raw, const Part& p);         // testo UTF-8 (charset)
std::string hdecode(std::string_view value);                        // RFC 2047 + byte grezzi -> UTF-8

// Parametri di intestazione strutturata (Content-Type, Content-Disposition), con RFC 2231
std::string header_main_value(std::string_view v);
std::map<std::string, std::string> header_params(std::string_view v);

// Indirizzi: "Nome <a@b>, c@d" -> [(nome, indirizzo)]
std::vector<std::pair<std::string, std::string>> parse_addresses(std::string_view raw_value);
std::string fmt_addrs(const std::vector<const std::string*>& values);
std::string normalize_msgid(const std::string* v);

// Corpo dell'email: prima parte text/plain e text/html non allegate (escluse le email inoltrate)
std::pair<const Part*, const Part*> body_parts(const Part& root);
std::string body_text(std::string_view raw, const Part& root);

// Foglie base64 "compattabili": il contenuto decodificato, ricodificato con le stesse righe,
// riproduce esattamente i byte originali.
struct Compact {
    int line_len = 0;
    std::string eol, suffix;
};
bool compact_b64(std::string_view body, std::string& decoded, Compact& c);
std::string expand_b64(std::string_view decoded, const Compact& c);

}  // namespace mime

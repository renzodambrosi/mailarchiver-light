// Funzioni di utilità: stringhe, codifiche, hash, tempo, file.
#pragma once
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace util {

// ---- stringhe
std::string lower(std::string_view s);
std::string trim(std::string_view s);
bool istarts(std::string_view s, std::string_view prefix);
bool iends(std::string_view s, std::string_view suffix);
bool iequals(std::string_view a, std::string_view b);
std::vector<std::string> split(std::string_view s, char sep);
std::string replace_all(std::string s, std::string_view from, std::string_view to);
std::string join(const std::vector<std::string>& v, std::string_view sep);
std::string collapse_ws(std::string_view s);          // spazi multipli -> uno
std::string truncate_utf8(const std::string& s, size_t max_bytes);
std::string sanitize_utf8(std::string_view s);          // sostituisce sequenze non valide
bool valid_utf8(std::string_view s);
std::string strip_nul(std::string s);

// ---- codifiche
std::string b64_encode(std::string_view data);
std::string b64_decode(std::string_view data);           // tollerante: ignora caratteri estranei
std::string qp_decode(std::string_view data, bool header = false);
std::string uu_decode(std::string_view data);
std::string hex(const unsigned char* p, size_t n);
std::string url_decode(std::string_view s);
std::string url_encode(std::string_view s);

// Conversione da un set di caratteri (nome MIME) a UTF-8. Se il nome è sconosciuto o i byte non sono validi
// prova utf-8 e poi windows-1252.
std::string to_utf8(std::string_view data, std::string_view charset);

// ---- hash
std::string sha256_hex(std::string_view data);

// ---- HTML
std::string html_to_text(std::string_view html);
std::string html_escape(std::string_view s);
std::string decode_entities(std::string_view s);

// ---- tempo (epoch UTC in secondi)
int64_t now();
int64_t days_from_civil(int64_t y, unsigned m, unsigned d);
// Data RFC 2822 ("Mon, 10 Mar 2025 10:00:00 +0100" e varianti). false se non riconosciuta.
bool parse_rfc2822_date(std::string_view s, int64_t& out);
// "YYYY-MM-DD HH:MM[:SS]" nell'ora locale di Windows
std::string fmt_local(int64_t t, bool seconds = false);
std::string fmt_iso_utc(int64_t t);                       // 2025-03-10T09:00:00Z
bool parse_iso(std::string_view s, int64_t& out);        // ISO 8601 con Z/offset o data sola (ora locale)
int64_t local_midnight(int y, int m, int d);              // mezzanotte locale -> epoch

// ---- file (percorsi UTF-8)
fs::path u8path(const std::string& s);
std::string path_u8(const fs::path& p);
bool read_file(const fs::path& p, std::string& out);
bool write_file(const fs::path& p, std::string_view data);
std::string safe_filename(std::string_view s, size_t max_len = 80);

// ---- compressione (deflate zlib, miniz)
std::string deflate(std::string_view data, int level = 6);
bool inflate(std::string_view data, std::string& out);

// ---- Windows
std::wstring widen(std::string_view s);
std::string narrow(std::wstring_view s);
std::string dpapi_protect(std::string_view plain);       // base64 del blob DPAPI (utente corrente)
std::string dpapi_unprotect(std::string_view b64);
fs::path exe_dir();

// Esegue un programma esterno senza finestra. Ritorna il codice di uscita, -1 se non avviato,
// -2 se interrotto per tempo scaduto. stdout (e stderr) finiscono in out (max max_out byte).
int run_process(const std::vector<std::string>& args, std::string& out, int timeout_sec,
                size_t max_out = 64 * 1024 * 1024, const fs::path& cwd = {});
int run_process(const std::vector<std::string>& args, std::string& out, int timeout_sec,
                size_t max_out,const fs::path& cwd,const std::function<bool()>& stop);

// Cartella temporanea univoca (cancellata dal distruttore)
struct TempDir {
    fs::path path;
    explicit TempDir(const fs::path& base);
    ~TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

}  // namespace util

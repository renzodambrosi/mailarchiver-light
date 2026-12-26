#include "platform.h"
#include "config.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>

#include "log.h"

Settings settings;

std::string iso_to_tess(const std::string& iso) {
    static const std::map<std::string, std::string> M = {
        {"it", "ita"}, {"en", "eng"}, {"fr", "fra"}, {"de", "deu"}, {"es", "spa"}, {"pt", "por"}, {"nl", "nld"},
        {"ro", "ron"}, {"pl", "pol"}, {"cs", "ces"}, {"sv", "swe"}, {"da", "dan"}, {"no", "nor"}, {"fi", "fin"},
        {"hu", "hun"}, {"hr", "hrv"}, {"sl", "slv"}, {"el", "ell"}, {"ru", "rus"}, {"tr", "tur"}};
    auto it = M.find(iso);
    return it == M.end() ? "" : it->second;
}

static const char* DEFAULT_INI = R"INI(; ============================================================================
; Mail Archiver Light - configurazione
; Le righe che iniziano con ; sono commenti. I percorsi relativi partono dalla
; cartella del programma. Dopo una modifica riavvia il programma.
; ============================================================================

[generale]
; porta dell'interfaccia web (http://127.0.0.1:porta)
porta = 8765
; indirizzo di ascolto: 127.0.0.1 = solo da questo computer
indirizzo = 127.0.0.1
; apre il browser all'avvio (si / no)
apri_browser = si
; password dell'interfaccia web (facoltativa; consigliata se indirizzo non è 127.0.0.1)
password_web =
; database e contenuti dell'archivio
cartella_dati = dati
; file creati da "Esporta"
cartella_esportazioni = esportazioni
; spazio temporaneo (estrazione zip, conversioni): deve avere spazio libero
cartella_temporanea = temp
; duplicati: message-id (stesso Message-ID e mittente = stessa email) oppure hash (solo byte identici)
deduplica = message-id

[importazione]
; cartelle da cui si può importare (EML, mbox, MSG, PST, zip, cartelle intere)
; Linux e macOS: esempio /home/utente/Posta. Se vuoto si usa importa.
; cartella1 = C:\Posta\Esportazioni
; cartella2 = D:\Backup email
cartella1 =
cartella2 =
cartella3 =
cartella4 =

[indicizzazione]
; lingue dei documenti, in ordine di priorità (codici ISO: it, en, fr, de, es, pt, nl ...)
; servono anche i relativi file .traineddata di Tesseract
lingue = it,en,fr,de
; riconoscimento del testo nelle immagini e nei PDF scansionati (si / no)
ocr = si
; quanti allegati indicizzare in parallelo
processi = 2
; tempo massimo per allegato, in secondi
timeout = 600
; Limite OCR per immagine in secondi, incluso il secondo passaggio linguistico (1-3600)
ocr_timeout_immagine = 30
; immagini più piccole di così (byte) non passano dall'OCR (loghi, icone)
ocr_min_byte = 15000
ocr_max_pagine_pdf = 100
; Immagini incorporate per documento Office, 0 disattiva
ocr_max_immagini_office = 100
ocr_dpi = 300
; se un PDF ha meno caratteri per pagina di così viene considerato scansionato (OCR)
pdf_min_caratteri_pagina = 40

[imap]
; cartelle da non sincronizzare (attributi speciali o nomi), separate da virgola
escludi_cartelle = \Trash,\Junk
; minuti dopo cui sincronizzazione e pulizia rinnovano la connessione, 0 = mai
riconnessione_minuti = 30

[imap_deposito]
; PEM: per richiedere STARTTLS impostare entrambi i percorsi
certificato =
chiave =
; IMAPS / TLS, 0 = off
porta_tls = 0
; Server IMAP "di deposito": si accende dalla pagina Importa. Nel client di posta (Thunderbird, Outlook)
; aggiungi un account IMAP con server 127.0.0.1, questa porta, STARTTLS se configurato, utente e password
; mostrati nella pagina Importa. Le email copiate o spostate nelle sue cartelle vengono archiviate.
porta = 1143
; 127.0.0.1 = solo da questo computer (consigliato: la connessione non è cifrata)
indirizzo = 127.0.0.1
utente = archivio
; vuoto = password generata al primo avvio (la vedi nella pagina Importa)
password =

[strumenti]
; Tika App opzionale (JAR) e runtime Java. ImageMagick isola la decodifica prima di Tesseract.
tika =
; Tika HTTP 127.0.0.1, 0 = off
tika_porta = 0
; docker / podman
office_container =
java =
magick =
; Programmi esterni. Se lasci vuoto vengono cercati nella cartella "strumenti"
; accanto all'exe e nei percorsi di installazione standard.
cartella = strumenti
; tesseract = C:\Program Files\Tesseract-OCR\tesseract.exe
tesseract =
; cartella con i file .traineddata (vuoto = quella di Tesseract)
tessdata =
; pdftotext = C:\MailArchiver\strumenti\poppler\Library\bin\pdftotext.exe
pdftotext =
pdftoppm =
; ghostscript = C:\Program Files\gs\gs10.05.1\bin\gswin64c.exe
ghostscript =
; facoltativo, riprova i documenti compatibili in caso di errore o testo assente
; libreoffice = C:\Program Files\LibreOffice\program\soffice.exe
libreoffice =
; readpst = C:\MailArchiver\strumenti\readpst\readpst.exe
readpst =

[microsoft]
; Accesso OAuth2 per Microsoft 365 e Outlook.com.
; Il client_id predefinito è l'ID pubblico dell'applicazione Mozilla Thunderbird.
; Per questo Microsoft può mostrare "Thunderbird" durante l'autorizzazione.
; Se registri una tua app in Microsoft Entra, inserisci il suo ID applicazione
; (client) e imposta redirect_uri su un indirizzo registrato per quella app.
client_id = 9e5f94bc-e8a4-4e73-b8be-63364c29d753

; Con https://localhost, se la pagina finale non si apre, copia l'indirizzo
; completo dal browser nella finestra di autorizzazione di Mail Archiver.
; Non condividere l'indirizzo perché contiene il codice di accesso.
redirect_uri = https://localhost

; tenant determina quali account possono accedere. Scegli un solo valore
; sulla riga tenant qui sotto e riavvia il programma dopo la modifica.
;   organizations  Solo account aziendali o scolastici Microsoft Entra.
;                  È il valore predefinito anche se la voce è vuota o assente.
;   consumers      Solo account Microsoft personali, come Outlook.com,
;                  Hotmail e Live.
;   common         Account sia aziendali o scolastici sia personali.
;                  Usalo se devi collegare entrambi i tipi di casella.
;   Una singola organizzazione  Inserisci il suo ID directory (tenant)
;                  in formato GUID oppure un dominio verificato in Entra.
;                  Esempio con dominio  tenant = contoso.onmicrosoft.com
;                  Esempio con GUID     tenant = 12345678-1234-1234-1234-123456789abc
; Per una singola organizzazione sostituisci l'esempio con il valore reale.
; Restano validi i limiti dell'app registrata e le regole dell'organizzazione.
tenant = organizations
)INI";

void write_default_ini(const fs::path& p) {
    std::string s = DEFAULT_INI;
    // il blocco note di Windows preferisce CRLF
    std::string out;
    for (char c : s) {
        if (c == '\n') out += "\r\n";
        else out += c;
    }
    util::write_file(p, out);
}

namespace {
using Ini = std::map<std::string, std::map<std::string, std::string>>;

Ini parse_ini(const std::string& text) {
    Ini ini;
    std::string sec;
    std::string t = text;
    if (t.size() >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF) t = t.substr(3);
    if (!util::valid_utf8(t)) t = util::to_utf8(t, "windows-1252");  // salvato dal blocco note in ANSI
    for (auto line : util::split(t, '\n')) {
        line = util::trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            sec = util::lower(util::trim(line.substr(1, line.find(']') - 1)));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = util::lower(util::trim(line.substr(0, eq)));
        std::string v = util::trim(line.substr(eq + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        ini[sec][k] = v;
    }
    return ini;
}

bool truthy(const std::string& v, bool def) {
    std::string l = util::lower(util::trim(v));
    if (l.empty()) return def;
    return l == "si" || l == "sì" || l == "s" || l == "yes" || l == "y" || l == "true" || l == "1" || l == "on";
}

fs::path resolve(const fs::path& base, const std::string& v) {
    if (v.empty()) return {};
    fs::path p = util::u8path(v);
    if (p.is_relative()) p = base / p;
    return p.lexically_normal();
}

std::wstring env(const wchar_t* name) {
#ifdef _WIN32
    wchar_t buf[2048];
    DWORD n = GetEnvironmentVariableW(name, buf, 2048);
    return n && n < 2048 ? std::wstring(buf, n) : std::wstring();
#else
    return {};
#endif
}

// Cerca un eseguibile: valore dell'ini, poi cartella strumenti (ricorsiva, profondità limitata), poi percorsi noti.
fs::path find_tool(const std::string& configured, const fs::path& tools_dir, const std::vector<std::wstring>& names,
                   const std::vector<fs::path>& known) {
    std::error_code ec;
    if (!configured.empty()) {
        fs::path p = resolve(settings.base_dir, configured);
        if (fs::is_regular_file(p, ec)) return p;
        LOG("ATTENZIONE: strumento non trovato: " << configured);
        return {};
    }
#ifdef _WIN32
    if (fs::is_directory(tools_dir, ec)) {
        fs::recursive_directory_iterator it(tools_dir, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if (it.depth() > 5) { it.disable_recursion_pending(); continue; }
            if (!it->is_regular_file(ec)) continue;
            std::wstring fn = it->path().filename().wstring();
            for (auto& n : names)
                if (_wcsicmp(fn.c_str(), n.c_str()) == 0) return it->path();
        }
    }
#else
    for (auto& n:names) {
        auto bin=fs::path(util::narrow(n)).stem().string();
        if(bin.find("gswin")==0) bin="gs";
        auto dirs=util::split(getenv("PATH")?getenv("PATH"):"", ':');
        dirs.insert(dirs.begin(),tools_dir.string());
        dirs.push_back("/opt/homebrew/bin");
        dirs.push_back("/usr/local/bin");
        for(auto& dir:dirs){
            auto path=fs::path(dir)/bin;
            if(path.is_absolute() && fs::is_regular_file(path,ec) && !access(path.c_str(),X_OK)) return path;
        }
    }
#endif
    for (auto& k : known) {
        if (fs::is_regular_file(k, ec)) return k;
    }
    return {};
}

std::vector<fs::path> program_files_glob(const std::wstring& sub_dir, const std::wstring& exe_rel) {
    // es. sub_dir="gs" -> Program Files\gs\gs*\bin\gswin64c.exe (versione più recente)
    std::vector<fs::path> out;
    for (auto var : {L"ProgramFiles", L"ProgramW6432", L"ProgramFiles(x86)"}) {
        std::wstring pf = env(var);
        if (pf.empty()) continue;
        fs::path d = fs::path(pf) / sub_dir;
        std::error_code ec;
        if (!fs::is_directory(d, ec)) continue;
        std::vector<fs::path> vers;
        for (auto& e : fs::directory_iterator(d, ec)) if (e.is_directory(ec)) vers.push_back(e.path());
        std::sort(vers.rbegin(), vers.rend());
        for (auto& v : vers) out.push_back(v / exe_rel);
    }
    return out;
}

std::vector<fs::path> program_files(const std::wstring& rel) {
    std::vector<fs::path> out;
    for (auto var : {L"ProgramFiles", L"ProgramW6432", L"ProgramFiles(x86)", L"LOCALAPPDATA"}) {
        std::wstring pf = env(var);
        if (!pf.empty()) out.push_back(fs::path(pf) / rel);
        if (std::wstring(var) == L"LOCALAPPDATA" && !pf.empty()) out.push_back(fs::path(pf) / L"Programs" / rel);
    }
    return out;
}
}  // namespace

void Settings::load() {
    base_dir = util::exe_dir();
#ifdef __linux__
    // Il pacchetto installa il binario in /usr/bin. La build portatile
    // conserva invece tutti i percorsi relativi alla propria directory.
    if (fs::canonical("/proc/self/exe").filename() == "mailarchiver-light") {
        const char* data = std::getenv("XDG_DATA_HOME");
        const char* home = std::getenv("HOME");
        if (data && *data == '/') base_dir = fs::path(data);
        else if (home && *home == '/') base_dir = fs::path(home) / ".local/share";
        else throw std::runtime_error("Impostare HOME o XDG_DATA_HOME");
        base_dir /= "mailarchiver-light";
        fs::create_directories(base_dir);
        LOG("Configurazione e dati in " << base_dir.string());
    }
#endif
    ini_path = base_dir / L"MailArchiver.ini";
    std::error_code ec;
    if (!fs::exists(ini_path, ec)) {
        write_default_ini(ini_path);
        LOG("creato " << util::path_u8(ini_path) << " con i valori predefiniti");
    }
    std::string text;
    util::read_file(ini_path, text);
    Ini ini = parse_ini(text);
    auto get = [&](const char* s, const char* k, const std::string& def = "") {
        auto a = ini.find(s);
        if (a == ini.end()) return def;
        auto b = a->second.find(k);
        return b == a->second.end() || b->second.empty() ? def : b->second;
    };
    auto geti = [&](const char* s, const char* k, int def) {
        std::string v = get(s, k);
        return v.empty() ? def : atoi(v.c_str());
    };

    port = geti("generale", "porta", 8765);
    bind = get("generale", "indirizzo", "127.0.0.1");
    open_browser = truthy(get("generale", "apri_browser"), true);
    web_password = get("generale", "password_web");
    data_dir = resolve(base_dir, get("generale", "cartella_dati", "dati"));
    export_dir = resolve(base_dir, get("generale", "cartella_esportazioni", "esportazioni"));
    work_dir = resolve(base_dir, get("generale", "cartella_temporanea", "temp"));
    dedup_mode = util::lower(get("generale", "deduplica", "message-id"));
    for (auto* d : {&data_dir, &export_dir, &work_dir}) fs::create_directories(*d, ec);

    import_roots.clear();
    for (int i = 1; i <= 9; i++) {
        std::string v = get("importazione", ("cartella" + std::to_string(i)).c_str());
        if (v.empty()) continue;
        fs::path p = resolve(base_dir, v);
        import_roots.push_back({std::to_string(i), util::path_u8(p), p});
    }
    if (import_roots.empty()) {
        // nessuna cartella indicata: cartella "importa" accanto all'exe, cartella utente e dischi
        fs::path imp = base_dir / L"importa";
        fs::create_directories(imp, ec);
        import_roots.push_back({"i", util::path_u8(imp), imp});
#ifdef _WIN32
        std::wstring prof = env(L"USERPROFILE");
        if (!prof.empty()) import_roots.push_back({"u", util::path_u8(fs::path(prof)), fs::path(prof)});
        DWORD mask = GetLogicalDrives();
        for (int d = 2; d < 26; d++) {  // da C:
            if (!(mask & (1u << d))) continue;
            std::wstring root = std::wstring(1, wchar_t(L'A' + d)) + L":\\";
            UINT t = GetDriveTypeW(root.c_str());
            if (t != DRIVE_FIXED && t != DRIVE_REMOVABLE && t != DRIVE_REMOTE) continue;
            import_roots.push_back({std::string("d") + char('a' + d), util::narrow(root), fs::path(root)});
        }
#endif
    }

    lang_priority.clear();
    for (auto& x : util::split(get("indicizzazione", "lingue", "it,en,fr,de"), ','))
        if (!util::trim(x).empty()) lang_priority.push_back(util::lower(util::trim(x)));
    ocr_enabled = truthy(get("indicizzazione", "ocr"), true);
    extract_workers = std::max(1, std::min(16, geti("indicizzazione", "processi", 2)));
    extract_timeout = std::max(30, geti("indicizzazione", "timeout", 600));
    imap_reconnect_minutes = std::clamp(geti("imap", "riconnessione_minuti", 30), 0, 1440);
    ocr_image_timeout = std::clamp(geti("indicizzazione", "ocr_timeout_immagine", 30), 1, 3600);
    ocr_min_image_bytes = geti("indicizzazione", "ocr_min_byte", 15000);
    ocr_office_limit = std::max(0,geti("indicizzazione","ocr_max_immagini_office",100));
    ocr_max_pdf_pages = geti("indicizzazione", "ocr_max_pagine_pdf", 100);
    ocr_dpi = geti("indicizzazione", "ocr_dpi", 300);
    pdf_min_chars_per_page = geti("indicizzazione", "pdf_min_caratteri_pagina", 40);

    imap_exclude_folders.clear();
    for (auto& x : util::split(get("imap", "escludi_cartelle", "\\Trash,\\Junk"), ','))
        if (!util::trim(x).empty()) imap_exclude_folders.push_back(util::trim(x));

    imap_server_port = geti("imap_deposito", "porta", 1143);
    imap_server_bind = get("imap_deposito", "indirizzo", "127.0.0.1");
    imap_server_user = get("imap_deposito", "utente", "archivio");
    imap_server_password = get("imap_deposito", "password");
    tools_dir = resolve(base_dir, get("strumenti", "cartella", "strumenti"));
    auto optional_path=[&](const std::string& section,const std::string& key) {
        auto value=get(section.c_str(),key.c_str());
        return value.empty()?fs::path{}:resolve(base_dir,value);
    };
    imaps_port=geti("imap_deposito","porta_tls",0);
    tika_port=geti("strumenti","tika_porta",0);
    office_container=get("strumenti","office_container");
    if(imaps_port<0 || imaps_port>65535 || tika_port<0 || tika_port>65535)
        throw std::runtime_error("Invalid service port");
    if(!office_container.empty() && office_container!="docker" && office_container!="podman")
        throw std::runtime_error("office_container: docker / podman");
    tls_cert=optional_path("imap_deposito","certificato");
    tls_key=optional_path("imap_deposito","chiave");
    java=find_tool(get("strumenti","java"),tools_dir,{L"java.exe"},{});
    tika=optional_path("strumenti","tika");
    if(tika.empty() && fs::is_regular_file(tools_dir/"tika-app.jar",ec)) tika=tools_dir/"tika-app.jar";
    magick=find_tool(get("strumenti","magick"),tools_dir,{L"magick.exe"},{});
#ifndef _WIN32
    if(magick.empty() && get("strumenti","magick").empty())
        magick=find_tool("",tools_dir,{L"convert.exe"},{});
#endif
    tesseract = find_tool(get("strumenti", "tesseract"), tools_dir, {L"tesseract.exe"},
                          program_files(L"Tesseract-OCR\\tesseract.exe"));
    std::string td = get("strumenti", "tessdata");
    tessdata = td.empty() ? (tesseract.empty() ? fs::path() : tesseract.parent_path() / L"tessdata") : resolve(base_dir, td);
#ifndef _WIN32
    if(td.empty()) tessdata.clear();
#endif
    pdftotext = find_tool(get("strumenti", "pdftotext"), tools_dir, {L"pdftotext.exe"}, {});
    pdftoppm = find_tool(get("strumenti", "pdftoppm"), tools_dir, {L"pdftoppm.exe"}, {});
    if (pdftoppm.empty() && !pdftotext.empty() && fs::exists(pdftotext.parent_path() / L"pdftoppm.exe", ec))
        pdftoppm = pdftotext.parent_path() / L"pdftoppm.exe";
    ghostscript = find_tool(get("strumenti", "ghostscript"), tools_dir, {L"gswin64c.exe", L"gswin32c.exe"},
                            program_files_glob(L"gs", L"bin\\gswin64c.exe"));
    libreoffice = find_tool(get("strumenti", "libreoffice"), tools_dir, {L"soffice.com", L"soffice.exe", L"libreoffice"},
                            program_files(L"LibreOffice\\program\\soffice.com"));
    auto pst_path = get("strumenti", "readpst");
#ifdef MAILARCHIVER_RPM
    if (pst_path.empty()) pst_path = "/usr/libexec/mailarchiver-light/readpst";
#endif
    readpst = find_tool(pst_path, tools_dir, {L"readpst.exe"}, {});

    auto& ms=ini["microsoft"];
    ms_client_id = ms.count("client_id") ? ms.at("client_id") : "9e5f94bc-e8a4-4e73-b8be-63364c29d753";
    ms_tenant = get("microsoft", "tenant", "organizations");
    ms_redirect_uri = !ms.count("redirect_uri") && ms_client_id=="9e5f94bc-e8a4-4e73-b8be-63364c29d753"
        ? "https://localhost" : get("microsoft", "redirect_uri", "http://localhost:" + std::to_string(port) + "/api/oauth/ms/callback");
}

std::map<std::string, std::string> Settings::tools_status() const {
    auto s = [](const fs::path& p) { return p.empty() ? std::string() : util::path_u8(p); };
    return {{"java",s(java)},{"tika",s(tika)},{"magick",s(magick)},{"tesseract", s(tesseract)}, {"tessdata", s(tessdata)}, {"pdftotext", s(pdftotext)},
            {"pdftoppm", s(pdftoppm)}, {"ghostscript", s(ghostscript)}, {"libreoffice", s(libreoffice)},
            {"readpst", s(readpst)}};
}

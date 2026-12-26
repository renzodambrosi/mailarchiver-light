// Configurazione letta da MailArchiver.ini (nella stessa cartella dell'exe).
#pragma once
#include <map>
#include <string>
#include <vector>

#include "util.h"

struct ImportRoot {
    std::string id;
    std::string label;
    fs::path path;
};

struct Settings {
    fs::path base_dir;   // cartella dell'exe
    fs::path ini_path;

    // [generale]
    int port = 8765;
    std::string bind = "127.0.0.1";
    bool open_browser = true;
    fs::path data_dir, export_dir, work_dir;
    std::string dedup_mode = "message-id";  // message-id | hash
    std::string web_password;              // facoltativa: protegge l'interfaccia (utile se bind non è 127.0.0.1)

    // [importazione]
    std::vector<ImportRoot> import_roots;

    // [indicizzazione]
    std::vector<std::string> lang_priority = {"it", "en", "fr", "de"};
    bool ocr_enabled = true;
    int ocr_office_limit = 100;
    int extract_workers = 2;
    int extract_timeout = 600;
    int ocr_image_timeout = 30;
    int ocr_min_image_bytes = 15000;
    int ocr_max_pdf_pages = 100;
    int ocr_dpi = 300;
    int pdf_min_chars_per_page = 40;
    size_t max_index_chars = 2000000;
    size_t max_extract_bytes = 200u * 1024 * 1024;

    // [imap]
    std::vector<std::string> imap_exclude_folders = {"\\Trash", "\\Junk"};
    int imap_reconnect_minutes = 30;  // 0 = mai

    // [imap_deposito] server IMAP locale per depositare email dal client di posta
    int imap_server_port = 1143, imaps_port=0, tika_port=0;
    std::string office_container;
    std::string imap_server_bind = "127.0.0.1", imap_server_user = "archivio", imap_server_password;

    // [strumenti]: percorso completo degli eseguibili (vuoto = non disponibile)
    fs::path tools_dir;
    fs::path tls_cert, tls_key, java, tika, magick;
    fs::path tesseract, tessdata, pdftotext, pdftoppm, ghostscript, libreoffice, readpst;

    // [microsoft] OAuth2 (facoltativo)
    std::string ms_client_id, ms_tenant = "organizations", ms_redirect_uri;

    void load();
    std::map<std::string, std::string> tools_status() const;  // per la pagina di configurazione
};

extern Settings settings;

// Codici ISO 639-1 -> lingue Tesseract
std::string iso_to_tess(const std::string& iso);

// Crea un MailArchiver.ini di esempio se manca
void write_default_ini(const fs::path& p);

// Mail Archiver Win: archivio di posta locale con interfaccia web (http://127.0.0.1:8765).
#include <windows.h>
#include <shellapi.h>

#include "archive.h"
#include "config.h"
#include "db.h"
#include "extract.h"
#include "filters.h"
#include "imap.h"
#include "imap_server.h"
#include "importer.h"
#include "jobs.h"
#include "log.h"
#include "util.h"
#include "web.h"

static void open_browser() {
    std::string host = settings.bind == "0.0.0.0" || settings.bind.empty() ? "127.0.0.1" : settings.bind;
    std::wstring url = util::widen("http://" + host + ":" + std::to_string(settings.port) + "/");
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static BOOL WINAPI on_ctrl(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
        LOG("chiusura in corso…");
        web::stop();
        Sleep(500);
        return TRUE;
    }
    return FALSE;
}

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(L"Mail Archiver - non chiudere questa finestra finché usi l'archivio");
    bool no_browser = false;
    for (int i = 1; i < argc; i++)
        if (_wcsicmp(argv[i], L"--no-browser") == 0) no_browser = true;
    try {
        settings.load();
    } catch (const std::exception& e) {
        MessageBoxW(nullptr, util::widen(std::string("Errore nella configurazione: ") + e.what()).c_str(), L"Mail Archiver", MB_ICONERROR);
        return 1;
    }
    // una sola istanza per cartella dati: se è già aperta si apre solo il browser
    std::wstring mname = L"Local\\MailArchiverWin-" + util::widen(util::sha256_hex(util::path_u8(settings.data_dir)).substr(0, 16));
    HANDLE mtx = CreateMutexW(nullptr, TRUE, mname.c_str());
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!no_browser) open_browser();
        return 0;
    }
    logx::init(util::path_u8(settings.data_dir / L"mailarchiver.log"));
    LOG("Mail Archiver Win avviato - cartella dati " << util::path_u8(settings.data_dir));
    for (auto& [k, v] : settings.tools_status()) LOG("  " << k << ": " << (!v.empty() ? v : k == "libreoffice" ? std::string("(non trovato: facoltativo, solo per .wpd .pub .vsd)") : std::string("(non trovato)")));
    try {
        db::open(util::path_u8(settings.data_dir / L"archivio.sqlite"));
        db::init_schema();
        jobs::recover_after_restart();
        extract::recover_after_restart();
    } catch (const std::exception& e) {
        LOG("ERRORE database: " << e.what());
        MessageBoxW(nullptr, util::widen(std::string("Impossibile aprire il database: ") + e.what()).c_str(), L"Mail Archiver", MB_ICONERROR);
        return 1;
    }
    imap::global_init();
    jobs::register_handler("import_path", importer::run_import_job);
    jobs::register_handler("imap_sync", imap::sync_job);
    jobs::register_handler("imap_delete", imap::delete_job);
    jobs::register_handler("archive_delete", archive::archive_delete_job);
    jobs::register_handler("assign_folder", archive::assign_folder_job);
    jobs::register_handler("move_folder", archive::move_folder_job);
    jobs::register_handler("export_selection", archive::export_selection_job);
    jobs::register_handler("export", archive::backup_job);
    jobs::register_handler("vacuum", archive::vacuum_job);
    jobs::register_handler("reindex", archive::reindex_job);
    jobs::register_handler("filter_run", filters::filter_run_job);
    jobs::start_workers(2);
    extract::start_workers(settings.extract_workers);
    filters::start_loop();
    imap_server::start_supervisor();
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    std::string host = settings.bind == "0.0.0.0" ? "127.0.0.1" : settings.bind;
    bool ok = web::run([&] {
        LOG("interfaccia pronta: http://" << host << ":" << settings.port << "/  (chiudi questa finestra per uscire)");
        if (settings.open_browser && !no_browser) open_browser();
    });
    if (!ok) {
        MessageBoxW(nullptr, util::widen("Impossibile avviare l'interfaccia web sulla porta " + std::to_string(settings.port) +
                                         ".\nForse è già in uso: cambia 'porta' in MailArchiver.ini.").c_str(),
                    L"Mail Archiver", MB_ICONERROR);
        return 1;
    }
    return 0;
}

// Estrazione del testo dagli allegati (indicizzazione) in thread dedicati.
#pragma once
#include <string>

namespace extract {

std::string document_pdf(const std::string&,const std::string&,const std::string&);

struct Result {
    std::string text, lang, method, error;
    std::string status = "done";  // done | skipped | error
    bool ocr = false;
};

Result extract(const std::string& content_type, const std::string& filename, const std::string& charset,
               const std::string& data);

void start_workers(int n);
void recover_after_restart();   // parti 'running' -> 'pending'
std::string error_category(const std::string& msg);

}  // namespace extract

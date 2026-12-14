// Rilevamento della lingua con le parole più frequenti di ogni lingua (sufficiente per scegliere l'OCR).
#include "lang.h"

#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "util.h"

namespace lang {

static const std::map<std::string, std::vector<const char*>> WORDS = {
    {"it", {"il", "lo", "la", "di", "che", "e", "per", "un", "una", "non", "con", "del", "della", "sono", "le", "si", "da",
            "al", "nel", "come", "anche", "questo", "ma", "gli", "dei", "alla", "più", "ho", "se", "essere", "sul", "grazie",
            "cordiali", "saluti", "buongiorno", "allegato", "nella", "delle", "abbiamo", "vostra", "nostro"}},
    {"en", {"the", "and", "of", "to", "in", "is", "you", "that", "it", "for", "was", "on", "are", "with", "as", "be",
            "this", "have", "from", "or", "by", "not", "but", "we", "your", "will", "can", "please", "thank", "regards",
            "would", "our", "an", "has", "been", "which", "attached"}},
    {"fr", {"le", "de", "la", "et", "les", "des", "est", "un", "une", "du", "en", "que", "pour", "pas", "qui", "dans",
            "sur", "au", "avec", "il", "vous", "nous", "ce", "sont", "par", "plus", "merci", "cordialement", "bonjour",
            "votre", "aux", "mais", "être", "cette"}},
    {"de", {"der", "die", "und", "in", "den", "von", "zu", "das", "mit", "sich", "des", "auf", "für", "ist", "im", "dem",
            "nicht", "ein", "eine", "als", "auch", "es", "an", "werden", "aus", "er", "hat", "dass", "sie", "nach", "bei",
            "ich", "wir", "ihr", "grüße", "freundlichen", "vielen", "dank", "bitte"}},
    {"es", {"el", "la", "de", "que", "y", "en", "los", "del", "se", "las", "por", "un", "para", "con", "no", "una", "su",
            "al", "es", "lo", "como", "más", "pero", "sus", "le", "ya", "muy", "gracias", "saludos", "usted", "están",
            "este", "esta"}},
    {"pt", {"o", "a", "de", "que", "e", "do", "da", "em", "um", "para", "com", "não", "uma", "os", "no", "se", "na",
            "por", "mais", "as", "dos", "como", "mas", "ao", "ele", "das", "seu", "sua", "obrigado", "você", "são", "está"}},
    {"nl", {"de", "het", "een", "van", "en", "in", "is", "dat", "op", "te", "zijn", "voor", "met", "die", "niet", "aan",
            "er", "maar", "om", "ook", "als", "bij", "nog", "wel", "naar", "kan", "dank", "groet", "uw", "wij", "graag"}},
};

static std::vector<std::string> tokens(const std::string& text) {
    std::vector<std::string> out;
    std::wstring w = util::widen(text.size() > 20000 ? util::truncate_utf8(text, 20000) : text);
    std::wstring cur;
    for (wchar_t c : w) {
        if (iswalpha(c)) cur += (wchar_t)towlower(c);
        else if (!cur.empty()) { out.push_back(util::narrow(cur)); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(util::narrow(cur));
    return out;
}

std::string detect(const std::string& text, const std::vector<std::string>& candidates) {
    auto toks = tokens(text);
    if (toks.size() < 5) return {};
    std::unordered_map<std::string, int> score;
    static std::unordered_map<std::string, std::unordered_set<std::string>> sets;
    static bool init = false;
    if (!init) {
        for (auto& [l, ws] : WORDS) for (auto w : ws) sets[l].insert(w);
        init = true;
    }
    for (auto& t : toks)
        for (auto& [l, s] : sets)
            if (s.count(t)) score[l]++;
    std::string best;
    int bs = 0, second = 0;
    for (auto& [l, sc] : score) {
        // a parità vince la lingua con priorità più alta
        bool better = sc > bs;
        if (sc == bs && !best.empty()) {
            auto pos = [&](const std::string& x) {
                for (size_t i = 0; i < candidates.size(); i++) if (candidates[i] == x) return int(i);
                return 99;
            };
            better = pos(l) < pos(best);
        }
        if (better) { second = bs; bs = sc; best = l; }
        else if (sc > second) second = sc;
    }
    // almeno il 5% delle parole e un distacco minimo
    if (bs < 3 || bs * 20 < (int)toks.size() || bs < second + 2) return {};
    return best;
}

}  // namespace lang

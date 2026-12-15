// Grammatica: disgiunzione = congiunzione ('|' congiunzione)*.
// Ogni termine produce un predicato sull'email, anche se compare solo in un allegato.
struct Expression {
    Q& q;
    const std::string& input;
    bool body;
    size_t pos = 0;
    int terms = 0;

    [[noreturn]] void error(const std::string& why) const {
        throw std::invalid_argument("Ricerca booleana: " + why + " (posizione " +
            std::to_string(utf8_len(input.substr(0, pos)) + 1) + ")");
    }
    bool take(char c) {
        while (pos < input.size() && std::isspace((unsigned char)input[pos])) ++pos;
        if (pos == input.size() || input[pos] != c) return false;
        ++pos;
        return true;
    }
    std::string atom(int depth) {
        if (depth > 16) error("troppe parentesi annidate");
        if (take('(')) {
            auto sub = either(depth + 1);
            if (!take(')')) error("manca la parentesi chiusa");
            return sub;
        }
        auto start = pos;
        bool quoted = false;
        while (pos < input.size()) {
            char c = input[pos];
            if (c == '"') quoted = !quoted;
            if (!quoted && std::string_view("&|()").find(c) != std::string_view::npos) break;
            ++pos;
        }
        if (quoted) error("virgolette non chiuse");
        auto term = util::trim(input.substr(start, pos-start));
        if (term.empty() || term == "\"\"") error("manca un termine");
        if (++terms > 32) error("massimo 32 termini");
        return body ? fts(q,"body_fts","body",term,true) : free_text(q,term);
    }
    std::string both(int depth) {
        std::vector<std::string> parts{atom(depth)};
        while (take('&')) parts.push_back(atom(depth));
        return "(" + util::join(parts," AND ") + ")";
    }
    std::string either(int depth) {
        std::vector<std::string> parts{both(depth)};
        while (take('|')) parts.push_back(both(depth));
        return "(" + util::join(parts," OR ") + ")";
    }
    std::string parse() {
        auto result = either(0);
        if (pos != input.size()) error("parentesi inattesa o operatore mancante");
        return result;
    }
};

const RE2& pattern(const std::string& value) {
    if (value.size() > 2048) throw std::invalid_argument("Regex troppo lunga (massimo 2048 byte)");
    thread_local std::unique_ptr<RE2> recent, previous;
    if (recent && recent->pattern() == value) return *recent;
    if (previous && previous->pattern() == value) return *previous;
    RE2::Options opts;
    opts.set_case_sensitive(false);
    opts.set_log_errors(false);
    auto compiled = std::make_unique<RE2>(value,opts);
    if (!compiled->ok()) throw std::invalid_argument("Regex non valida: " + compiled->error());
    previous = std::move(recent);
    recent = std::move(compiled);
    return *recent;
}

void match_sql(sqlite3_context* ctx, int n, sqlite3_value** args) {
    try {
        auto str = [&](int i) {
            auto p = reinterpret_cast<const char*>(sqlite3_value_text(args[i]));
            return re2::StringPiece(p ? p : "", p ? sqlite3_value_bytes(args[i]) : 0);
        };
        auto& re = pattern(str(0).as_string());
        bool found = false;
        if (sqlite3_user_data(ctx)) {
            auto raw = store::load_raw(sqlite3_value_int64(args[1]), true);
            found = RE2::PartialMatch(mime::body_text(raw,mime::parse(raw)),re);
        } else {
            for (int i=1; i<n && !found; ++i)
                if (sqlite3_value_type(args[i]) != SQLITE_NULL) found = RE2::PartialMatch(str(i),re);
        }
        sqlite3_result_int(ctx,found);
    } catch (const std::exception& e) { sqlite3_result_error(ctx,e.what(),-1); }
}

std::string expression(Q& q, const std::string& value, bool body, bool regex, bool legacy) {
    if (regex) {
        pattern(value);
        std::vector<std::string> checks;
        if (!body) {
            checks.push_back("ma_match("+q.p(value)+",e.subject,e.from_addr,e.to_addrs,e.cc_addrs,e.bcc_addrs,e.attachments)");
            checks.push_back("EXISTS(SELECT 1 FROM parts p WHERE p.email_id=e.id AND p.text_content IS NOT NULL AND ma_match("+q.p(value)+",p.text_content))");
        }
        checks.push_back("CASE WHEN e.purged_at IS NULL THEN ma_body("+q.p(value)+",e.id) ELSE 0 END");
        return "("+util::join(checks," OR ")+")";
    }
    if (legacy || value.find_first_of("&|()") == std::string::npos)
        return body ? fts(q,"body_fts","body",value,true) : free_text(q,value);
    return Expression{q,value,body}.parse();
}

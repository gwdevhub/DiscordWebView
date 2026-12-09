#include "Store.h"

#include <charconv>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include <sqlite3.h>

#include "ReactionChange.h"

namespace discord {

namespace {

// The layout of the database. A newer program reads an older file by migrating it; an older program refuses a newer file.
constexpr int kSchemaVersion = 2;

// Discord's ids are numbers below 2^63 (they're far below it today). The number is the message's sort key, so messages sort by age.
bool sortKey(const std::string& id, sqlite3_int64& out) {
    if (id.empty() || id.size() > 19) return false;
    std::uint64_t value = 0;
    const auto parsed = std::from_chars(id.data(), id.data() + id.size(), value);
    if (parsed.ec != std::errc() || parsed.ptr != id.data() + id.size() || value == 0) return false;
    if (value > static_cast<std::uint64_t>(std::numeric_limits<sqlite3_int64>::max())) return false;
    out = static_cast<sqlite3_int64>(value);
    return true;
}

// A prepared statement, finalized when it goes out of scope.
class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &statement_, nullptr) != SQLITE_OK) statement_ = nullptr;
    }
    ~Statement() {
        if (statement_) sqlite3_finalize(statement_);
    }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    explicit operator bool() const { return statement_ != nullptr; }
    sqlite3_stmt* get() const { return statement_; }

private:
    sqlite3_stmt* statement_ = nullptr;
};

void bindText(sqlite3_stmt* statement, int index, const std::string& value) {
    sqlite3_bind_text(statement, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
}

// The JSON text in a row's column (the first, by default), parsed. Empty when the row is missing or doesn't parse.
std::optional<nlohmann::json> bodyOf(sqlite3_stmt* statement, int column = 0) {
    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement, column));
    try {
        return nlohmann::json::parse(text ? text : "");
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}

}  // namespace

struct Store::Impl {
    sqlite3* db = nullptr;
    std::int64_t messageLimit = kDefaultMessageLimit;

    bool run(const char* sql) const {
        return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    }

    // Stores each message keyed by its id, skipping any without a usable id.
    void upsert(const std::string& channel, const nlohmann::json& messages) const {
        if (!messages.is_array()) return;
        Statement statement(db, "INSERT OR REPLACE INTO messages(channel, sort, body) VALUES(?1, ?2, ?3)");
        if (!statement) return;
        for (const nlohmann::json& message : messages) {
            if (!message.is_object() || !message.contains("id") || !message["id"].is_string()) continue;
            sqlite3_int64 key = 0;
            if (!sortKey(message["id"].get<std::string>(), key)) continue;
            const std::string body = message.dump();
            sqlite3_reset(statement.get());
            bindText(statement.get(), 1, channel);
            sqlite3_bind_int64(statement.get(), 2, key);
            bindText(statement.get(), 3, body);
            sqlite3_step(statement.get());
        }
    }

    // Drops the oldest messages of a channel beyond the limit.
    void prune(const std::string& channel) const {
        Statement count(db, "SELECT COUNT(*) FROM messages WHERE channel = ?1");
        if (!count) return;
        bindText(count.get(), 1, channel);
        if (sqlite3_step(count.get()) != SQLITE_ROW) return;
        const std::int64_t total = sqlite3_column_int64(count.get(), 0);
        if (total <= messageLimit) return;
        Statement drop(db, "DELETE FROM messages WHERE channel = ?1 AND sort IN (SELECT sort FROM messages WHERE channel = ?1 ORDER BY sort ASC LIMIT ?2)");
        if (!drop) return;
        bindText(drop.get(), 1, channel);
        sqlite3_bind_int64(drop.get(), 2, total - messageLimit);
        sqlite3_step(drop.get());
    }

    bool find(const std::string& channel, sqlite3_int64 key, nlohmann::json& message) const {
        Statement statement(db, "SELECT body FROM messages WHERE channel = ?1 AND sort = ?2");
        if (!statement) return false;
        bindText(statement.get(), 1, channel);
        sqlite3_bind_int64(statement.get(), 2, key);
        if (sqlite3_step(statement.get()) != SQLITE_ROW) return false;
        auto body = bodyOf(statement.get());
        if (!body || !body->is_object()) return false;
        message = std::move(*body);
        return true;
    }

    void write(const std::string& channel, sqlite3_int64 key, const nlohmann::json& message) const {
        Statement statement(db, "UPDATE messages SET body = ?3 WHERE channel = ?1 AND sort = ?2");
        if (!statement) return;
        bindText(statement.get(), 1, channel);
        sqlite3_bind_int64(statement.get(), 2, key);
        bindText(statement.get(), 3, message.dump());
        sqlite3_step(statement.get());
    }

    // Messages from one query, returned oldest first. A query that reads from the newest end is given with `newestFirst`, and its rows
    // are turned round.
    nlohmann::json collect(const char* sql, const std::string& channel, sqlite3_int64 key, bool useKey, std::size_t limit, bool newestFirst) const {
        nlohmann::json out = nlohmann::json::array();
        Statement statement(db, sql);
        if (!statement) return out;
        bindText(statement.get(), 1, channel);
        if (useKey) sqlite3_bind_int64(statement.get(), 2, key);
        sqlite3_bind_int64(statement.get(), useKey ? 3 : 2, static_cast<sqlite3_int64>(limit));
        std::vector<nlohmann::json> rows;
        while (sqlite3_step(statement.get()) == SQLITE_ROW) {
            auto body = bodyOf(statement.get());
            if (body && body->is_object()) rows.push_back(std::move(*body));
        }
        if (newestFirst) {
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) out.push_back(std::move(*it));
        } else {
            for (auto& row : rows) out.push_back(std::move(row));
        }
        return out;
    }

    void setComplete(const std::string& channel, bool value) const {
        put("sync", channel, "", 0, nlohmann::json{{"complete", value}});
    }

    bool put(const char* kind, const std::string& id, const std::string& parent, std::int64_t sort, const nlohmann::json& body) const {
        Statement statement(db, "INSERT OR REPLACE INTO records(kind, id, parent, sort, body) VALUES(?1, ?2, ?3, ?4, ?5)");
        if (!statement) return false;
        bindText(statement.get(), 1, kind);
        bindText(statement.get(), 2, id);
        bindText(statement.get(), 3, parent);
        sqlite3_bind_int64(statement.get(), 4, sort);
        bindText(statement.get(), 5, body.dump());
        return sqlite3_step(statement.get()) == SQLITE_DONE;
    }
};

Store::Store(const std::string& path, std::int64_t messageLimit) : impl_(std::make_unique<Impl>()) {
    impl_->messageLimit = messageLimit;
    if (sqlite3_open_v2(path.c_str(), &impl_->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
        return;
    }
    // Write-ahead logging keeps reads from waiting on writes, and a small page cache keeps SQLite's own memory low.
    impl_->run("PRAGMA journal_mode = WAL; PRAGMA cache_size = -2000; PRAGMA temp_store = MEMORY;");
    const bool ready = impl_->run(
        "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS records (kind TEXT NOT NULL, id TEXT NOT NULL, parent TEXT NOT NULL DEFAULT '', sort INTEGER NOT NULL DEFAULT 0,"
        "  body TEXT NOT NULL, PRIMARY KEY (kind, id));"
        "CREATE INDEX IF NOT EXISTS records_by_parent ON records (kind, parent, sort, id);"
        "CREATE TABLE IF NOT EXISTS messages (channel TEXT NOT NULL, sort INTEGER NOT NULL, body TEXT NOT NULL, PRIMARY KEY (channel, sort));"
        "INSERT OR IGNORE INTO meta(key, value) VALUES('schema', '1');");
    // A file written by a newer layout is left alone, rather than read wrongly.
    const auto version = meta("schema");
    if (!ready || !version || std::stoi(*version) > kSchemaVersion) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
        return;
    }
    // Version 1 kept messages without their author's id, which the page needs to offer editing and deleting. They are dropped, and each
    // channel is fetched again, so the messages kept are all in the current layout.
    if (*version == "1") {
        impl_->run(
            "BEGIN IMMEDIATE; DELETE FROM messages; UPDATE records SET body = '{\"complete\":false}' WHERE kind = 'sync';"
            "UPDATE meta SET value = '2' WHERE key = 'schema'; COMMIT");
    }
}

Store::~Store() {
    if (impl_ && impl_->db) sqlite3_close(impl_->db);
}

bool Store::usable() const {
    return impl_->db != nullptr;
}

bool Store::put(const std::string& kind, const std::string& id, const std::string& parent, std::int64_t sort, const nlohmann::json& body) {
    return usable() && impl_->put(kind.c_str(), id, parent, sort, body);
}

std::optional<nlohmann::json> Store::get(const std::string& kind, const std::string& id) const {
    if (!usable()) return std::nullopt;
    Statement statement(impl_->db, "SELECT body FROM records WHERE kind = ?1 AND id = ?2");
    if (!statement) return std::nullopt;
    bindText(statement.get(), 1, kind);
    bindText(statement.get(), 2, id);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return std::nullopt;
    return bodyOf(statement.get());
}

nlohmann::json Store::list(const std::string& kind, const std::string& parent) const {
    nlohmann::json out = nlohmann::json::array();
    if (!usable()) return out;
    Statement statement(impl_->db, parent.empty()
                                       ? "SELECT body FROM records WHERE kind = ?1 ORDER BY parent, sort, id"
                                       : "SELECT body FROM records WHERE kind = ?1 AND parent = ?2 ORDER BY sort, id");
    if (!statement) return out;
    bindText(statement.get(), 1, kind);
    if (!parent.empty()) bindText(statement.get(), 2, parent);
    while (sqlite3_step(statement.get()) == SQLITE_ROW) {
        auto body = bodyOf(statement.get());
        if (body) out.push_back(std::move(*body));
    }
    return out;
}

void Store::remove(const std::string& kind, const std::string& id) {
    if (!usable()) return;
    Statement statement(impl_->db, "DELETE FROM records WHERE kind = ?1 AND id = ?2");
    if (!statement) return;
    bindText(statement.get(), 1, kind);
    bindText(statement.get(), 2, id);
    sqlite3_step(statement.get());
}

void Store::batch(const std::function<void()>& work) {
    if (!usable()) return;
    if (batching_) {
        work();
        return;
    }
    batching_ = true;
    impl_->run("BEGIN IMMEDIATE");
    try {
        work();
    } catch (...) {
        impl_->run("ROLLBACK");
        batching_ = false;
        throw;
    }
    impl_->run("COMMIT");
    batching_ = false;
}

void Store::removeKind(const std::string& kind) {
    if (!usable()) return;
    Statement statement(impl_->db, "DELETE FROM records WHERE kind = ?1");
    if (!statement) return;
    bindText(statement.get(), 1, kind);
    sqlite3_step(statement.get());
}

void Store::setMeta(const std::string& key, const std::string& value) {
    if (!usable()) return;
    Statement statement(impl_->db, "INSERT OR REPLACE INTO meta(key, value) VALUES(?1, ?2)");
    if (!statement) return;
    bindText(statement.get(), 1, key);
    bindText(statement.get(), 2, value);
    sqlite3_step(statement.get());
}

std::optional<std::string> Store::meta(const std::string& key) const {
    if (!usable()) return std::nullopt;
    Statement statement(impl_->db, "SELECT value FROM meta WHERE key = ?1");
    if (!statement) return std::nullopt;
    bindText(statement.get(), 1, key);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return std::nullopt;
    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0));
    return std::string(text ? text : "");
}

nlohmann::json Store::search(const std::string& query, const std::string& channel, std::size_t limit) const {
    nlohmann::json found = nlohmann::json::array();
    if (!usable() || query.empty() || limit == 0) return found;
    // The LIKE pattern is the query as it is written inside the stored JSON, with its wildcards escaped. It only narrows the rows; the
    // text itself is checked below, so a match can't come from a field other than the content.
    const std::string quoted = nlohmann::json(query).dump();
    std::string escaped;
    for (const char c : quoted.substr(1, quoted.size() - 2)) {
        if (c == '%' || c == '_' || c == '\\') escaped += '\\';
        escaped += c;
    }
    Statement statement(impl_->db,
                        "SELECT channel, body FROM messages WHERE body LIKE ?1 ESCAPE '\\' AND (?2 = '' OR channel = ?2) ORDER BY sort DESC");
    if (!statement) return found;
    bindText(statement.get(), 1, "%" + escaped + "%");
    bindText(statement.get(), 2, channel);
    const auto fold = [](std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return text;
    };
    const std::string wanted = fold(query);
    while (found.size() < limit && sqlite3_step(statement.get()) == SQLITE_ROW) {
        const auto* channelText = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0));
        const std::string owner = channelText ? channelText : "";
        auto body = bodyOf(statement.get(), 1);
        if (!body || !body->is_object() || !body->contains("content") || !(*body)["content"].is_string()) continue;
        if (fold((*body)["content"].get<std::string>()).find(wanted) == std::string::npos) continue;
        (*body)["channelId"] = owner;
        found.push_back(std::move(*body));
    }
    return found;
}

nlohmann::json Store::load(const std::string& channel) const {
    if (!usable()) return nlohmann::json::array();
    return impl_->collect("SELECT body FROM messages WHERE channel = ?1 ORDER BY sort ASC LIMIT ?2", channel, 0, false,
                          static_cast<std::size_t>(impl_->messageLimit), false);
}

nlohmann::json Store::before(const std::string& channel, const std::string& messageId, std::size_t limit) const {
    if (!usable()) return nlohmann::json::array();
    sqlite3_int64 key = std::numeric_limits<sqlite3_int64>::max();
    if (!messageId.empty() && !sortKey(messageId, key)) return nlohmann::json::array();
    return impl_->collect("SELECT body FROM messages WHERE channel = ?1 AND sort < ?2 ORDER BY sort DESC LIMIT ?3", channel, key, true, limit, true);
}

nlohmann::json Store::after(const std::string& channel, const std::string& messageId, std::size_t limit) const {
    if (!usable()) return nlohmann::json::array();
    sqlite3_int64 key = 0;
    if (!sortKey(messageId, key)) return nlohmann::json::array();
    return impl_->collect("SELECT body FROM messages WHERE channel = ?1 AND sort > ?2 ORDER BY sort ASC LIMIT ?3", channel, key, true, limit, false);
}

std::optional<std::string> Store::newest(const std::string& channel) const {
    if (!usable()) return std::nullopt;
    Statement statement(impl_->db, "SELECT body FROM messages WHERE channel = ?1 ORDER BY sort DESC LIMIT 1");
    if (!statement) return std::nullopt;
    bindText(statement.get(), 1, channel);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return std::nullopt;
    const auto body = bodyOf(statement.get());
    if (!body || !body->contains("id") || !(*body)["id"].is_string()) return std::nullopt;
    return (*body)["id"].get<std::string>();
}

void Store::storeLatest(const std::string& channel, const nlohmann::json& messages) {
    if (!usable() || !messages.is_array()) return;
    impl_->run("BEGIN IMMEDIATE");
    if (messages.empty()) {
        Statement clear(impl_->db, "DELETE FROM messages WHERE channel = ?1");
        if (clear) {
            bindText(clear.get(), 1, channel);
            sqlite3_step(clear.get());
        }
    } else {
        const bool firstHasId = messages[0].is_object() && messages[0].contains("id") && messages[0]["id"].is_string();
        sqlite3_int64 oldest = 0;
        if (!firstHasId || !sortKey(messages[0]["id"].get<std::string>(), oldest)) {
            impl_->run("ROLLBACK");
            return;
        }
        Statement newest(impl_->db, "SELECT MAX(sort) FROM messages WHERE channel = ?1");
        bool hasRows = false;
        sqlite3_int64 newestCached = 0;
        if (newest) {
            bindText(newest.get(), 1, channel);
            if (sqlite3_step(newest.get()) == SQLITE_ROW && sqlite3_column_type(newest.get(), 0) != SQLITE_NULL) {
                hasRows = true;
                newestCached = sqlite3_column_int64(newest.get(), 0);
            }
        }
        // Stored messages from the page's oldest one on are replaced, so deleted ones go. Stored messages that end before the page starts
        // leave a gap, so they are all dropped.
        const bool gap = hasRows && newestCached < oldest;
        Statement drop(impl_->db, gap ? "DELETE FROM messages WHERE channel = ?1" : "DELETE FROM messages WHERE channel = ?1 AND sort >= ?2");
        if (drop) {
            bindText(drop.get(), 1, channel);
            if (!gap) sqlite3_bind_int64(drop.get(), 2, oldest);
            sqlite3_step(drop.get());
        }
        impl_->upsert(channel, messages);
    }
    impl_->setComplete(channel, true);
    impl_->prune(channel);
    impl_->run("COMMIT");
}

void Store::storeOlder(const std::string& channel, const nlohmann::json& messages) {
    if (!usable()) return;
    impl_->run("BEGIN IMMEDIATE");
    impl_->upsert(channel, messages);
    impl_->prune(channel);
    impl_->run("COMMIT");
}

void Store::appendLive(const std::string& channel, const nlohmann::json& message) {
    if (!usable() || !complete(channel)) return;
    impl_->run("BEGIN IMMEDIATE");
    impl_->upsert(channel, nlohmann::json::array({message}));
    impl_->prune(channel);
    impl_->run("COMMIT");
}

void Store::updateExisting(const std::string& channel, const nlohmann::json& message) {
    if (!usable() || !message.is_object() || !message.contains("id") || !message["id"].is_string()) return;
    sqlite3_int64 key = 0;
    if (!sortKey(message["id"].get<std::string>(), key)) return;
    nlohmann::json current;
    if (impl_->find(channel, key, current)) impl_->write(channel, key, message);
}

void Store::removeMessage(const std::string& channel, const std::string& id) {
    if (!usable()) return;
    sqlite3_int64 key = 0;
    if (!sortKey(id, key)) return;
    Statement statement(impl_->db, "DELETE FROM messages WHERE channel = ?1 AND sort = ?2");
    if (!statement) return;
    bindText(statement.get(), 1, channel);
    sqlite3_bind_int64(statement.get(), 2, key);
    sqlite3_step(statement.get());
}

void Store::applyReaction(const std::string& channel, const std::string& id, const nlohmann::json& change) {
    if (!usable()) return;
    sqlite3_int64 key = 0;
    nlohmann::json message;
    if (!sortKey(id, key) || !impl_->find(channel, key, message)) return;
    message["reactions"] = reactions::applyChange(message.value("reactions", nlohmann::json::array()), change);
    impl_->write(channel, key, message);
}

void Store::markAllIncomplete() {
    if (usable()) impl_->run("UPDATE records SET body = '{\"complete\":false}' WHERE kind = 'sync'");
}

bool Store::complete(const std::string& channel) const {
    const auto sync = get("sync", channel);
    return sync && sync->value("complete", false);
}

void Store::clear() {
    if (usable()) impl_->run("BEGIN IMMEDIATE; DELETE FROM messages; DELETE FROM records; DELETE FROM meta WHERE key <> 'schema'; COMMIT");
}

std::int64_t Store::count(const std::string& channel) const {
    if (!usable()) return 0;
    Statement statement(impl_->db, "SELECT COUNT(*) FROM messages WHERE channel = ?1");
    if (!statement) return 0;
    bindText(statement.get(), 1, channel);
    return sqlite3_step(statement.get()) == SQLITE_ROW ? sqlite3_column_int64(statement.get(), 0) : 0;
}

}  // namespace discord

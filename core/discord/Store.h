// The local store: the one copy of Discord content the program keeps. It's a SQLite database, so the program's own memory holds only what
// it is working on at the moment. Two kinds of data live in it:
//
//   records   Small JSON objects under a kind and an id: servers, channels, conversations, permission inputs, read positions and mute
//             settings. Each has a parent (a server's id, or "@dm" for conversations) and a sort key, so a list reads in order.
//   messages  The messages of each channel, keyed by id and ordered by age, so a window of them can be read without loading the rest.
//
// The store keeps at most `messageLimit` messages per channel and drops the oldest first. A channel's messages are trusted as complete
// from its newest one back only while `sync` says so (see Store::storeLatest). The database file is created by the caller with owner-only
// permissions, since it holds message content. ":memory:" gives a store that is kept in memory, for tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace discord {

class Store {
public:
    // The most messages kept for one channel, unless the caller asks for a different limit.
    static constexpr std::int64_t kDefaultMessageLimit = 5000;

    explicit Store(const std::string& path, std::int64_t messageLimit = kDefaultMessageLimit);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    // False when the database couldn't be opened or its schema couldn't be set up. Every call then does nothing.
    bool usable() const;

    // Records. `kind` names what the record is ("guild", "channel", "read", ...), `id` is unique within its kind, `parent` groups records
    // for listing (a server's channels share its id), and `sort` orders them within a parent.
    bool put(const std::string& kind, const std::string& id, const std::string& parent, std::int64_t sort, const nlohmann::json& body);
    std::optional<nlohmann::json> get(const std::string& kind, const std::string& id) const;
    // Every record of a kind under a parent, in sort order. An empty parent lists every record of the kind, grouped by parent.
    nlohmann::json list(const std::string& kind, const std::string& parent = std::string()) const;
    void remove(const std::string& kind, const std::string& id);
    void removeKind(const std::string& kind);
    // Runs `work` as one transaction, so the writes it makes are committed together. Each write on its own waits for a disk sync. Inside
    // another batch, `work` joins that transaction.
    void batch(const std::function<void()>& work);

    // Settings the store keeps about itself, such as the signed-in user's id.
    void setMeta(const std::string& key, const std::string& value);
    std::optional<std::string> meta(const std::string& key) const;

    // Messages of a channel, oldest first.
    nlohmann::json load(const std::string& channel) const;
    // The messages before `before` (or the newest ones when `before` is empty), oldest first, at most `limit`.
    nlohmann::json before(const std::string& channel, const std::string& messageId, std::size_t limit) const;
    // The messages after `after`, oldest first, at most `limit`.
    nlohmann::json after(const std::string& channel, const std::string& messageId, std::size_t limit) const;
    // The newest message stored for a channel, or empty when there is none.
    std::optional<std::string> newest(const std::string& channel) const;
    // Stored messages whose text contains `query`, ignoring ASCII case, newest first, at most `limit`. An empty `channel` searches every
    // channel. Each message is given the id of its channel as "channelId". Only the text counts: an author's name doesn't match.
    nlohmann::json search(const std::string& query, const std::string& channel, std::size_t limit) const;

    // A page fetched as the newest messages of the channel, oldest first. It replaces what it covers and marks the channel complete. A
    // page that starts after the stored messages end would leave a gap, so the channel's messages are emptied first.
    void storeLatest(const std::string& channel, const nlohmann::json& messages);
    // A page of older messages, oldest first.
    void storeOlder(const std::string& channel, const nlohmann::json& messages);
    // A message just created. It's stored only when the channel is complete, so a new message never lands after a gap.
    void appendLive(const std::string& channel, const nlohmann::json& message);
    // An edit. It changes a stored message, and doesn't add one.
    void updateExisting(const std::string& channel, const nlohmann::json& message);
    void removeMessage(const std::string& channel, const std::string& id);
    // A reaction change, as reactions::applyChange describes it.
    void applyReaction(const std::string& channel, const std::string& id, const nlohmann::json& change);
    // After the gateway connects again without resuming, events may have been missed: no channel is trusted as complete until its newest
    // page is fetched again.
    void markAllIncomplete();
    bool complete(const std::string& channel) const;

    // Removes everything: records, messages and settings.
    void clear();
    // The number of messages stored for a channel.
    std::int64_t count(const std::string& channel) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool batching_ = false;
};

}  // namespace discord

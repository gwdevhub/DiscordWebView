// The read-only Discord calls the page needs: servers, channels and messages. The responses are turned into the shapes the page draws,
// and nothing else from them is kept. The HTTP itself is in Http.*.cpp, which is per platform.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Http.h"

namespace discord {

using Json = nlohmann::json;

// Discord's ids are numbers, and they're only ever used as text. Anything that isn't all digits is refused before it's put in a path.
bool isSnowflake(const std::string& text);

// The address of an API path, for example "/users/@me/guilds".
std::string apiUrl(const std::string& path);

// The message for a status Discord answered with, when it isn't a success.
std::string errorForStatus(int status);

// Maps each response to the page's shapes. A response that isn't the expected shape maps to an empty list, not an error.
Json guilds(const Json& response);
// The active threads of a server: Discord's reply wraps them in a list, and each is mapped like a channel.
Json threads(const Json& response);
// The threads of a server with `thread` added, or replacing the one with its id.
Json upsertThread(const Json& list, const Json& thread);
// The threads of a server without the one with `id`.
Json removeThread(const Json& list, const std::string& id);
// True when a thread's data says it is archived, so it is no longer active.
bool threadArchived(const Json& thread);
Json channels(const Json& response);
Json messages(const Json& response);

// The server list in the order the user arranged it, from the gateway's READY: folders and single servers, in the rail's order. Each
// entry has "id" (null for a single server), "name", "color" (null when none) and "guildIds". Empty when READY has no layout.
Json guildLayout(const Json& ready);

// The direct and group conversations, as the home screen lists them. Other channel kinds are left out.
Json directMessages(const Json& response);

// The name the page shows for the signed-in user: the display name when there is one.
Json me(const Json& response);

// A reaction event from the gateway as a change to a message's reactions: {op, emoji, emojiUrl, me}, where op is "add", "remove",
// "clear" or "clearEmoji" (see reactions::applyChange). `me` is whether the event is the signed-in user's own reaction. Null for an event
// that isn't a reaction change, or that is malformed.
// The body of a new message: its text, and the message it replies to when `replyTo` is not empty.
std::string newMessageBody(const std::string& content, const std::string& replyTo);

// Files sent with one message: at most this many, and this many bytes in all. Discord refuses more.
constexpr std::size_t kMaxUploadFiles = 10;
constexpr std::size_t kMaxUploadBytes = 10 * 1024 * 1024;
// True when a message's files are within those limits.
bool validUpload(std::size_t count, std::size_t totalBytes);
// A file name that is safe to put in a request: letters, digits, dots, dashes and underscores, never starting with a dot.
std::string safeFileName(const std::string& name);
// A content type that is safe to put in a request: the usual type/subtype characters only. Anything else is an octet stream.
std::string safeContentType(const std::string& type);
// The JSON of a message with files: its text, the message it replies to when `replyTo` is not empty, and the file names in order.
std::string uploadPayload(const std::string& content, const std::string& replyTo, const std::vector<std::string>& names);
// Decodes standard base64 with its padding. False for anything else, including whitespace.
bool decodeBase64(const std::string& text, std::string& out);

// Files are previewed up to this many bytes.
constexpr std::size_t kPreviewBytes = 64 * 1024;
// True for a link to a file attached to a message: Discord's attachment path on its CDN.
bool isAttachmentUrl(const std::string& url);
// Drops the bytes of a character cut short at the end, so the rest is whole characters.
std::string completeCharacters(const std::string& bytes);
// True when the bytes are text: no NUL bytes, and UTF-8 with every character whole.
bool isTextBytes(const std::string& bytes);

// The body of an edited message: its new text.
std::string editMessageBody(const std::string& content);
// The address of a message in a channel, for changing or deleting it.
std::string messagePath(const std::string& channel, const std::string& message);

// The address of a reaction by the user: `emoji` is a unicode emoji, which is percent-encoded in the address.
std::string reactionPath(const std::string& channel, const std::string& message, const std::string& emoji);
// True for a unicode emoji the page may react with: some text, at most 64 bytes, with no control characters.
bool validReactionEmoji(const std::string& emoji);

// Discord's limit on a message, in characters.
constexpr std::size_t kMaxMessageCharacters = 2000;
// True for text Discord will take as a message: some characters, not all whitespace, at most the limit.
bool validMessageText(const std::string& text);

Json reactionChange(const std::string& type, const Json& data, const std::string& selfId);

}  // namespace discord

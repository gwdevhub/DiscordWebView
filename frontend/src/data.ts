// The data the page asks the host for. The host answers from its own state; the page keeps only what's on screen. The token itself
// never comes back to the page.
import { call } from "./host";
import type { AccountState, Channel, DirectMessage, Guild, GuildFolder, Message, MemberListView, SearchHit } from "./model";

export const getAccount = () => call<AccountState>("accountState");
export const connectAccount = (token: string) => call<AccountState>("connectAccount", token);
export const disconnectAccount = () => call<AccountState>("disconnectAccount");

export const markRead = (channelId: string) => call<null>("markRead", channelId);
// Adds (add) or removes the user's own reaction to a message. The change comes back through the gateway, which updates the message.
export const setReaction = (channelId: string, messageId: string, emoji: string, add: boolean) =>
  call<null>("reaction", channelId, messageId, emoji, add);
// The pinned messages of a channel, oldest first, and the active threads of a server.
export const getPins = (channelId: string) => call<Message[]>("pins", channelId);
export const getThreads = (guildId: string) => call<Channel[]>("threads", guildId);
// Messages kept on this computer whose text contains the query, newest first. A channel id limits the search to that channel.
export const searchMessages = (query: string, channelId?: string) => call<SearchHit[]>("searchMessages", query, channelId ?? "");
// The member list of a channel's server, from the first row to the given one. The page is told when it changes.
export const getMemberList = (guildId: string, channelId: string, end: number) =>
  call<MemberListView>("memberList", guildId, channelId, end);
// Sends a message as the user, optionally as a reply. The answer is the sent message, as the page draws the channel's messages.
export const sendMessage = (channelId: string, content: string, replyTo?: string) =>
  call<Message>("sendMessage", channelId, content, replyTo ?? null);
// Changes the text of the user's own message. The answer is the changed message.
export const editMessage = (channelId: string, messageId: string, content: string) => call<Message>("editMessage", channelId, messageId, content);
// Sends a message with files: each is its name, its type and its bytes in base64. The text may be empty when there are files.
export const sendMessageWithFiles = (channelId: string, content: string, replyTo: string | undefined, files: { name: string; type: string; data: string }[]) =>
  call<Message>("sendMessageWithFiles", channelId, content, replyTo ?? null, files);
// The start of a file attached to a message, as text: up to 64 KB, and whether the file is longer. Files that aren't text are refused.
export const previewFile = (url: string) => call<{ text: string; truncated: boolean }>("previewFile", url);
// The card of a web link: its title, description, picture and site, read from the page. Refused when the link can't be read.
export const linkPreview = (url: string) => call<{ title: string; description: string; image: string; site: string }>("linkPreview", url);
// Deletes the user's own message.
export const deleteMessage = (channelId: string, messageId: string) => call<null>("deleteMessage", channelId, messageId);
export const getMe = () => call<{ id: string; name: string; avatarUrl: string }>("me");
export const getDirectMessages = () => call<DirectMessage[]>("directMessages");
export const getGuilds = () => call<Guild[]>("guilds");
// The server order and folders from the last connection, or none. The live order replaces it when it arrives.
export const getCachedLayout = () => call<GuildFolder[]>("cachedLayout");
export const getChannels = (guildId: string) => call<Channel[]>("channels", guildId);
// The newest messages the host holds for a channel, oldest first. They are shown at once; the newest messages are then fetched.
export const getCachedMessages = (channelId: string) => call<Message[]>("cachedMessages", channelId);
// The messages the host holds before or after one message, oldest first, without asking Discord.
export const getStoredMessages = (channelId: string, anchor: string, direction: "before" | "after") =>
  call<Message[]>("storedMessages", channelId, anchor, direction);
// The newest messages of a channel, or the page of messages before `before` when it is given. Oldest first.
export const getMessages = (channelId: string, before?: string) =>
  before === undefined ? call<Message[]>("messages", channelId) : call<Message[]>("messages", channelId, before);

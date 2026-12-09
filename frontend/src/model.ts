// The shapes the host sends. Snowflakes are strings: a 64-bit id doesn't fit a JavaScript number.

export interface Guild {
  // A picture from Discord's image host, or empty when the server has none.
  iconUrl: string;
  id: string;
  name: string;
}

export interface Channel {
  id: string;
  name: string;
  // Discord's channel type number. Categories group the channels below them.
  kind: number;
  position: number;
  parentId: string | null;
}

export interface Reaction {
  // The emoji as text: the unicode character, or the name of a custom emoji.
  emoji: string;
  // A custom emoji's picture, or empty for a unicode emoji.
  emojiUrl: string;
  count: number;
  me: boolean;
}

// A file on a message. Its picture size is kept so the page can reserve the space before the picture loads.
export interface Attachment {
  filename: string;
  url: string;
  contentType: string;
  size: number;
  width: number;
  height: number;
}

export interface MessageSticker {
  name: string;
  url: string;
}

// The message a reply points at: its author and the start of its text.
export interface Reply {
  authorName: string;
  content: string;
}

// A user mentioned in a message, with the name to show for them.
export interface MentionedUser {
  id: string;
  name: string;
}

export interface Embed {
  title: string;
  description: string;
  url: string;
  // Colour as 0xRRGGBB, or null when the embed has none.
  color: number | null;
  image: string;
  footer: string;
}

// A group in a server's member list: online, offline, or a role that is shown apart. Count is every member in it, not only those loaded.
export interface MemberGroup {
  id: string;
  name: string;
  count: number;
}

// A member row: its name, its avatar's hash, the group it sits in, and its colour (0 when it has none).
export interface MemberRow {
  id: string;
  name: string;
  avatar: string;
  groupId: string;
  color: number;
}

export interface MemberListView {
  groups: MemberGroup[];
  members: MemberRow[];
}

// A stored message that matched a search, with the id of the channel or conversation it is in.
export interface SearchHit extends Message {
  channelId: string;
}

// The thread a message started: its name and how many messages it has.
export interface MessageThread {
  id: string;
  name: string;
  messageCount: number;
}

export interface Message {
  authorAvatarUrl: string;
  id: string;
  // The author's user id: a message is the signed-in user's own when it matches.
  authorId: string;
  authorName: string;
  content: string;
  timestamp: string;
  edited: boolean;
  reactions: Reaction[];
  embeds: Embed[];
  attachments: Attachment[];
  stickers: MessageSticker[];
  mentions: MentionedUser[];
  mentionEveryone: boolean;
  reply: Reply | null;
  // The thread this message started, if any.
  thread: MessageThread | null;
}

export const CATEGORY = 4;
// Text-like channels: text, announcement, and the thread kinds that can hold messages.
export const isTextChannel = (channel: Channel): boolean =>
  channel.kind === 0 || channel.kind === 5 || (channel.kind >= 10 && channel.kind <= 12);
// Channels the list shows that the page can't open yet: voice, stage and forum channels.
export const isOtherChannel = (channel: Channel): boolean => channel.kind === 2 || channel.kind === 13 || channel.kind === 15;

// What the page may know about the connected account: whether there is one, and a hint of its token (its last four characters).
export interface AccountState {
  connected: boolean;
  hint: string;
}

// A direct message (kind 1) or group conversation (kind 3) on the home screen.
export interface DirectMessage {
  // The other person's picture, or the group's icon. Empty when there is none.
  iconUrl: string;
  id: string;
  name: string;
  kind: number;
}

// A folder of servers, or a single server (id null), in the order the user arranged them.
export interface GuildFolder {
  id: string | null;
  name: string;
  color: number | null;
  guildIds: string[];
}

// One item in the server rail: a server, or a folder that opens to show its servers.
export type RailEntry =
  | { kind: "guild"; guild: Guild }
  | { kind: "folder"; id: string; name: string; color: number | null; guilds: Guild[] };

// The rail in the user's order. Servers that aren't in any folder come last, in the order they were listed.
export function railEntries(guilds: Guild[], folders: GuildFolder[]): RailEntry[] {
  const byId = new Map(guilds.map((guild) => [guild.id, guild]));
  const placed = new Set<string>();
  const entries: RailEntry[] = [];
  for (const folder of folders) {
    const found = folder.guildIds.map((id) => byId.get(id)).filter((guild): guild is Guild => guild !== undefined && !placed.has(guild.id));
    found.forEach((guild) => placed.add(guild.id));
    if (folder.id === null) {
      if (found.length > 0) entries.push({ kind: "guild", guild: found[0] });
    } else if (found.length > 0) {
      entries.push({ kind: "folder", id: folder.id, name: folder.name, color: folder.color, guilds: found });
    }
  }
  for (const guild of guilds) {
    if (!placed.has(guild.id)) entries.push({ kind: "guild", guild });
  }
  return entries;
}

// One channel or server with messages the user hasn't read: whether it is unread, and how many mentions wait in it.
export interface UnreadEntry {
  id: string;
  unread: boolean;
  mentions: number;
}

// The unread channels and servers, sent by the host. Anything not listed is read.
export interface UnreadSnapshot {
  channels: UnreadEntry[];
  guilds: UnreadEntry[];
}

// A change from the live connection, for the open channel.
export type LiveMessage =
  | { op: "create"; channelId: string; message: Message }
  | { op: "update"; channelId: string; message: Message }
  | { op: "delete"; channelId: string; id: string };

// The most messages the page holds for the open channel. The rest stay in the store: older ones are read back when the user scrolls to the
// top, and newer ones when the user scrolls back down. The window is the only copy of them on the page.
export const WINDOW_SIZE = 150;

// The messages after a live change: a new one is added at the end, an edit replaces its message, and a deletion removes it.
// A change to one message's reactions, from the gateway. The host sends the same change to the cache, so both stay the same.
export interface ReactionChange {
  op: "add" | "remove" | "clear" | "clearEmoji";
  emoji: string;
  emojiUrl: string;
  me: boolean;
}

export interface ReactionEvent {
  channelId: string;
  messageId: string;
  change: ReactionChange;
}

// Applies a change to a reaction list. Emoji are matched by their picture when they have one, and by name otherwise. This follows the
// host's reactions::applyChange, so the page and the cache end up with the same reactions.
export function applyReactionChange(reactions: Reaction[], change: ReactionChange): Reaction[] {
  if (change.op === "clear") return [];
  const keyOf = (reaction: Reaction) => reaction.emojiUrl || reaction.emoji;
  const key = change.emojiUrl || change.emoji;
  if (change.op === "clearEmoji") return reactions.filter((reaction) => keyOf(reaction) !== key);
  const index = reactions.findIndex((reaction) => keyOf(reaction) === key);
  if (index === -1) {
    return change.op === "add" ? [...reactions, { emoji: change.emoji, emojiUrl: change.emojiUrl, count: 1, me: change.me }] : reactions;
  }
  const reaction = reactions[index];
  if (change.op === "add") {
    return reactions.map((item, i) => (i === index ? { ...item, count: item.count + 1, me: item.me || change.me } : item));
  }
  if (reaction.count <= 1) return reactions.filter((_, i) => i !== index);
  return reactions.map((item, i) => (i === index ? { ...item, count: item.count - 1, me: change.me ? false : item.me } : item));
}

// Applies a reaction change to the message it is for, and leaves every other message as it is.
export function applyReaction(list: Message[], messageId: string, change: ReactionChange): Message[] {
  return list.map((message) => (message.id === messageId ? { ...message, reactions: applyReactionChange(message.reactions, change) } : message));
}

// Compares two message ids: Discord's ids are numbers, so a longer id is newer, and equal lengths compare by their digits.
export function compareIds(a: string, b: string): number {
  return a.length !== b.length ? a.length - b.length : a < b ? -1 : a > b ? 1 : 0;
}

// The messages after a fresh copy of a channel's newest page. The page replaces what it covers, so a message deleted on Discord goes, and
// older messages that were loaded before stay in front of it.
export function mergeLatest(current: Message[], fetched: Message[]): Message[] {
  if (fetched.length === 0) return [];
  const oldest = fetched[0].id;
  return [...current.filter((message) => compareIds(message.id, oldest) < 0), ...fetched].slice(-WINDOW_SIZE);
}

// Adds an older page in front of the window. When the window grows past its size, the newest messages are dropped; `trimmed` says so,
// because the window then no longer reaches the newest message.
export function addOlder(list: Message[], older: Message[]): { messages: Message[]; trimmed: boolean } {
  const known = new Set(list.map((message) => message.id));
  const combined = [...older.filter((message) => !known.has(message.id)), ...list];
  return combined.length > WINDOW_SIZE
    ? { messages: combined.slice(0, WINDOW_SIZE), trimmed: true }
    : { messages: combined, trimmed: false };
}

// Adds a newer page after the window, when the user has scrolled back down. The oldest messages are dropped if the window grows past its size.
export function addNewer(list: Message[], newer: Message[]): Message[] {
  const known = new Set(list.map((message) => message.id));
  return [...list, ...newer.filter((message) => !known.has(message.id))].slice(-WINDOW_SIZE);
}

// A live change to the window. While the window doesn't reach the newest message, a new message is left to the store and fetched when
// the user scrolls down.
export function applyLive(list: Message[], event: LiveMessage, atNewest: boolean): Message[] {
  switch (event.op) {
    case "create":
      if (!atNewest) return list;
      if (list.some((message) => message.id === event.message.id)) return list;
      return [...list, event.message].slice(-WINDOW_SIZE);
    case "update":
      return list.map((message) => (message.id === event.message.id ? event.message : message));
    case "delete":
      return list.filter((message) => message.id !== event.id);
  }
}

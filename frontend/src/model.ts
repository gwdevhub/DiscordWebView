// The shapes the host sends. Snowflakes are strings: a 64-bit id doesn't fit a JavaScript number.

export interface Guild {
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
  emoji: string;
  count: number;
  me: boolean;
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

export interface Message {
  id: string;
  authorName: string;
  content: string;
  timestamp: string;
  edited: boolean;
  reactions: Reaction[];
  embeds: Embed[];
}

export const CATEGORY = 4;
// Text-like channels: text, announcement, and the thread kinds that can hold messages.
export const isTextChannel = (channel: Channel): boolean =>
  channel.kind === 0 || channel.kind === 5 || (channel.kind >= 10 && channel.kind <= 13);

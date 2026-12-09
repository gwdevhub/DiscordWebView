// Mention completion for the composer, as Discord does it: typing "@" and some letters offers the people who can be mentioned. A picked
// name is written as "@Name" in the box, and sent as the user's id (<@id>) so Discord makes it a real mention.

import type { Message, MemberRow } from "./model";

export interface Candidate {
  id: string;
  name: string;
}

export interface ActiveMention {
  // Where the "@" is in the text.
  start: number;
  // What has been typed after the "@", up to the caret.
  query: string;
}

// The people to offer: those who posted in the open channel, and the loaded member rows. Each person appears once, by id.
export function candidatesFrom(messages: Message[], members: MemberRow[] | null): Candidate[] {
  const seen = new Map<string, Candidate>();
  const add = (id: string, name: string) => {
    if (id && name && !seen.has(id)) seen.set(id, { id, name });
  };
  for (const message of messages) add(message.authorId, message.authorName);
  for (const member of members ?? []) add(member.id, member.name);
  return [...seen.values()];
}

// The mention being typed at the caret, or null. The "@" must start the text or follow a space, and nothing after it may be a space.
export function activeMention(text: string, caret: number): ActiveMention | null {
  const before = text.slice(0, caret);
  const at = before.lastIndexOf("@");
  if (at < 0) return null;
  if (at > 0 && !/\s/.test(before[at - 1])) return null;
  const query = before.slice(at + 1);
  if (/\s/.test(query)) return null;
  return { start: at, query };
}

// The candidates whose names match the query: names starting with it first, then names containing it. Case is ignored.
export function matchesFor(query: string, candidates: Candidate[], limit = 8): Candidate[] {
  const wanted = query.toLowerCase();
  const starts = candidates.filter((c) => c.name.toLowerCase().startsWith(wanted));
  const inside = candidates.filter((c) => !c.name.toLowerCase().startsWith(wanted) && c.name.toLowerCase().includes(wanted));
  return [...starts, ...inside].slice(0, limit);
}

// The text with the typed mention replaced by "@Name ", and the caret placed after it.
export function insertMention(text: string, mention: ActiveMention, caret: number, name: string): { text: string; caret: number } {
  const insert = `@${name} `;
  const next = text.slice(0, mention.start) + insert + text.slice(caret);
  return { text: next, caret: mention.start + insert.length };
}

// The text to send: each picked "@Name" that is still in the box becomes <@id>. A name that was edited away is left as it is.
export function wireText(text: string, picked: Candidate[]): string {
  let out = text;
  for (const person of picked) {
    const written = `@${person.name}`;
    const at = out.indexOf(written);
    if (at < 0) continue;
    const after = out.charAt(at + written.length);
    if (after !== "" && !/\s/.test(after)) continue;
    out = out.slice(0, at) + `<@${person.id}>` + out.slice(at + written.length);
  }
  return out;
}

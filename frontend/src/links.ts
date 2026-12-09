// The first web link in a message's text, or null. Links to Discord's own pictures and files are left out: they're shown as attachments.
export function firstWebLink(text: string): string | null {
  const match = /https?:\/\/[^\s<>"]+/i.exec(text);
  if (!match) return null;
  // Punctuation after a link is part of the sentence, not the link.
  const url = match[0].replace(/[).,;:!?'\]]+$/, "");
  if (/^https?:\/\/(cdn\.discordapp\.com|media\.discordapp\.net|discord\.com|discordapp\.com)\//i.test(url)) return null;
  return url;
}

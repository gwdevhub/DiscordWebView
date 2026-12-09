import { Fragment, useState, type ReactNode } from "react";
import { call } from "../host";
import type { MentionedUser } from "../model";
import { isDiscordImage } from "./Avatar";

// Only web addresses are opened, and only in the default browser. Other schemes are shown as plain text.
export function isWebAddress(url: string): boolean {
  return /^https?:\/\//i.test(url);
}

// The markup Discord uses in message text, as one pattern. Each alternative has its own capture groups, read in renderToken.
// Order matters only where two could start at the same place. Each match is handled the same way wherever it sits.
const TOKENS =
  /```([\s\S]+?)```|`([^`\n]+)`|\|\|([\s\S]+?)\|\||<@(&?)!?(\d+)>|<#(\d+)>|<(a?):(\w+):(\d+)>|<t:(-?\d+)(?::([tTdDfFR]))?>|\*\*([\s\S]+?)\*\*|__([\s\S]+?)__|~~([\s\S]+?)~~|\*([^*\n]+?)\*|(?<!\w)_([^_\n]+?)_(?!\w)|(https?:\/\/[^\s<]+)/g;

// Nesting stops here, so a message full of markers can't recurse without limit.
const MAX_DEPTH = 3;

const TIME_STYLES: Record<string, Intl.DateTimeFormatOptions> = {
  t: { timeStyle: "short" },
  T: { timeStyle: "medium" },
  d: { dateStyle: "short" },
  D: { dateStyle: "long" },
  f: { dateStyle: "long", timeStyle: "short" },
  F: { dateStyle: "full", timeStyle: "short" },
  R: { dateStyle: "long", timeStyle: "short" },
};

// Message text as React nodes: mentions, custom emoji, timestamps, the common formatting, and links. Nothing is parsed as HTML.
export function renderText(text: string, mentions: MentionedUser[], depth = 0): ReactNode[] {
  const nodes: ReactNode[] = [];
  let last = 0;
  for (const match of text.matchAll(TOKENS)) {
    const at = match.index ?? 0;
    if (at > last) nodes.push(text.slice(last, at));
    last = at + match[0].length;
    nodes.push(<Fragment key={at}>{renderToken(match, mentions, depth)}</Fragment>);
  }
  if (last < text.length) nodes.push(text.slice(last));
  return nodes;
}

function renderToken(match: RegExpMatchArray, mentions: MentionedUser[], depth: number): ReactNode {
  const [whole, codeBlock, inlineCode, spoiler, roleAmp, userId, channelId, animated, emojiName, emojiId, time, timeStyle, bold, underline, strike, italic, italicUnderscore, url] = match;
  const inner = (content: string) => (depth < MAX_DEPTH ? renderText(content, mentions, depth + 1) : content);

  if (codeBlock !== undefined) {
    // A first line with only a language name is the language, not code.
    const newline = codeBlock.indexOf("\n");
    const code = newline > 0 && /^[\w+#.-]*$/.test(codeBlock.slice(0, newline)) ? codeBlock.slice(newline + 1) : codeBlock;
    return (
      <pre className="my-1 max-w-full overflow-x-auto rounded bg-[#2b2d31] p-2 font-mono text-[13px] leading-5 text-[#dbdee1]">
        <code>{code.replace(/\n+$/, "")}</code>
      </pre>
    );
  }
  if (inlineCode !== undefined) {
    return <code className="rounded bg-[#2b2d31] px-1 font-mono text-[85%] text-[#dbdee1]">{inlineCode}</code>;
  }
  if (spoiler !== undefined) return <Spoiler>{inner(spoiler)}</Spoiler>;
  if (userId !== undefined) {
    // Role mentions come without a name, so they are shown as "@role".
    const name = roleAmp ? "role" : mentions.find((user) => user.id === userId)?.name ?? "unknown user";
    return <Mention>@{name}</Mention>;
  }
  if (channelId !== undefined) return <Mention>#channel</Mention>;
  if (emojiId !== undefined) {
    const picture = `https://cdn.discordapp.com/emojis/${emojiId}.${animated ? "gif" : "webp"}?size=48`;
    if (!isDiscordImage(picture)) return `:${emojiName}:`;
    return (
      <img
        src={picture}
        alt={`:${emojiName}:`}
        loading="lazy"
        decoding="async"
        referrerPolicy="no-referrer"
        className="inline h-[22px] w-[22px] align-[-5px]"
      />
    );
  }
  if (time !== undefined) return <TimeStamp seconds={Number(time)} style={timeStyle ?? "f"} />;
  if (bold !== undefined) return <strong className="font-semibold">{inner(bold)}</strong>;
  if (underline !== undefined) return <u>{inner(underline)}</u>;
  if (strike !== undefined) return <s>{inner(strike)}</s>;
  if (italic !== undefined || italicUnderscore !== undefined) return <em>{inner(italic ?? italicUnderscore ?? "")}</em>;
  if (url !== undefined && isWebAddress(url)) {
    return (
      <button className="text-left text-[#00a8fc] hover:underline" onClick={() => void call("openExternal", url)}>
        {url}
      </button>
    );
  }
  return whole;
}

function Mention({ children }: { children: ReactNode }) {
  return <span className="rounded bg-[#3c4270]/60 px-0.5 font-medium text-[#c9cdfb]">{children}</span>;
}

// A time written in a message, shown in this computer's time zone. A value that isn't a time is shown as written.
function TimeStamp({ seconds, style }: { seconds: number; style: string }) {
  const date = new Date(seconds * 1000);
  if (Number.isNaN(date.getTime())) return `<t:${seconds}>`;
  return (
    <time dateTime={date.toISOString()} className="rounded bg-[#3c4270]/40 px-0.5 text-[#dbdee1]">
      {date.toLocaleString(undefined, TIME_STYLES[style] ?? TIME_STYLES.f)}
    </time>
  );
}

// Spoiler text stays hidden until it is clicked, and then stays shown.
function Spoiler({ children }: { children: ReactNode }) {
  const [shown, setShown] = useState(false);
  return (
    <span
      role="button"
      tabIndex={0}
      aria-expanded={shown}
      onClick={() => setShown(true)}
      onKeyDown={(event) => {
        if (event.key === "Enter" || event.key === " ") setShown(true);
      }}
      className={shown ? "rounded bg-[#1e1f22]/60 px-0.5" : "cursor-pointer select-none rounded bg-[#1e1f22] text-transparent"}
    >
      {children}
    </span>
  );
}

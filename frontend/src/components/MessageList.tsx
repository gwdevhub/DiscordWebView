import type { Embed, Message } from "../model";
import { call } from "../host";

interface Props {
  messages: Message[];
}

// Messages in order, oldest first. Text is drawn as text, never as HTML, so a message can't inject markup.
export function MessageList({ messages }: Props) {
  return (
    <ol className="flex flex-col gap-4 px-4 py-4">
      {messages.map((message) => (
        <li key={message.id} className="flex gap-3">
          <div className="flex h-9 w-9 shrink-0 items-center justify-center rounded-full bg-indigo-600 text-sm font-semibold text-white">
            {message.authorName.slice(0, 1).toUpperCase() || "?"}
          </div>
          <div className="min-w-0 flex-1">
            <div className="flex items-baseline gap-2">
              <span className="font-medium text-zinc-100">{message.authorName}</span>
              <time className="text-xs text-zinc-500" dateTime={message.timestamp}>
                {formatTime(message.timestamp)}
              </time>
            </div>
            {message.content && (
              <p className="whitespace-pre-wrap break-words text-sm text-zinc-200">
                {message.content}
                {message.edited && <span className="ml-1 text-xs text-zinc-500">(edited)</span>}
              </p>
            )}
            {message.embeds.map((embed, index) => (
              <EmbedCard key={index} embed={embed} />
            ))}
            {message.reactions.length > 0 && (
              <div className="mt-1.5 flex flex-wrap gap-1.5">
                {message.reactions.map((reaction, index) => (
                  <span
                    key={index}
                    className={`rounded-md border px-1.5 py-0.5 text-xs ${
                      reaction.me ? "border-indigo-500 bg-indigo-500/20 text-indigo-100" : "border-zinc-700 bg-zinc-800 text-zinc-300"
                    }`}
                  >
                    {reaction.emoji} {reaction.count}
                  </span>
                ))}
              </div>
            )}
          </div>
        </li>
      ))}
    </ol>
  );
}

// Only web addresses are opened, and only in the default browser. Other schemes are shown as plain text.
export function isWebAddress(url: string): boolean {
  return /^https?:\/\//i.test(url);
}

function EmbedCard({ embed }: { embed: Embed }) {
  const color = embed.color === null ? "#4e5058" : `#${embed.color.toString(16).padStart(6, "0")}`;
  return (
    <div className="mt-2 flex max-w-xl overflow-hidden rounded bg-zinc-800" style={{ borderLeft: `4px solid ${color}` }}>
      <div className="min-w-0 flex-1 p-3 text-sm">
        {embed.title &&
          (isWebAddress(embed.url) ? (
            <button
              className="block text-left font-semibold text-sky-400 hover:underline"
              onClick={() => void call("openExternal", embed.url)}
            >
              {embed.title}
            </button>
          ) : (
            <p className="font-semibold text-zinc-100">{embed.title}</p>
          ))}
        {embed.description && <p className="mt-1 whitespace-pre-wrap break-words text-zinc-300">{embed.description}</p>}
        {embed.image && isWebAddress(embed.image) && (
          <img src={embed.image} alt="" referrerPolicy="no-referrer" className="mt-2 max-h-80 rounded" />
        )}
        {embed.footer && <p className="mt-2 text-xs text-zinc-500">{embed.footer}</p>}
      </div>
    </div>
  );
}

function formatTime(timestamp: string): string {
  const date = new Date(timestamp);
  return Number.isNaN(date.getTime()) ? "" : date.toLocaleString(undefined, { dateStyle: "short", timeStyle: "short" });
}

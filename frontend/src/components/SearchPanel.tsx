import { useEffect, useRef, useState } from "react";
import { searchMessages } from "../data";
import type { SearchHit } from "../model";

interface Props {
  // The open channel, which the "Only this channel" choice searches, or null when none is open.
  channelId: string | null;
  // Each channel's and conversation's name, by id, for the results.
  channelNames: Record<string, string>;
  onOpen: (channelId: string) => void;
}

// The search panel: the messages kept on this computer whose text matches what is typed. Only those are searched, so a message Discord
// hasn't sent here yet doesn't show. Picking a result opens its channel.
export function SearchPanel({ channelId, channelNames, onOpen }: Props) {
  const [text, setText] = useState("");
  const [onlyHere, setOnlyHere] = useState(false);
  const [hits, setHits] = useState<SearchHit[] | null>(null);
  const [searching, setSearching] = useState(false);
  const [error, setError] = useState<string | null>(null);
  // Each search has a number, so an answer that comes after a newer search is ignored.
  const latest = useRef(0);

  useEffect(() => {
    const query = text.trim();
    const request = ++latest.current;
    if (query === "") {
      setHits(null);
      setError(null);
      setSearching(false);
      return;
    }
    setSearching(true);
    // Typing waits a moment, so the search runs once the words are settled.
    const timer = setTimeout(() => {
      searchMessages(query, onlyHere && channelId !== null ? channelId : undefined).then(
        (found) => {
          if (request !== latest.current) return;
          setHits(found);
          setError(null);
          setSearching(false);
        },
        (reason: Error) => {
          if (request !== latest.current) return;
          setHits(null);
          setError(reason.message);
          setSearching(false);
        },
      );
    }, 250);
    return () => clearTimeout(timer);
  }, [text, onlyHere, channelId]);

  return (
    <div className="flex flex-col gap-3">
      <input
        type="search"
        aria-label="Search for"
        placeholder="Search messages"
        value={text}
        autoFocus
        onChange={(event) => setText(event.target.value)}
        maxLength={200}
        className="w-full rounded bg-[#1e1f22] px-3 py-2 text-sm text-[#dbdee1] placeholder:text-[#6d6f78] focus:outline-none"
      />
      <label className={`flex items-center gap-2 text-sm ${channelId === null ? "text-[#6d6f78]" : "text-[#b5bac1]"}`}>
        <input type="checkbox" checked={onlyHere} disabled={channelId === null} onChange={(event) => setOnlyHere(event.target.checked)} />
        Only this channel
      </label>
      {error !== null && <p role="alert" className="text-sm text-[#f23f43]">{error}</p>}
      {text.trim() === "" && (
        <p className="text-sm text-[#949ba4]">Searches the messages kept on this computer. Only the messages already loaded are searched.</p>
      )}
      {text.trim() !== "" && hits === null && searching && <p className="text-sm text-[#949ba4]">Searching…</p>}
      {hits !== null && hits.length === 0 && !searching && <p className="text-sm text-[#949ba4]">No messages match.</p>}
      {hits !== null && hits.length > 0 && (
        <ol aria-label="Search results" className="flex flex-col gap-1">
          {hits.map((hit) => (
            <li key={`${hit.channelId}-${hit.id}`}>
              <button
                type="button"
                onClick={() => onOpen(hit.channelId)}
                className="flex w-full flex-col gap-0.5 rounded px-2 py-2 text-left hover:bg-[#35373c]"
              >
                <span className="flex items-baseline gap-2 text-xs text-[#949ba4]">
                  <span className="truncate text-[#b5bac1]">{channelNames[hit.channelId] ?? "Conversation"}</span>
                  <span className="shrink-0">{new Date(hit.timestamp).toLocaleString([], { dateStyle: "short", timeStyle: "short" })}</span>
                </span>
                <span className="text-sm font-medium text-[#dbdee1]">{hit.authorName}</span>
                <span className="line-clamp-3 whitespace-pre-wrap break-words text-sm text-[#dbdee1]">{hit.content}</span>
              </button>
            </li>
          ))}
        </ol>
      )}
    </div>
  );
}

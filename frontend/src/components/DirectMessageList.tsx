import type { DirectMessage, UnreadEntry } from "../model";
import { useRef } from "react";
import { useWindowed } from "../useWindowed";
import { Avatar } from "./Avatar";
import { MentionBadge } from "./MentionBadge";

interface Props {
  conversations: DirectMessage[];
  selected: string | null;
  // Conversations with unread messages, by id.
  unread: Map<string, UnreadEntry>;
  onSelect: (id: string) => void;
}

// The home screen's left column: the direct and group conversations, in the order Discord sends them.
export function DirectMessageList({ conversations, selected, unread, onSelect }: Props) {
  const scroller = useRef<HTMLDivElement>(null);
  const keys = conversations.map((conversation) => conversation.id);
  // A row is 44 pixels: the 32-pixel picture and 6 pixels of padding above and below.
  const view = useWindowed(keys, 44, scroller);
  return (
    <aside aria-label="Direct messages" className="flex min-h-0 flex-1 flex-col">
      <div className="shrink-0 px-2 pt-3">
        <div aria-hidden className="flex h-8 items-center rounded bg-[#1e1f22] px-2 text-[13px] text-[#949ba4]">
          Find or start a conversation
        </div>
      </div>
      <h2 className="shrink-0 px-2 pt-5 pb-1 text-xs font-semibold uppercase tracking-wide text-[#949ba4]">Direct messages</h2>
      <div ref={scroller} onScroll={view.onScroll} className="min-h-0 flex-1 overflow-y-auto px-2 pb-3 [overflow-anchor:none]">
        {conversations.length === 0 && <p className="px-2 text-sm text-[#949ba4]">No conversations yet.</p>}
        <div style={{ height: view.before }} />
        {conversations.slice(view.start, view.end).map((conversation) => {
          const active = conversation.id === selected;
          const state = unread.get(conversation.id);
          const isUnread = state?.unread ?? false;
          return (
            <button
              key={conversation.id}
              ref={view.refFor(conversation.id)}
              aria-current={active ? "true" : undefined}
              data-unread={isUnread ? "true" : undefined}
              onClick={() => onSelect(conversation.id)}
              className={`relative flex w-full items-center gap-3 rounded px-2 py-1.5 text-left ${
                active
                  ? "bg-[#404249] text-white"
                  : isUnread
                    ? "text-white hover:bg-[#35373c]"
                    : "text-[#949ba4] hover:bg-[#35373c] hover:text-[#dbdee1]"
              }`}
            >
              <Avatar url={conversation.iconUrl} name={conversation.name} className="h-8 w-8 rounded-full text-sm" />
              <span className={`truncate text-[15px] ${isUnread && !active ? "font-semibold" : ""}`}>{conversation.name}</span>
              <MentionBadge count={state?.mentions ?? 0} />
            </button>
          );
        })}
        <div style={{ height: view.after }} />
      </div>
    </aside>
  );
}

import type { Channel, Message, MemberListView, MemberRow } from "../model";
import { Avatar } from "./Avatar";
import { Icon } from "./Icon";
import { SearchPanel } from "./SearchPanel";

export type Panel = "pins" | "threads" | "members" | "search";

// A member's picture: the server's avatar when it has one, otherwise Discord's default for the account.
export function memberAvatarUrl(member: MemberRow): string {
  if (member.avatar) return `https://cdn.discordapp.com/avatars/${member.id}/${member.avatar}.webp?size=64`;
  return `https://cdn.discordapp.com/embed/avatars/${Number((BigInt(member.id) >> 22n) % 6n)}.png`;
}

// A member's name colour, as Discord draws it. Zero means no colour, so the default text colour is used.
function nameColour(color: number): string {
  return color === 0 ? "#dbdee1" : `#${color.toString(16).padStart(6, "0")}`;
}

interface Props {
  panel: Panel;
  // The pinned messages of the open channel, or null while they load.
  pins: Message[] | null;
  // The active threads of the open server, or null while they load.
  threads: Channel[] | null;
  // The member list of the open server's channel, or null while it loads.
  members: MemberListView | null;
  error: string | null;
  onOpenThread: (thread: Channel) => void;
  // Asks for more rows of the member list.
  onMoreMembers: () => void;
  onClose: () => void;
  // What the search panel needs: the open channel, the names to show, and what opens a result. Needed only for the search panel.
  search?: { channelId: string | null; channelNames: Record<string, string>; onOpen: (channelId: string) => void };
}

// The panel beside the messages: the channel's pinned messages, or the server's active threads. Read-only.
export function SidePanel({ panel, pins, threads, members, error, onOpenThread, onMoreMembers, onClose, search }: Props) {
  const title = panel === "pins" ? "Pinned messages" : panel === "threads" ? "Threads" : panel === "search" ? "Search" : "Member list";
  return (
    <aside aria-label={title} className="flex w-96 shrink-0 flex-col border-l border-[#26272d] bg-[#2b2d31]">
      <header className="flex h-12 shrink-0 items-center justify-between border-b border-[#1f2023] px-4">
        <h2 className="text-[15px] font-semibold text-white">{title}</h2>
        <button aria-label="Close" onClick={onClose} className="text-[#b5bac1] hover:text-white">
          <Icon name="close" className="h-5 w-5" />
        </button>
      </header>
      <div className="min-h-0 flex-1 overflow-y-auto p-3">
        {error !== null && <p role="alert" className="text-sm text-[#f23f43]">{error}</p>}
        {panel === "pins" && <Pins pins={pins} error={error} />}
        {panel === "threads" && <Threads threads={threads} error={error} onOpen={onOpenThread} />}
        {panel === "members" && <Members list={members} error={error} onMore={onMoreMembers} />}
        {panel === "search" && search && <SearchPanel channelId={search.channelId} channelNames={search.channelNames} onOpen={search.onOpen} />}
      </div>
    </aside>
  );
}

function Pins({ pins, error }: { pins: Message[] | null; error: string | null }) {
  if (error !== null) return null;
  if (pins === null) return <p className="text-sm text-[#949ba4]">Loading…</p>;
  if (pins.length === 0) return <p className="text-sm text-[#949ba4]">No pinned messages in this channel.</p>;
  return (
    <ol className="flex flex-col gap-3">
      {pins.map((message) => (
        <li key={message.id} data-id={message.id} className="rounded bg-[#313338] p-3">
          <p className="text-sm">
            <span className="font-medium text-white">{message.authorName}</span>{" "}
            <time className="text-xs text-[#949ba4]" dateTime={message.timestamp}>
              {new Date(message.timestamp).toLocaleString()}
            </time>
          </p>
          <p className="mt-1 whitespace-pre-wrap break-words text-sm text-[#dbdee1]">{message.content}</p>
        </li>
      ))}
    </ol>
  );
}

function Threads({
  threads,
  error,
  onOpen,
}: {
  threads: Channel[] | null;
  error: string | null;
  onOpen: (thread: Channel) => void;
}) {
  if (error !== null) return null;
  if (threads === null) return <p className="text-sm text-[#949ba4]">Loading…</p>;
  if (threads.length === 0) return <p className="text-sm text-[#949ba4]">No active threads in this channel.</p>;
  return (
    <ul className="flex flex-col gap-1">
      {threads.map((thread) => {
        return (
          <li key={thread.id}>
            <button onClick={() => onOpen(thread)} className="flex w-full flex-col rounded px-2 py-1.5 text-left hover:bg-[#35373c]">
              <span className="flex items-center gap-1.5 text-[15px] text-white">
                <Icon name="thread" className="h-4 w-4 shrink-0 text-[#80848e]" />
                <span className="truncate">{thread.name}</span>
              </span>
            </button>
          </li>
        );
      })}
    </ul>
  );
}

// The member list: each group with its count, then its members in Discord's order, names in their role colours. Rows are loaded in
// pages; a button asks for the next.
function Members({ list, error, onMore }: { list: MemberListView | null; error: string | null; onMore: () => void }) {
  if (error !== null) return null;
  if (list === null) return <p className="text-sm text-[#949ba4]">Loading…</p>;
  if (list.groups.length === 0) return <p className="text-sm text-[#949ba4]">No members to show.</p>;
  const total = list.groups.reduce((sum, group) => sum + group.count, 0);
  return (
    <div className="flex flex-col gap-4">
      {list.groups.map((group) => {
        const rows = list.members.filter((member) => member.groupId === group.id);
        if (rows.length === 0) return null;
        return (
          <section key={group.id}>
            <h3 className="mb-1 px-1 text-xs font-semibold uppercase tracking-wide text-[#949ba4]">
              {group.name} — {group.count}
            </h3>
            <ul className="flex flex-col">
              {rows.map((member) => (
                <li key={member.id} data-id={member.id} className="flex items-center gap-2 rounded px-1 py-1 hover:bg-[#35373c]">
                  <Avatar url={memberAvatarUrl(member)} name={member.name} className="h-8 w-8 shrink-0 rounded-full text-sm" />
                  <span className="truncate text-[15px] font-medium" style={{ color: nameColour(member.color) }}>
                    {member.name}
                  </span>
                </li>
              ))}
            </ul>
          </section>
        );
      })}
      {list.members.length < total && (
        <button type="button" onClick={onMore} className="rounded bg-[#4e5058] px-3 py-1.5 text-sm text-white hover:bg-[#6d6f78]">
          Load more members
        </button>
      )}
    </div>
  );
}

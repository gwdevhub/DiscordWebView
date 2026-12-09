import { useState } from "react";
import { CATEGORY, isOtherChannel, isTextChannel, type Channel, type UnreadEntry } from "../model";
import { MentionBadge } from "./MentionBadge";
import { Icon, type IconName } from "./Icon";

interface Props {
  guildName: string;
  channels: Channel[];
  // The server's active threads. Each is shown under its parent channel.
  threads: Channel[];
  selected: string | null;
  // Channels with unread messages, by id.
  unread: Map<string, UnreadEntry>;
  onSelect: (id: string) => void;
}

interface Group {
  id: string;
  name: string;
  channels: Channel[];
}

const SHOWN = (channel: Channel) => isTextChannel(channel) || isOtherChannel(channel);

// Channels grouped under their categories, in Discord's order: categories by position, then channels by position.
export function groupChannels(channels: Channel[]): Group[] {
  const byPosition = (a: Channel, b: Channel) => a.position - b.position;
  const categories = channels.filter((c) => c.kind === CATEGORY).sort(byPosition);
  const groups: Group[] = categories.map((category) => ({
    id: category.id,
    name: category.name,
    channels: channels.filter((c) => c.parentId === category.id && SHOWN(c)).sort(byPosition),
  }));
  const loose = channels.filter((c) => c.parentId === null && SHOWN(c)).sort(byPosition);
  if (loose.length > 0) groups.unshift({ id: "", name: "", channels: loose });
  return groups.filter((group) => group.channels.length > 0);
}

// The icon that tells a channel's type apart, as the web client draws it.
export function channelIcon(channel: Channel): IconName {
  if (channel.kind === 5) return "megaphone";
  if (channel.kind === 2 || channel.kind === 13) return "speaker";
  if (channel.kind === 15) return "forum";
  return "hash";
}

// The channels of the chosen server: its name at the top, then each category with its channels. A category can be folded away.
export function ChannelList({ guildName, channels, threads, selected, unread, onSelect }: Props) {
  const groups = groupChannels(channels);
  // A channel's active threads, newest first as the gateway lists them.
  const threadsOf = (channelId: string) => threads.filter((thread) => thread.parentId === channelId);
  const [folded, setFolded] = useState<Set<string>>(() => new Set());
  const toggle = (id: string) =>
    setFolded((current) => {
      const next = new Set(current);
      if (next.has(id)) next.delete(id);
      else next.add(id);
      return next;
    });
  return (
    <aside aria-label="Channels" className="flex min-h-0 flex-1 flex-col">
      <h2 className="flex h-12 shrink-0 items-center justify-between gap-1 border-b border-[#1f2023] px-4 text-[15px] font-semibold text-white shadow-sm">
        <span className="truncate">{guildName}</span>
        <Icon name="chevronDown" className="h-4 w-4 shrink-0" />
      </h2>
      <div className="flex-1 overflow-y-auto px-2 pt-3 pb-3">
        {groups.length === 0 && <p className="px-2 text-sm text-[#949ba4]">No text channels.</p>}
        {groups.map((group) => {
          const isFolded = folded.has(group.id);
          return (
            <section key={group.id || "_"} className="mb-4 flex flex-col gap-0.5">
              {group.name && (
                <div className="group flex items-center justify-between px-1 pb-1">
                  <button
                    aria-expanded={!isFolded}
                    onClick={() => toggle(group.id)}
                    className="flex min-w-0 items-center gap-0.5 text-xs font-semibold uppercase tracking-wide text-[#949ba4] hover:text-[#dbdee1]"
                  >
                    <Icon name={isFolded ? "chevronRight" : "chevronDown"} className="h-3 w-3 shrink-0" />
                    <span className="truncate">{group.name}</span>
                  </button>
                  <button
                    aria-label={`Create channel in ${group.name}`}
                    title="Not available yet"
                    disabled
                    className="invisible text-[#949ba4] group-hover:visible disabled:cursor-default"
                  >
                    <Icon name="plus" className="h-4 w-4" />
                  </button>
                </div>
              )}
              {!isFolded &&
                group.channels.flatMap((channel) => {
                  const active = channel.id === selected;
                  const state = unread.get(channel.id);
                  const isUnread = state?.unread ?? false;
                  const openable = isTextChannel(channel);
                  const row = (
                    <button
                      key={channel.id}
                      aria-current={active ? "true" : undefined}
                      aria-disabled={openable ? undefined : true}
                      data-unread={isUnread ? "true" : undefined}
                      title={openable ? undefined : "This kind of channel isn't available yet"}
                      onClick={() => openable && onSelect(channel.id)}
                      className={`relative flex w-full items-center gap-1.5 rounded px-2 py-1.5 text-left text-[15px] ${
                        active
                          ? "bg-[#404249] text-white"
                          : !openable
                            ? "cursor-default text-[#6d6f78]"
                            : isUnread
                              ? "text-white hover:bg-[#35373c]"
                              : "text-[#949ba4] hover:bg-[#35373c] hover:text-[#dbdee1]"
                      }`}
                    >
                      <Icon name={channelIcon(channel)} className="h-5 w-5 shrink-0 text-[#80848e]" />
                      <span className={`truncate ${isUnread && !active ? "font-semibold" : ""}`}>{channel.name}</span>
                      <MentionBadge count={state?.mentions ?? 0} />
                    </button>
                  );
                  return [
                    row,
                    ...threadsOf(channel.id).map((thread) => {
                      const active = thread.id === selected;
                      return (
                        <button
                          key={thread.id}
                          aria-current={active ? "true" : undefined}
                          onClick={() => onSelect(thread.id)}
                          className={`flex w-full items-center gap-1 rounded px-2 py-1 pl-6 text-left text-sm ${
                            active ? "bg-[#404249] text-white" : "text-[#949ba4] hover:bg-[#35373c] hover:text-[#dbdee1]"
                          }`}
                        >
                          <span aria-hidden className="text-[#4e5058]">└</span>
                          <span className="truncate">{thread.name}</span>
                        </button>
                      );
                    }),
                  ];
                })}
            </section>
          );
        })}
      </div>
    </aside>
  );
}

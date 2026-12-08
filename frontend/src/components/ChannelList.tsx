import { CATEGORY, isTextChannel, type Channel } from "../model";

interface Props {
  channels: Channel[];
  selected: string | null;
  onSelect: (id: string) => void;
}

interface Group {
  name: string;
  channels: Channel[];
}

// Text channels grouped under their categories, in Discord's order: categories by position, then channels by position.
export function groupChannels(channels: Channel[]): Group[] {
  const byPosition = (a: Channel, b: Channel) => a.position - b.position;
  const categories = channels.filter((c) => c.kind === CATEGORY).sort(byPosition);
  const groups: Group[] = categories.map((category) => ({
    name: category.name,
    channels: channels.filter((c) => c.parentId === category.id && isTextChannel(c)).sort(byPosition),
  }));
  const loose = channels.filter((c) => c.parentId === null && isTextChannel(c)).sort(byPosition);
  if (loose.length > 0) groups.unshift({ name: "", channels: loose });
  return groups.filter((group) => group.channels.length > 0);
}

export function ChannelList({ channels, selected, onSelect }: Props) {
  const groups = groupChannels(channels);
  return (
    <aside aria-label="Channels" className="flex w-60 shrink-0 flex-col overflow-y-auto bg-zinc-800/60 py-3">
      {groups.length === 0 && <p className="px-4 text-sm text-zinc-500">No text channels.</p>}
      {groups.map((group) => (
        <section key={group.name || "_"} className="mb-3">
          {group.name && (
            <h2 className="px-3 pb-1 text-[11px] font-semibold uppercase tracking-wide text-zinc-400">{group.name}</h2>
          )}
          {group.channels.map((channel) => (
            <button
              key={channel.id}
              aria-current={channel.id === selected ? "true" : undefined}
              onClick={() => onSelect(channel.id)}
              className={`flex w-full items-center gap-1.5 px-3 py-1 text-left text-sm ${
                channel.id === selected ? "bg-zinc-700 text-zinc-100" : "text-zinc-400 hover:bg-zinc-700/50 hover:text-zinc-200"
              }`}
            >
              <span className="text-zinc-500">#</span>
              <span className="truncate">{channel.name}</span>
            </button>
          ))}
        </section>
      ))}
    </aside>
  );
}

import type { Guild, RailEntry, UnreadEntry } from "../model";
import { Avatar } from "./Avatar";
import { MentionBadge } from "./MentionBadge";

interface Props {
  // The rail in the user's order: servers and folders.
  entries: RailEntry[];
  // True on the home screen, which shows direct messages.
  homeSelected: boolean;
  selected: string | null;
  // The folder that is open, if any. Its servers are listed under it.
  openFolder: string | null;
  // Servers with unread messages, by id.
  unread: Map<string, UnreadEntry>;
  onHome: () => void;
  onSelect: (id: string) => void;
  onToggleFolder: (id: string) => void;
}

// The server list: a narrow column of round icons, in the user's order. The chosen item's icon becomes a rounded square with a white bar
// beside it. An unread server shows a short white bar, and mentions show a count. A folder shows its first servers in a small grid, and
// opens to list all of them underneath. Icons without a picture show initials.
export function GuildRail({ entries, homeSelected, selected, openFolder, unread, onHome, onSelect, onToggleFolder }: Props) {
  return (
    <nav aria-label="Servers" className="flex w-[72px] shrink-0 flex-col items-center gap-2 overflow-y-auto bg-[#1e1f22] py-3">
      <Item label="Direct messages" text="DM" url="" active={homeSelected} onClick={onHome} />
      <span aria-hidden className="my-1 h-0.5 w-8 rounded bg-[#35363c]" />
      {entries.map((entry) =>
        entry.kind === "guild" ? (
          <GuildItem
            key={entry.guild.id}
            guild={entry.guild}
            active={!homeSelected && entry.guild.id === selected}
            unread={unread.get(entry.guild.id)}
            onSelect={onSelect}
          />
        ) : (
          <div key={entry.id} className="flex w-full flex-col items-center gap-2">
            <FolderItem
              name={entry.name}
              color={entry.color}
              guilds={entry.guilds}
              open={openFolder === entry.id}
              unread={unread}
              onClick={() => onToggleFolder(entry.id)}
            />
            {openFolder === entry.id &&
              entry.guilds.map((guild) => (
                <GuildItem
                  key={guild.id}
                  guild={guild}
                  active={!homeSelected && guild.id === selected}
                  unread={unread.get(guild.id)}
                  onSelect={onSelect}
                />
              ))}
          </div>
        ),
      )}
    </nav>
  );
}

function GuildItem({
  guild,
  active,
  unread,
  onSelect,
}: {
  guild: Guild;
  active: boolean;
  unread: UnreadEntry | undefined;
  onSelect: (id: string) => void;
}) {
  return (
    <Item
      label={guild.name}
      text={initials(guild.name)}
      url={guild.iconUrl}
      active={active}
      unread={unread}
      onClick={() => onSelect(guild.id)}
    />
  );
}

// A folder's icon: its first four servers in a 2 by 2 grid, on the folder's colour. The folder is unread when any server in it is.
function FolderItem({
  name,
  color,
  guilds,
  open,
  unread,
  onClick,
}: {
  name: string;
  color: number | null;
  guilds: Guild[];
  open: boolean;
  unread: Map<string, UnreadEntry>;
  onClick: () => void;
}) {
  const background = color === null ? "#4e5058" : `#${color.toString(16).padStart(6, "0")}`;
  const inside = guilds.map((guild) => unread.get(guild.id)).filter((entry): entry is UnreadEntry => entry !== undefined);
  const combined: UnreadEntry | undefined =
    inside.length === 0 ? undefined : { id: name, unread: inside.some((entry) => entry.unread), mentions: inside.reduce((sum, entry) => sum + entry.mentions, 0) };
  return (
    <div className="relative flex w-full items-center justify-center">
      <UnreadPill unread={combined?.unread ?? false} active={false} />
      <button
        title={name}
        aria-label={name}
        aria-expanded={open}
        data-unread={combined?.unread ? "true" : undefined}
        onClick={onClick}
        className={`group flex h-12 w-12 items-center justify-center overflow-hidden p-1.5 transition-all ${open ? "rounded-2xl" : "rounded-3xl hover:rounded-2xl"}`}
        style={{ backgroundColor: background }}
      >
        <span className={`grid h-full w-full gap-0.5 ${guilds.length > 1 ? "grid-cols-2" : "grid-cols-1"}`}>
          {guilds.slice(0, 4).map((guild) => (
            <Avatar key={guild.id} url={guild.iconUrl} name={guild.name} label={initials(guild.name).slice(0, 1)} className="h-full w-full rounded-[3px] text-[8px]" />
          ))}
        </span>
      </button>
      <MentionBadge count={combined?.mentions ?? 0} />
    </div>
  );
}

// The white bar at the left edge: long for the chosen item, short for unread, and growing on hover for the rest.
function UnreadPill({ unread, active }: { unread: boolean; active: boolean }) {
  const height = active ? "h-10" : unread ? "h-2" : "h-0 group-hover:h-5";
  return <span aria-hidden className={`absolute left-0 w-1 rounded-r bg-white transition-all ${height}`} />;
}

function Item({
  label,
  text,
  url,
  active,
  unread,
  onClick,
}: {
  label: string;
  text: string;
  url: string;
  active: boolean;
  unread?: UnreadEntry;
  onClick: () => void;
}) {
  const isUnread = unread?.unread ?? false;
  return (
    <div className="relative flex w-full items-center justify-center">
      <UnreadPill unread={isUnread} active={active} />
      <button
        title={label}
        aria-label={label}
        aria-current={active ? "true" : undefined}
        data-unread={isUnread ? "true" : undefined}
        data-mentions={unread && unread.mentions > 0 ? String(unread.mentions) : undefined}
        onClick={onClick}
        className={`group flex h-12 w-12 items-center justify-center overflow-hidden transition-all ${
          active ? "rounded-2xl" : "rounded-3xl hover:rounded-2xl"
        }`}
      >
        <Avatar
          url={url}
          name={label}
          label={text}
          className="h-full w-full rounded-[inherit] text-[15px]"
          background="bg-[#313338]"
        />
      </button>
      <MentionBadge count={unread?.mentions ?? 0} />
    </div>
  );
}

export function initials(name: string): string {
  const letters = name
    .split(/\s+/)
    .filter(Boolean)
    .map((word) => word[0])
    .join("");
  return letters.slice(0, 3).toUpperCase() || "?";
}

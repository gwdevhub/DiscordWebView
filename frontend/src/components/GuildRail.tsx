import type { Guild } from "../model";

interface Props {
  guilds: Guild[];
  selected: string | null;
  onSelect: (id: string) => void;
}

// The server list. Each server shows its initials, since icons aren't loaded yet.
export function GuildRail({ guilds, selected, onSelect }: Props) {
  return (
    <nav aria-label="Servers" className="flex w-16 shrink-0 flex-col items-center gap-2 overflow-y-auto bg-zinc-950 py-3">
      {guilds.map((guild) => (
        <button
          key={guild.id}
          title={guild.name}
          aria-label={guild.name}
          aria-current={guild.id === selected ? "true" : undefined}
          onClick={() => onSelect(guild.id)}
          className={`flex h-10 w-10 items-center justify-center rounded-2xl text-sm font-semibold transition-colors ${
            guild.id === selected ? "bg-indigo-600 text-white" : "bg-zinc-800 text-zinc-300 hover:bg-indigo-500 hover:text-white"
          }`}
        >
          {initials(guild.name)}
        </button>
      ))}
    </nav>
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

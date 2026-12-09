import { Avatar } from "./Avatar";
import { Icon, type IconName } from "./Icon";

// The controls beside the name. Voice isn't supported yet, so they show but do nothing.
const CONTROLS: IconName[] = ["mic", "headphones", "gear"];

// The signed-in user at the bottom of the left column, as the web client shows it. The name and picture come from the host; until they
// arrive the panel shows a placeholder.
export function UserPanel({ name, avatarUrl }: { name: string | null; avatarUrl: string | null }) {
  const label = name && name !== "" ? name : "Signed in";
  return (
    <div className="flex h-[52px] shrink-0 items-center gap-2 bg-[#232428] px-2">
      <Avatar url={avatarUrl ?? ""} name={label} className="h-8 w-8 rounded-full text-sm" />
      <div className="min-w-0">
        <p className="truncate text-sm font-semibold text-white">{label}</p>
        <p className="text-xs text-[#949ba4]">Connected</p>
      </div>
      <div className="ml-auto flex shrink-0 items-center">
        {CONTROLS.map((name) => (
          <button key={name} aria-label={name} title="Not available yet" disabled className="cursor-default rounded p-1.5 text-[#b5bac1] disabled:opacity-60">
            <Icon name={name} className="h-5 w-5" />
          </button>
        ))}
      </div>
    </div>
  );
}

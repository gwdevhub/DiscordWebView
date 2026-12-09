import { call } from "../host";

interface Props {
  title: string;
  updateAvailable: boolean;
  // The live connection's state, or null when there is no connection to show.
  liveState: string | null;
  // The last four characters of the connected code, or null when no account is connected.
  accountHint: string | null;
  onDisconnect: () => void;
  onSettings: () => void;
}

// What the title bar says about the live connection. Nothing is shown while it is stopped or not started.
function liveLabel(state: string | null): string | null {
  switch (state) {
    case "online":
      return "Live";
    case "connecting":
    case "reconnecting":
      return "Reconnecting…";
    case "rejected":
      return "Discord didn't accept the code";
    default:
      return null;
  }
}

function liveTone(state: string | null): string {
  return state === "online" ? "text-[#23a55a]" : state === "rejected" ? "text-[#f0b232]" : "text-[#949ba4]";
}

const button = "flex w-11 items-center justify-center hover:bg-[#35373c] hover:text-[#dbdee1]";

// The window's own title bar. Dragging it moves the window, and double-clicking it maximises.
export function TitleBar({ title, updateAvailable, liveState, accountHint, onDisconnect, onSettings }: Props) {
  const fromButton = (target: EventTarget) => (target as HTMLElement).closest("button") !== null;
  return (
    <header
      className="flex h-9 shrink-0 select-none items-stretch bg-[#1e1f22] text-xs text-[#b5bac1]"
      onMouseDown={(event) => {
        if (event.button === 0 && event.detail === 1 && !fromButton(event.target)) void call("moveDrag");
      }}
      onDoubleClick={(event) => {
        if (!fromButton(event.target)) void call("toggleMaximize");
      }}
    >
      <div className="flex flex-1 items-center gap-3 px-3">
        <span className="font-medium text-[#dbdee1]">{title}</span>
        {liveLabel(liveState) && <span className={`text-[11px] ${liveTone(liveState)}`}>{liveLabel(liveState)}</span>}
        {updateAvailable && (
          <span className="rounded bg-[#5865f2] px-1.5 py-0.5 text-[11px] text-white">Update available</span>
        )}
      </div>
      {accountHint !== null && (
        <span className="flex items-center gap-2 px-3 text-[#949ba4]">
          Connected, code ends in {accountHint}
          <button className="text-[#b5bac1] underline hover:text-white" onClick={onDisconnect}>
            Sign out
          </button>
        </span>
      )}
      <button className="px-3 hover:bg-[#35373c] hover:text-[#dbdee1]" onClick={onSettings}>
        Settings
      </button>
      <button className={button} aria-label="Minimise" onClick={() => void call("minimize")}>
        &#8211;
      </button>
      <button className={button} aria-label="Maximise" onClick={() => void call("toggleMaximize")}>
        &#9633;
      </button>
      <button className={`${button} hover:bg-[#da373c] hover:text-white`} aria-label="Close" onClick={() => void call("close")}>
        &#10005;
      </button>
    </header>
  );
}

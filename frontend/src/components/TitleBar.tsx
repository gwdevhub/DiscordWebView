import { call } from "../host";

interface Props {
  title: string;
  updateAvailable: boolean;
  onSettings: () => void;
}

const button = "flex w-11 items-center justify-center hover:bg-zinc-800 hover:text-zinc-100";

// The window's own title bar. Dragging it moves the window, and double-clicking it maximises.
export function TitleBar({ title, updateAvailable, onSettings }: Props) {
  const fromButton = (target: EventTarget) => (target as HTMLElement).closest("button") !== null;
  return (
    <header
      className="flex h-9 shrink-0 select-none items-stretch bg-zinc-950 text-xs text-zinc-400"
      onMouseDown={(event) => {
        if (event.button === 0 && event.detail === 1 && !fromButton(event.target)) void call("moveDrag");
      }}
      onDoubleClick={(event) => {
        if (!fromButton(event.target)) void call("toggleMaximize");
      }}
    >
      <div className="flex flex-1 items-center gap-3 px-3">
        <span className="font-medium text-zinc-200">{title}</span>
        {updateAvailable && (
          <span className="rounded bg-indigo-600 px-1.5 py-0.5 text-[11px] text-white">Update available</span>
        )}
      </div>
      <button className="px-3 hover:bg-zinc-800 hover:text-zinc-100" onClick={onSettings}>
        Settings
      </button>
      <button className={button} aria-label="Minimise" onClick={() => void call("minimize")}>
        &#8211;
      </button>
      <button className={button} aria-label="Maximise" onClick={() => void call("toggleMaximize")}>
        &#9633;
      </button>
      <button className={`${button} hover:bg-red-600 hover:text-white`} aria-label="Close" onClick={() => void call("close")}>
        &#10005;
      </button>
    </header>
  );
}

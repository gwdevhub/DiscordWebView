// Line icons in the style of the web client. Each is one or more paths on a 24 by 24 grid, drawn in the current text colour.
const PATHS: Record<string, string[]> = {
  hash: ["M4 9h16M4 15h16M10 3L8 21M16 3l-2 18"],
  speaker: ["M11 5L6 9H3v6h3l5 4V5z", "M15.5 8.5a5 5 0 010 7", "M18 6a8.5 8.5 0 010 12"],
  megaphone: ["M3 10v4h4l8 4V6L7 10H3z", "M19 9a4 4 0 010 6"],
  forum: ["M4 5h16v11H9l-5 4V5z", "M8 9h8M8 12h5"],
  thread: ["M4 4h16v12H8l-4 4V4z", "M8 8h8"],
  bell: ["M6 16V11a6 6 0 0112 0v5l2 2H4l2-2z", "M10 20h4"],
  pin: ["M9 3h6l-1 6 3 3v2H7v-2l3-3-1-6z", "M12 14v7"],
  members: ["M9 11a3 3 0 100-6 3 3 0 000 6z", "M3 20a6 6 0 0112 0", "M16 11a3 3 0 100-6", "M17 14a5 5 0 013 6"],
  search: ["M11 4a7 7 0 100 14 7 7 0 000-14z", "M16 16l5 5"],
  plus: ["M12 5v14M5 12h14"],
  gift: ["M4 10h16v10H4z", "M3 7h18v3H3z", "M12 7v13"],
  gif: ["M3 6h18v12H3z", "M7 10v4M7 10h2M11 10v4M14 10h3M14 10v4M14 12h2"],
  sticker: ["M4 4h11l5 5v11H4z", "M15 4v5h5"],
  emoji: ["M12 3a9 9 0 110 18 9 9 0 010-18z", "M8.5 14a4 4 0 007 0", "M9 9.5h.01M15 9.5h.01"],
  apps: ["M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z"],
  chevronDown: ["M6 9l6 6 6-6"],
  chevronRight: ["M9 6l6 6-6 6"],
  reply: ["M9 14L4 9l5-5", "M4 9h10a6 6 0 016 6v5"],
  more: ["M5 12h.01M12 12h.01M19 12h.01"],
  mic: ["M12 3a3 3 0 00-3 3v6a3 3 0 006 0V6a3 3 0 00-3-3z", "M5 11a7 7 0 0014 0", "M12 18v3"],
  headphones: ["M4 14v-2a8 8 0 0116 0v2", "M4 14h3v5H4z", "M17 14h3v5h-3z"],
  close: ["M6 6l12 12M18 6L6 18"],
  pencil: ["M4 20h4L19 9l-4-4L4 16v4z", "M14 6l4 4"],
  trash: ["M4 7h16", "M9 7V4h6v3", "M6 7l1 13h10l1-13", "M10 11v6M14 11v6"],
  gear: ["M12 9a3 3 0 100 6 3 3 0 000-6z", "M4 12h2M18 12h2M12 4v2M12 18v2"],
};

export type IconName = keyof typeof PATHS;

export function Icon({ name, className = "h-5 w-5" }: { name: IconName; className?: string }) {
  return (
    <svg aria-hidden viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={name === "more" ? 3 : 2} strokeLinecap="round" strokeLinejoin="round" className={className}>
      {PATHS[name].map((d, index) => (
        <path key={index} d={d} />
      ))}
    </svg>
  );
}

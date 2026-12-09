// The count of mentions waiting in a server, channel or conversation. Nothing is drawn when there are none.
export function MentionBadge({ count }: { count: number }) {
  if (count <= 0) return null;
  return (
    <span
      data-mentions={String(count)}
      className="pointer-events-none absolute -bottom-1 -right-1 flex h-4 min-w-4 items-center justify-center rounded-full border-2 border-[#1e1f22] bg-[#f23f43] px-1 text-[11px] font-semibold leading-none text-white"
    >
      {count > 99 ? "99+" : count}
    </span>
  );
}

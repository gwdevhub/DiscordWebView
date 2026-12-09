import type React from "react";
import { memo, useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { createPortal } from "react-dom";
import type { Attachment, Embed, Message, MessageThread, Reaction } from "../model";
import { call } from "../host";
import { Avatar, isDiscordImage } from "./Avatar";
import { isWebAddress, renderText } from "./MessageContent";
import { Icon } from "./Icon";
import { canPreview } from "../attachments";
import { linkPreview, previewFile } from "../data";
import { firstWebLink } from "../links";
import { useWindowed } from "../useWindowed";

// A message's height before it is drawn. Real heights replace it as the rows are measured.
const ESTIMATED_ROW = 96;
// Within this many pixels of the bottom, the list stays pinned there as new messages arrive.
const PINNED = 48;
// Within this many pixels of the top, older messages are asked for.
const NEAR_TOP = 300;

interface Props {
  messages: Message[];
  // Whether the channel has older messages than these.
  hasOlder: boolean;
  loadingOlder: boolean;
  onReachTop: () => void;
  // False when the window doesn't reach the newest message. Scrolling to the bottom then asks for the newer messages.
  atNewest: boolean;
  loadingNewer: boolean;
  onReachBottom: () => void;
  // Shown above the first message once the channel's beginning is reached: its name, and whether it's a conversation.
  intro: { name: string; dm: boolean } | null;
  // The signed-in user's id: a message that mentions them is marked.
  meId: string | null;
  // Starts a reply to a message.
  onReply: (message: Message) => void;
  // Adds or removes the user's reaction to a message.
  onReact: (messageId: string, emoji: string, add: boolean) => void;
  // Opens the thread a message started.
  onOpenThread: (thread: MessageThread) => void;
  // Changes the text of one of the user's messages. Resolves once it is saved, and rejects with the reason it isn't.
  onEdit: (messageId: string, content: string) => Promise<void>;
  // Deletes one of the user's messages. Rejects with the reason it isn't deleted.
  onDelete: (messageId: string) => Promise<void>;
}

// The open channel's messages, oldest first, with the newest at the bottom. Only the rows near the window are drawn. The list opens at
// the bottom, stays there while new messages arrive unless the user has scrolled up, and asks for older messages near the top. When older
// messages are added above, the view stays on the message it was showing. Text is drawn as text, never as HTML.
export function MessageList({ messages, meId, hasOlder, loadingOlder, onReachTop, atNewest, loadingNewer, onReachBottom, intro, onReply, onReact, onOpenThread, onEdit, onDelete }: Props) {
  // The message whose quick reaction row is open. A click anywhere else, or Escape, closes it.
  const [picking, setPicking] = useState<string | null>(null);
  useEffect(() => {
    if (picking === null) return;
    const close = (event: Event) => {
      if (event instanceof KeyboardEvent ? event.key === "Escape" : !(event.target as Element).closest?.("[data-quick-reactions]")) setPicking(null);
    };
    document.addEventListener("mousedown", close);
    document.addEventListener("keydown", close);
    return () => {
      document.removeEventListener("mousedown", close);
      document.removeEventListener("keydown", close);
    };
  }, [picking]);
  const scroller = useRef<HTMLDivElement>(null);
  const content = useRef<HTMLDivElement>(null);
  const keys = useMemo(() => messages.map((message) => message.id), [messages]);
  const { refFor, ...view } = useWindowed(keys, ESTIMATED_ROW, scroller);

  // The rows get handlers that never change, so a scroll that only moves the window doesn't redraw them. The handlers call the latest props.
  const latest = useRef({ onReply, onReact, onOpenThread, onEdit, onDelete });
  latest.current = { onReply, onReact, onOpenThread, onEdit, onDelete };
  const handleReply = useCallback((message: Message) => latest.current.onReply(message), []);
  const handleReact = useCallback((messageId: string, emoji: string, add: boolean) => latest.current.onReact(messageId, emoji, add), []);
  const handleEdit = useCallback((messageId: string, content: string) => latest.current.onEdit(messageId, content), []);
  const handleDelete = useCallback((messageId: string) => latest.current.onDelete(messageId), []);
  const handleOpenThread = useCallback((thread: MessageThread) => latest.current.onOpenThread(thread), []);
  const togglePicker = useCallback((messageId: string) => setPicking((current) => (current === messageId ? null : messageId)), []);
  const closePicker = useCallback(() => setPicking(null), []);
  const pinned = useRef(true);
  // The last scroll position seen, so a scroll up unpins the list at once, however small the step.
  const lastTop = useRef(0);
  // The message at the top of the view and its distance from the top of the view. Kept while the list is not pinned, so when rows above it
  // change height, load or get measured, the message stays where the user is looking.
  const anchorRow = useRef<{ id: string; offset: number } | null>(null);
  // Set once the user has scrolled up in this channel. Until then the list doesn't ask for older messages, so a short channel that opens
  // at its top doesn't load more at once.
  const scrolledUp = useRef(false);

  // Moves the list to its bottom. The position is recorded as the last one seen, so the scroll it causes isn't read as the user scrolling.
  const pinTo = (el: HTMLDivElement) => {
    el.scrollTop = el.scrollHeight;
    lastTop.current = el.scrollTop;
  };

  // Whatever changes the height of the rows, such as a new message, an image or a measured row, keeps a pinned list at its bottom. A render
  // isn't needed for this, so it is watched directly.
  useEffect(() => {
    const el = scroller.current;
    const inner = content.current;
    if (!el || !inner || typeof ResizeObserver === "undefined") return;
    const observer = new ResizeObserver(() => {
      if (pinned.current) pinTo(el);
    });
    observer.observe(inner);
    return () => observer.disconnect();
  }, []);

  // Runs after every render, so the list follows its bottom when rows are measured or images load too.
  useLayoutEffect(() => {
    const el = scroller.current;
    if (!el) return;
    if (pinned.current) pinTo(el);
    else holdAnchor(el);
    if (scrolledUp.current && el.scrollTop < NEAR_TOP && hasOlder && !loadingOlder) onReachTop();
    if (!atNewest && pinned.current && !loadingNewer) onReachBottom();
  });

  // Records the message at the top of the view, and where it sits.
  const captureAnchor = (el: HTMLDivElement) => {
    const top = el.getBoundingClientRect().top;
    for (const row of el.querySelectorAll<HTMLElement>("li[data-id]")) {
      const rect = row.getBoundingClientRect();
      if (rect.bottom > top) {
        anchorRow.current = { id: row.dataset.id ?? "", offset: rect.top - top };
        return;
      }
    }
    anchorRow.current = null;
  };

  // Moves the view so the anchor message is where it was. Does nothing when the message isn't drawn.
  const holdAnchor = (el: HTMLDivElement) => {
    const anchor = anchorRow.current;
    if (!anchor) return;
    const row = el.querySelector<HTMLElement>(`li[data-id="${anchor.id}"]`);
    if (row) {
      const now = row.getBoundingClientRect().top - el.getBoundingClientRect().top;
      if (Math.abs(now - anchor.offset) > 0.5) el.scrollTop += now - anchor.offset;
      return;
    }
    // The message isn't drawn, as when older rows were added above it. The view moves to where the windowing says it starts, and the rows
    // drawn there show it on the next render, which then holds it exactly.
    const start = view.offsetOf(anchor.id);
    const list = el.querySelector("ol");
    if (start === undefined || !list) return;
    const listTop = list.getBoundingClientRect().top - el.getBoundingClientRect().top + el.scrollTop - view.before;
    el.scrollTop = listTop + start - anchor.offset;
  };

  // A wheel turn up is the user's intent, so the list unpins at once. The scroll it causes arrives later, and a row measured in between
  // must not pull the list back down.
  const onWheel = (event: React.WheelEvent<HTMLDivElement>) => {
    if (event.deltaY < 0) {
      pinned.current = false;
      scrolledUp.current = true;
      captureAnchor(event.currentTarget);
    }
  };

  const onScroll = () => {
    const el = scroller.current;
    if (el) {
      const gap = el.scrollHeight - el.scrollTop - el.clientHeight;
      // A move up is the user's, unless it lands exactly on the bottom: that's where the browser puts the view when the content shrinks.
      // A move that comes from the content growing or shrinking doesn't go up, so it isn't read as a scroll up.
      if (el.scrollTop < lastTop.current && gap > 2) {
        pinned.current = false;
        scrolledUp.current = true;
      } else if (gap <= 2 || (el.scrollTop > lastTop.current && gap < PINNED)) {
        // At the very bottom, or scrolling down into the margin. A view that has stopped short of the margin stays unpinned.
        pinned.current = true;
      }
      lastTop.current = el.scrollTop;
      if (!pinned.current) captureAnchor(el);
    }
    view.onScroll();
  };

  return (
    <div ref={scroller} onScroll={onScroll} onWheel={onWheel} className="min-h-0 flex-1 overflow-y-auto [overflow-anchor:none]">
      <div ref={content} className="pt-4 pb-6">
        {loadingOlder && <p className="pb-2 text-center text-sm text-[#949ba4]">Loading older messages…</p>}
        {intro && <ChannelStart name={intro.name} dm={intro.dm} />}
        <div style={{ height: view.before }} />
        <ol className="flex flex-col">
          {messages.slice(view.start, view.end).map((message, offset) => {
            const index = view.start + offset;
            return (
              <MessageRow
                key={message.id}
                message={message}
                grouped={isGrouped(messages[index - 1], message)}
                mentioned={mentionsMe(message, meId)}
                picking={picking === message.id}
                refFor={refFor}
                onReply={handleReply}
                onTogglePicker={togglePicker}
                onClosePicker={closePicker}
                onReact={handleReact}
                onOpenThread={handleOpenThread}
                editable={meId !== null && message.authorId === meId}
                onEdit={handleEdit}
                onDelete={handleDelete}
              />
            );
          })}
        </ol>
        <div style={{ height: view.after }} />
        {loadingNewer && <p className="pt-2 text-center text-sm text-[#949ba4]">Loading newer messages…</p>}
      </div>
    </div>
  );
}

// One message's row. It only redraws when its own message or its own state changes, not when the list scrolls.
interface RowProps {
  message: Message;
  grouped: boolean;
  mentioned: boolean;
  picking: boolean;
  refFor: (key: string) => (el: HTMLElement | null) => void;
  onReply: (message: Message) => void;
  onTogglePicker: (messageId: string) => void;
  onClosePicker: () => void;
  onReact: (messageId: string, emoji: string, add: boolean) => void;
  onOpenThread: (thread: MessageThread) => void;
  // The user's own message: it can be edited and deleted.
  editable: boolean;
  onEdit: (messageId: string, content: string) => Promise<void>;
  onDelete: (messageId: string) => Promise<void>;
}

// The text of a message being changed. Enter saves, Shift+Enter starts a new line, and Escape cancels.
function EditBox({ initial, busy, error, onSave, onCancel }: { initial: string; busy: boolean; error: string | null; onSave: (content: string) => void; onCancel: () => void }) {
  const [text, setText] = useState(initial);
  const save = () => {
    if (busy) return;
    const content = text.trim();
    // Nothing changed: there is nothing to send.
    if (content === initial.trim()) {
      onCancel();
      return;
    }
    onSave(content);
  };
  return (
    <div className="mt-0.5">
      <textarea
        aria-label="Edit message"
        autoFocus
        rows={Math.min(8, Math.max(1, text.split("\n").length))}
        value={text}
        disabled={busy}
        onChange={(event) => setText(event.target.value)}
        onKeyDown={(event) => {
          if (event.key === "Escape") {
            event.preventDefault();
            onCancel();
          } else if (event.key === "Enter" && !event.shiftKey) {
            event.preventDefault();
            save();
          }
        }}
        className="w-full resize-none rounded bg-[#383a40] px-3 py-2 text-[15px] leading-[1.375rem] text-[#dbdee1] outline-none focus:ring-1 focus:ring-[#00a8fc] disabled:opacity-60"
      />
      <p className="mt-1 text-xs text-[#949ba4]">
        escape to{" "}
        <button type="button" onClick={onCancel} className="text-[#00a8fc] hover:underline">
          cancel
        </button>{" "}
        · enter to{" "}
        <button type="button" onClick={save} className="text-[#00a8fc] hover:underline">
          save
        </button>
      </p>
      {error && <p role="alert" className="mt-1 text-sm text-[#f23f43]">{error}</p>}
    </div>
  );
}

const MessageRow = memo(function MessageRow({ message, grouped, mentioned, picking, refFor, onReply, onTogglePicker, onClosePicker, onReact, onOpenThread, editable, onEdit, onDelete }: RowProps) {
  // Editing and deleting are the user's own. A delete asks once more before it is sent.
  const [editing, setEditing] = useState(false);
  const [confirming, setConfirming] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  // The first web link in the text, unless Discord already shows the link as an embed.
  const found = firstWebLink(message.content);
  const linkUrl = found !== null && !message.embeds.some((embed) => embed.url === found) ? found : null;
  const saveEdit = (content: string) => {
    setBusy(true);
    setError(null);
    onEdit(message.id, content).then(
      () => {
        setBusy(false);
        setEditing(false);
      },
      (reason: Error) => {
        setBusy(false);
        setError(reason.message);
      },
    );
  };
  const removeMessage = () => {
    setBusy(true);
    setError(null);
    onDelete(message.id).then(
      () => {
        setBusy(false);
        setConfirming(false);
      },
      (reason: Error) => {
        setBusy(false);
        setConfirming(false);
        setError(reason.message);
      },
    );
  };
  return (
      <li
        data-id={message.id}
        data-mentioned={mentioned ? "true" : undefined}
        ref={refFor(message.id)}
        className={`group relative flex gap-4 px-4 py-0.5 hover:bg-[#2e3035] ${grouped ? "" : "pt-[1.05rem]"} ${
          mentioned ? "border-l-2 border-[#faa61a] bg-[#faa61a]/10 pl-[14px]" : ""
        }`}
      >
        <div className="absolute -top-3 right-4 hidden items-center rounded border border-[#3f4147] bg-[#313338] text-[#b5bac1] shadow group-hover:flex">
          <button aria-label="Reply" title="Reply" onClick={() => onReply(message)} className="p-1.5 hover:text-[#dbdee1]">
            <Icon name="reply" className="h-4 w-4" />
          </button>
          <button aria-label="Add reaction" title="Add reaction" onClick={() => onTogglePicker(message.id)} className="p-1.5 hover:text-[#dbdee1]">
            <Icon name="emoji" className="h-4 w-4" />
          </button>
          {editable && (
            <button aria-label="Edit message" title="Edit" onClick={() => { setError(null); setEditing(true); }} className="p-1.5 hover:text-[#dbdee1]">
              <Icon name="pencil" className="h-4 w-4" />
            </button>
          )}
          {editable && (
            <button aria-label="Delete message" title="Delete" onClick={() => { setError(null); setConfirming(true); }} className="p-1.5 hover:text-[#dbdee1]">
              <Icon name="trash" className="h-4 w-4" />
            </button>
          )}
          <button aria-label="more" title="Not available yet" disabled className="cursor-default p-1.5 disabled:opacity-60">
            <Icon name="more" className="h-4 w-4" />
          </button>
        </div>
        {picking && (
          <div data-quick-reactions className="absolute -top-10 right-4 z-10 flex gap-1 rounded border border-[#3f4147] bg-[#2b2d31] p-1 shadow">
            {QUICK_REACTIONS.map((emoji) => (
              <button
                key={emoji}
                aria-label={`React ${emoji}`}
                onClick={() => {
                  onClosePicker();
                  onReact(message.id, emoji, true);
                }}
                className="rounded px-1.5 py-0.5 text-lg hover:bg-[#3f4147]"
              >
                {emoji}
              </button>
            ))}
          </div>
        )}
        {grouped ? (
          <time dateTime={message.timestamp} className="invisible mt-1 w-10 shrink-0 text-right text-[11px] text-[#949ba4] group-hover:visible">
            {formatClock(message.timestamp)}
          </time>
        ) : (
          <Avatar url={message.authorAvatarUrl} name={message.authorName} className="mt-0.5 h-10 w-10 rounded-full text-base" />
        )}
        <div className="min-w-0 flex-1">
          {message.reply && (
            <div className="mb-0.5 flex min-w-0 items-center gap-1.5 text-sm text-[#949ba4]">
              <span aria-hidden className="text-base leading-none">↱</span>
              <span className="shrink-0 font-medium text-[#dbdee1]">{message.reply.authorName}</span>
              <span className="truncate">{message.reply.content || "Click to see attachment"}</span>
            </div>
          )}
          {!grouped && (
            <div className="flex items-baseline gap-2">
              <span className="font-medium text-white">{message.authorName}</span>
              <time className="text-xs text-[#949ba4]" dateTime={message.timestamp}>
                {formatTime(message.timestamp)}
              </time>
            </div>
          )}
          {editing ? (
            <EditBox
              initial={message.content}
              busy={busy}
              error={error}
              onSave={saveEdit}
              onCancel={() => {
                setEditing(false);
                setError(null);
              }}
            />
          ) : (
            message.content && (
              <p className="whitespace-pre-wrap break-words text-[15px] leading-[1.375rem] text-[#dbdee1]">
                {renderText(message.content, message.mentions)}
                {message.edited && <span className="ml-1 text-xs text-[#949ba4]">(edited)</span>}
              </p>
            )
          )}
          {linkUrl !== null && <LinkCardPreview url={linkUrl} />}
          {confirming && (
            <div role="group" aria-label="Delete this message" className="mt-1 flex flex-wrap items-center gap-2 text-sm text-[#dbdee1]">
              <span>Delete this message? It can't be undone.</span>
              <button type="button" disabled={busy} onClick={removeMessage} className="rounded bg-[#da373c] px-2.5 py-1 font-medium text-white hover:bg-[#a12d2f] disabled:opacity-60">
                Delete
              </button>
              <button type="button" disabled={busy} onClick={() => setConfirming(false)} className="rounded px-2.5 py-1 hover:underline disabled:opacity-60">
                Cancel
              </button>
            </div>
          )}
          {error && !editing && <p role="alert" className="mt-1 text-sm text-[#f23f43]">{error}</p>}
          {message.attachments.length > 0 && <Attachments items={message.attachments} />}
          {message.stickers.map((sticker, index) =>
            isDiscordImage(sticker.url) ? (
              <img
                key={index}
                src={sticker.url}
                alt={sticker.name}
                loading="lazy"
                decoding="async"
                width={160}
                height={160}
                referrerPolicy="no-referrer"
                className="mt-1 h-40 w-40 object-contain"
              />
            ) : null,
          )}
          {message.embeds.map((embed, index) => (
            <EmbedCard key={index} embed={embed} />
          ))}
          {message.thread && <ThreadCard thread={message.thread} onOpen={() => onOpenThread(message.thread!)} />}
          {message.reactions.length > 0 && (
            <div className="mt-1 flex flex-wrap gap-1">
              {message.reactions.map((reaction, index) => (
                <ReactionChip key={index} reaction={reaction} onToggle={() => onReact(message.id, reaction.emoji, !reaction.me)} />
              ))}
            </div>
          )}
        </div>
      </li>
  );
});

// The emoji a reaction can be added with from the quick row.
const QUICK_REACTIONS = ["👍", "❤️", "😂", "😮", "😢", "👀"];

// A reaction on a message: clicking it adds the user's own reaction, or removes it when the user already has one. A custom emoji can't be
// reacted with from the page yet, so its chip only shows the count.
function ReactionChip({ reaction, onToggle }: { reaction: Reaction; onToggle: () => void }) {
  const custom = reaction.emojiUrl !== "";
  return (
    <button
      type="button"
      aria-pressed={reaction.me}
      disabled={custom}
      title={custom ? "Custom emoji can't be reacted with yet" : reaction.me ? "Remove your reaction" : "Add this reaction"}
      onClick={onToggle}
      className={`flex items-center gap-1.5 rounded-lg border px-2 py-0.5 text-sm ${custom ? "cursor-default" : ""} ${
        reaction.me
          ? "border-[#5865f2] bg-[#5865f2]/15 text-[#c9cdfb]"
          : "border-transparent bg-[#2b2d31] text-[#b5bac1] hover:border-[#4e5058]"
      }`}
    >
      {isDiscordImage(reaction.emojiUrl) ? (
        <img src={reaction.emojiUrl} alt={reaction.emoji} loading="lazy" decoding="async" referrerPolicy="no-referrer" className="h-[18px] w-[18px]" />
      ) : (
        <span>{reaction.emoji}</span>
      )}
      <span className="font-medium">{reaction.count}</span>
    </button>
  );
}

// Files and pictures on a message. A picture is drawn at its own size, up to a limit, and opens in the browser when clicked.
function Attachments({ items }: { items: Attachment[] }) {
  return (
    <div className="mt-1 flex flex-col items-start gap-1">
      {items.map((item, index) => (isPicture(item) ? <Picture key={index} item={item} /> : <FileChip key={index} item={item} />))}
    </div>
  );
}

const PICTURE_TYPES = ["image/png", "image/jpeg", "image/gif", "image/webp"];

function isPicture(item: Attachment): boolean {
  return PICTURE_TYPES.includes(item.contentType) && isDiscordImage(item.url);
}

function Picture({ item }: { item: Attachment }) {
  const [failed, setFailed] = useState(false);
  const [viewing, setViewing] = useState(false);
  if (failed) return <FileChip item={item} />;
  return (
    <>
    <button
      className="max-w-full overflow-hidden rounded bg-[#2b2d31]"
      disabled={!isWebAddress(item.url)}
      onClick={() => setViewing(true)}
      title={item.filename}
    >
      <img
        src={item.url}
        alt={item.filename}
        loading="lazy"
        decoding="async"
        width={item.width || undefined}
        height={item.height || undefined}
        referrerPolicy="no-referrer"
        onError={() => setFailed(true)}
        className="block h-auto max-h-[300px] w-auto max-w-[400px] object-contain"
      />
    </button>
    {viewing && <ImageViewer item={item} onClose={() => setViewing(false)} />}
    </>
  );
}

// A picture shown full size over the window, on a dark backdrop. Zoom with the buttons or Ctrl+scroll (around the pointer); drag to pan
// while zoomed. It closes with its button, the Escape key or a click outside the picture.
const MIN_SCALE = 1;
const MAX_SCALE = 8;

function ImageViewer({ item, onClose }: { item: Attachment; onClose: () => void }) {
  const [view, setView] = useState({ scale: 1, x: 0, y: 0 });
  const stageRef = useRef<HTMLDivElement | null>(null);
  const viewRef = useRef(view);
  viewRef.current = view;
  // Set when a drag moved the picture, so the click that ends the drag doesn't close the viewer.
  const draggedRef = useRef(false);
  const dragRef = useRef<{ pointer: number; startX: number; startY: number; x: number; y: number } | null>(null);

  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      if (event.key === "Escape") onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [onClose]);

  // Zooms to `next` keeping the point at (px, py), measured from the stage's centre, under the same spot on the picture.
  const zoomTo = useCallback((next: number, px = 0, py = 0) => {
    setView((current) => {
      const scale = Math.min(MAX_SCALE, Math.max(MIN_SCALE, next));
      if (scale === MIN_SCALE) return { scale, x: 0, y: 0 };
      const ratio = scale / current.scale;
      return { scale, x: px - (px - current.x) * ratio, y: py - (py - current.y) * ratio };
    });
  }, []);

  // Ctrl+scroll zooms. The listener is native and not passive, so the page itself doesn't scroll or zoom with it.
  useEffect(() => {
    const stage = stageRef.current;
    if (!stage) return;
    const onWheel = (event: WheelEvent) => {
      if (!event.ctrlKey) return;
      event.preventDefault();
      const rect = stage.getBoundingClientRect();
      const px = event.clientX - (rect.left + rect.width / 2);
      const py = event.clientY - (rect.top + rect.height / 2);
      const factor = Math.exp(-event.deltaY * 0.002);
      zoomTo(viewRef.current.scale * factor, px, py);
    };
    stage.addEventListener("wheel", onWheel, { passive: false });
    return () => stage.removeEventListener("wheel", onWheel);
  }, [zoomTo]);

  const onPointerDown = (event: React.PointerEvent<HTMLDivElement>) => {
    if (viewRef.current.scale <= MIN_SCALE) return;
    dragRef.current = { pointer: event.pointerId, startX: event.clientX, startY: event.clientY, x: viewRef.current.x, y: viewRef.current.y };
    draggedRef.current = false;
    event.currentTarget.setPointerCapture(event.pointerId);
  };
  const onPointerMove = (event: React.PointerEvent<HTMLDivElement>) => {
    const drag = dragRef.current;
    if (!drag || drag.pointer !== event.pointerId) return;
    const dx = event.clientX - drag.startX;
    const dy = event.clientY - drag.startY;
    if (Math.abs(dx) + Math.abs(dy) > 3) draggedRef.current = true;
    setView((current) => ({ ...current, x: drag.x + dx, y: drag.y + dy }));
  };
  const endDrag = (event: React.PointerEvent<HTMLDivElement>) => {
    if (dragRef.current?.pointer === event.pointerId) dragRef.current = null;
  };

  const zoomIn = () => zoomTo(viewRef.current.scale * 1.5);
  const zoomOut = () => zoomTo(viewRef.current.scale / 1.5);
  const reset = () => setView({ scale: 1, x: 0, y: 0 });

  return createPortal(
    <div
      role="dialog"
      aria-modal="true"
      aria-label={item.filename}
      className="fixed inset-0 z-50 flex flex-col items-center justify-center bg-black/80 p-6"
      onClick={() => {
        if (draggedRef.current) {
          draggedRef.current = false;
          return;
        }
        onClose();
      }}
    >
      <div className="mb-3 flex w-full max-w-[90vw] items-center justify-between gap-4 text-sm text-[#dbdee1]" onClick={(event) => event.stopPropagation()}>
        <span className="truncate">{item.filename}</span>
        <div className="flex shrink-0 items-center gap-3">
          <div className="flex items-center gap-1" role="group" aria-label="Zoom">
            <button type="button" aria-label="Zoom out" onClick={zoomOut} disabled={view.scale <= MIN_SCALE} className="rounded px-2 py-0.5 hover:bg-[#3f4147] disabled:opacity-40">
              −
            </button>
            <button type="button" aria-label="Reset zoom" title="Reset zoom" onClick={reset} className="min-w-[4.5rem] rounded px-2 py-0.5 text-center tabular-nums hover:bg-[#3f4147]">
              {Math.round(view.scale * 100)}%
            </button>
            <button type="button" aria-label="Zoom in" onClick={zoomIn} disabled={view.scale >= MAX_SCALE} className="rounded px-2 py-0.5 hover:bg-[#3f4147] disabled:opacity-40">
              +
            </button>
          </div>
          {isWebAddress(item.url) && (
            <button type="button" onClick={() => void call("openExternal", item.url)} className="text-[#00a8fc] hover:underline">
              Open in browser
            </button>
          )}
          <button type="button" aria-label="Close image" onClick={onClose} className="rounded p-1 hover:bg-[#3f4147]">
            <Icon name="close" className="h-5 w-5" />
          </button>
        </div>
      </div>
      <div
        ref={stageRef}
        onClick={(event) => {
          draggedRef.current = false;
          event.stopPropagation();
        }}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={endDrag}
        onPointerCancel={endDrag}
        className={`flex max-h-[80vh] max-w-[90vw] items-center justify-center overflow-hidden ${view.scale > MIN_SCALE ? "cursor-grab active:cursor-grabbing" : ""}`}
        style={{ touchAction: "none" }}
      >
        <img
          src={item.url}
          alt={item.filename}
          referrerPolicy="no-referrer"
          draggable={false}
          onDoubleClick={() => (view.scale > MIN_SCALE ? reset() : zoomTo(2))}
          className="max-h-[80vh] max-w-[90vw] select-none object-contain"
          style={{ transform: `translate(${view.x}px, ${view.y}px) scale(${view.scale})`, transformOrigin: "center" }}
        />
      </div>
    </div>,
    document.body,
  );
}

// A file attached to a message: its name and size, which open the file in the browser. A text file also has a preview, which is loaded
// when it's asked for and shows only the start of the file.
function FileChip({ item }: { item: Attachment }) {
  const [previewing, setPreviewing] = useState(false);
  const [preview, setPreview] = useState<{ text: string; truncated: boolean } | null>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const openable = isWebAddress(item.url);
  const openFile = () => void call("openExternal", item.url);
  const togglePreview = () => {
    if (previewing) {
      setPreviewing(false);
      return;
    }
    setPreviewing(true);
    if (preview !== null || loading) return;
    setLoading(true);
    setError(null);
    previewFile(item.url).then(
      (result) => {
        setPreview(result);
        setLoading(false);
      },
      (reason: Error) => {
        setError(reason.message);
        setLoading(false);
      },
    );
  };
  const label = (
    <>
      <span className="truncate">{item.filename}</span>
      <span className="shrink-0 text-xs text-[#949ba4]">{formatSize(item.size)}</span>
    </>
  );
  return (
    <div className="w-full">
      <div className="flex w-fit max-w-[400px] items-center gap-3 rounded bg-[#2b2d31] px-3 py-2 text-sm">
        {openable ? (
          <button className="flex min-w-0 flex-1 items-center gap-3 text-left text-[#00a8fc] hover:underline" onClick={openFile}>
            {label}
          </button>
        ) : (
          <span className="flex min-w-0 flex-1 items-center gap-3">{label}</span>
        )}
        {openable && canPreview(item.filename) && (
          <button type="button" aria-expanded={previewing} onClick={togglePreview} className="shrink-0 rounded px-2 py-0.5 text-xs text-[#dbdee1] hover:bg-[#3f4147]">
            {previewing ? "Hide" : "Preview"}
          </button>
        )}
      </div>
      {previewing && loading && <p className="px-3 pt-1 text-xs text-[#949ba4]">Loading preview…</p>}
      {previewing && error && (
        <p role="alert" className="px-3 pt-1 text-sm text-[#f23f43]">
          {error}
        </p>
      )}
      {previewing && preview && <FilePreview text={preview.text} truncated={preview.truncated} onOpen={openFile} />}
    </div>
  );
}

// A web link's card, read from its page when it's asked for. Its title opens the link in the browser.
function LinkCardPreview({ url }: { url: string }) {
  const [open, setOpen] = useState(false);
  const [card, setCard] = useState<{ title: string; description: string; image: string; site: string } | null>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const toggle = () => {
    if (open) {
      setOpen(false);
      return;
    }
    setOpen(true);
    if (card !== null || loading) return;
    setLoading(true);
    setError(null);
    linkPreview(url).then(
      (result) => {
        setCard(result);
        setLoading(false);
      },
      (reason: Error) => {
        setError(reason.message);
        setLoading(false);
      },
    );
  };
  return (
    <div className="mt-1 max-w-[520px]">
      <button type="button" aria-expanded={open} onClick={toggle} className="text-xs text-[#949ba4] hover:text-[#dbdee1] hover:underline">
        {open ? "Hide preview" : "Preview link"}
      </button>
      {open && loading && <p className="pt-1 text-xs text-[#949ba4]">Loading preview…</p>}
      {open && error && (
        <p role="alert" className="pt-1 text-sm text-[#f23f43]">
          {error}
        </p>
      )}
      {open && card !== null && (
        <div className="mt-1 flex gap-3 rounded border-l-4 border-[#4e5058] bg-[#2b2d31] p-3">
          <div className="min-w-0 flex-1">
            {card.site && <p className="text-xs text-[#949ba4]">{card.site}</p>}
            <button type="button" onClick={() => void call("openExternal", url)} className="block max-w-full truncate text-left font-semibold text-[#00a8fc] hover:underline">
              {card.title || url}
            </button>
            {card.description && <p className="mt-1 line-clamp-3 text-sm text-[#dbdee1]">{card.description}</p>}
          </div>
          {card.image && (
            <img
              src={card.image}
              alt=""
              loading="lazy"
              decoding="async"
              referrerPolicy="no-referrer"
              onError={(event) => (event.currentTarget.style.display = "none")}
              className="h-20 w-20 shrink-0 rounded object-cover"
            />
          )}
        </div>
      )}
    </div>
  );
}

// The first lines of a text file, drawn as plain text. Its characters are never read as markup.
function FilePreview({ text, truncated, onOpen }: { text: string; truncated: boolean; onOpen: () => void }) {
  const lines = text.replace(/\r\n/g, "\n").split("\n");
  const shown = lines.slice(0, PREVIEW_LINES).join("\n");
  const more = truncated || lines.length > PREVIEW_LINES;
  return (
    <div className="mt-1 w-full overflow-hidden rounded bg-[#1e1f22]">
      <pre aria-label="File preview" className="max-h-[320px] overflow-auto whitespace-pre p-3 font-mono text-xs leading-5 text-[#dbdee1]">
        {shown}
      </pre>
      {more && (
        <p className="border-t border-[#2b2d31] px-3 py-1.5 text-xs text-[#949ba4]">
          Showing the start of the file.{" "}
          <button type="button" onClick={onOpen} className="text-[#00a8fc] hover:underline">
            Open the full file
          </button>
        </p>
      )}
    </div>
  );
}

const PREVIEW_LINES = 40;

// The card under a message that started a thread: its name and count. Clicking it opens the thread.
function ThreadCard({ thread, onOpen }: { thread: MessageThread; onOpen: () => void }) {
  const count = thread.messageCount === 1 ? "1 message" : `${thread.messageCount} messages`;
  return (
    <button
      type="button"
      onClick={onOpen}
      className="mt-1 flex max-w-[520px] items-center gap-3 rounded border border-[#3f4147] bg-[#2b2d31] px-3 py-2 text-left hover:bg-[#35373c]"
    >
      <Icon name="thread" className="h-5 w-5 shrink-0 text-[#b5bac1]" />
      <span className="min-w-0 flex-1">
        <span className="block truncate text-[15px] font-medium text-[#00a8fc]">{thread.name}</span>
        <span className="block text-xs text-[#949ba4]">{count}</span>
      </span>
    </button>
  );
}

// The top of a channel, once its first message is reached.
function ChannelStart({ name, dm }: { name: string; dm: boolean }) {
  return (
    <div className="px-4 pt-4 pb-4">
      <span aria-hidden className="mb-4 flex h-16 w-16 items-center justify-center rounded-full bg-[#41434a] text-white">
        <Icon name={dm ? "members" : "hash"} className="h-9 w-9" />
      </span>
      <h2 className="text-[32px] font-bold text-white">{dm ? name : `Welcome to #${name}!`}</h2>
      <p className="text-[15px] text-[#b5bac1]">
        {dm ? `This is the beginning of your direct message history with ${name}.` : `This is the start of the #${name} channel.`}
      </p>
    </div>
  );
}

function EmbedCard({ embed }: { embed: Embed }) {
  const color = embed.color === null ? "#4e5058" : `#${embed.color.toString(16).padStart(6, "0")}`;
  return (
    <div className="mt-2 flex max-w-[520px] overflow-hidden rounded bg-[#2b2d31]" style={{ borderLeft: `4px solid ${color}` }}>
      <div className="min-w-0 flex-1 px-4 py-3 text-sm">
        {embed.title &&
          (isWebAddress(embed.url) ? (
            <button
              className="block text-left font-semibold text-[#00a8fc] hover:underline"
              onClick={() => void call("openExternal", embed.url)}
            >
              {embed.title}
            </button>
          ) : (
            <p className="font-semibold text-white">{embed.title}</p>
          ))}
        {embed.description && <p className="mt-1 whitespace-pre-wrap break-words text-[#dbdee1]">{embed.description}</p>}
        {embed.image && isWebAddress(embed.image) && (
          <img src={embed.image} alt="" loading="lazy" decoding="async" referrerPolicy="no-referrer" className="mt-2 max-h-80 rounded" />
        )}
        {embed.footer && <p className="mt-2 text-xs text-[#949ba4]">{embed.footer}</p>}
      </div>
    </div>
  );
}

function formatSize(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

// True when a message mentions the signed-in user, by name or by @everyone.
function mentionsMe(message: Message, meId: string | null): boolean {
  return meId !== null && (message.mentionEveryone || message.mentions.some((user) => user.id === meId));
}

// Messages from the same person within this many minutes, with no reply, are drawn as one group.
const GROUP_MINUTES = 7;

// True when `message` continues the group `previous` belongs to: same author, soon after, and not a reply.
function isGrouped(previous: Message | undefined, message: Message): boolean {
  if (!previous || message.reply || previous.authorName !== message.authorName || previous.authorAvatarUrl !== message.authorAvatarUrl) return false;
  const gap = Date.parse(message.timestamp) - Date.parse(previous.timestamp);
  return Number.isFinite(gap) && gap >= 0 && gap < GROUP_MINUTES * 60_000;
}

// The time of day, for a grouped message's gutter.
function formatClock(timestamp: string): string {
  const date = new Date(timestamp);
  return Number.isNaN(date.getTime()) ? "" : date.toLocaleTimeString(undefined, { hour: "2-digit", minute: "2-digit" });
}

function formatTime(timestamp: string): string {
  const date = new Date(timestamp);
  return Number.isNaN(date.getTime()) ? "" : date.toLocaleString(undefined, { dateStyle: "short", timeStyle: "short" });
}

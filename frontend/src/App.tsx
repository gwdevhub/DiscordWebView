import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { on, call } from "./host";
import { attachLimitError, formatSize, toBase64 } from "./attachments";
import { activeMention, candidatesFrom, insertMention, matchesFor, wireText, type Candidate } from "./mentions";
import { deleteMessage, editMessage, sendMessageWithFiles, disconnectAccount, getAccount, getCachedLayout, getCachedMessages, getChannels, getDirectMessages, getGuilds, getMe, getMessages, getStoredMessages, markRead, sendMessage, setReaction, getPins, getThreads, getMemberList } from "./data";
import { addNewer, addOlder, applyLive, applyReaction, mergeLatest, type ReactionEvent, railEntries, type AccountState, type Channel, type DirectMessage, type Guild, type GuildFolder, type LiveMessage, type Message, type MemberListView, type UnreadEntry, type UnreadSnapshot } from "./model";
import { TitleBar } from "./components/TitleBar";
import { GuildRail } from "./components/GuildRail";
import { ChannelList } from "./components/ChannelList";
import { DirectMessageList } from "./components/DirectMessageList";
import { MessageList } from "./components/MessageList";
import { Icon } from "./components/Icon";
import { SidePanel, type Panel } from "./components/SidePanel";

// How many messages the host sends for each request, the newest page first and then each older one.
const PAGE_SIZE = 50;

// A file waiting to be sent with the draft.
interface PendingFile {
  key: number;
  file: File;
  preview: string | null;
}
import { ConnectAccount } from "./components/ConnectAccount";
import { UserPanel } from "./components/UserPanel";

// The main screen. Until an account is connected, the page asks for its code. Then the home screen (direct messages) or a server
// (its channels), and the messages of the chosen channel or conversation. Each list loads when its parent is chosen.
export function App() {
  const [account, setAccount] = useState<AccountState | null>(null);
  const [me, setMe] = useState<string | null>(null);
  const [meAvatar, setMeAvatar] = useState<string | null>(null);
  // The signed-in user's id, so a message that mentions them can be marked.
  const [meId, setMeId] = useState<string | null>(null);
  const [guilds, setGuilds] = useState<Guild[] | null>(null);
  // The user's folders and server order, from the live connection. Until it arrives, the servers keep the order they were listed in.
  const [folders, setFolders] = useState<GuildFolder[]>([]);
  const [openFolder, setOpenFolder] = useState<string | null>(null);
  // What the host says is unread. Channels and servers that aren't listed are read.
  const [unread, setUnread] = useState<UnreadSnapshot>({ channels: [], guilds: [] });
  const [directMessages, setDirectMessages] = useState<DirectMessage[]>([]);
  // The chosen server, or null on the home screen.
  const [guildId, setGuildId] = useState<string | null>(null);
  const [channels, setChannels] = useState<Channel[]>([]);
  const [channelId, setChannelId] = useState<string | null>(null);
  const [messages, setMessages] = useState<Message[]>([]);
  // False when the window doesn't reach the newest message of the channel. Refs mirror the state for the handlers that run later.
  const [atNewest, setAtNewest] = useState(true);
  // Shown while the newer messages load. Clearing it re-renders the list, which then asks for the next page if it is still at the bottom.
  const [loadingNewer, setLoadingNewer] = useState(false);
  const atNewestRef = useRef(true);
  const messagesRef = useRef<Message[]>([]);
  messagesRef.current = messages;
  // Whether the open channel has messages older than those shown, and whether a page of them is being loaded.
  const [hasOlder, setHasOlder] = useState(false);
  // What the user is typing in the open channel, the message they are replying to, and a send in progress or its last error.
  const [draft, setDraft] = useState("");
  // Where the caret is in the draft, the mention completion's highlighted row, the "@" it was dismissed at, and the people picked from it.
  const [caret, setCaret] = useState(0);
  const [suggestionIndex, setSuggestionIndex] = useState(0);
  const [dismissedAt, setDismissedAt] = useState<number | null>(null);
  const [picked, setPicked] = useState<Candidate[]>([]);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const caretToRestore = useRef<number | null>(null);
  const [replyingTo, setReplyingTo] = useState<Message | null>(null);
  const [sending, setSending] = useState(false);
  const [sendError, setSendError] = useState<string | null>(null);
  // The panel beside the messages, and what it shows: the channel's pins, or the server's active threads.
  const [panel, setPanel] = useState<Panel | null>(null);
  const [pins, setPins] = useState<Message[] | null>(null);
  const [threads, setThreads] = useState<Channel[] | null>(null);
  // The server's member list for the open channel, how many rows of it are asked for, and a count that changes when Discord updates it.
  const [members, setMembers] = useState<MemberListView | null>(null);
  const [memberEnd, setMemberEnd] = useState(99);
  const [membersVersion, setMembersVersion] = useState(0);
  const [panelError, setPanelError] = useState<string | null>(null);
  // True once the channel's newest page has come from Discord. The beginning of the channel is shown only after that.
  const [loaded, setLoaded] = useState(false);
  const [loadingOlder, setLoadingOlder] = useState(false);
  const loadingRef = useRef(false);
  // Whether older pages were loaded for the open channel, so a fresh newest page doesn't take the older ones' place.
  const olderLoadedRef = useRef(false);
  const guildRef = useRef<string | null>(null);
  const [error, setError] = useState<string | null>(null);
  // Set when Discord can't be reached but the messages on screen come from this computer's store.
  const [offline, setOffline] = useState(false);
  const [updateAvailable, setUpdateAvailable] = useState(false);
  // The live connection's state: "connecting", "online", "reconnecting", "rejected" or "stopped".
  const [live, setLive] = useState<string | null>(null);
  // The open channel, read by the live handler, which is set up once.
  const channelRef = useRef<string | null>(null);

  const home = guildId === null;

  useEffect(() => on("update", (data) => setUpdateAvailable(Boolean((data as { available?: boolean }).available))), []);

  useEffect(() => on("gateway", (data) => setLive((data as { state: string }).state)), []);

  useEffect(() => on("unread", (data) => setUnread(data as UnreadSnapshot)), []);

  const unreadChannels = useMemo(() => new Map(unread.channels.map((entry: UnreadEntry) => [entry.id, entry])), [unread]);
  const unreadGuilds = useMemo(() => new Map(unread.guilds.map((entry: UnreadEntry) => [entry.id, entry])), [unread]);

  useEffect(() => on("guildLayout", (data) => setFolders((data as { folders: GuildFolder[] }).folders)), []);
  // The order from the last connection shows at once. The live order replaces it only if it arrived first, so it is never overwritten.
  useEffect(() => {
    getCachedLayout().then(
      (saved) => setFolders((current) => (current.length === 0 ? saved : current)),
      () => undefined,
    );
  }, []);

  const entries = useMemo(() => railEntries(guilds ?? [], folders), [guilds, folders]);

  // A change in the open channel is applied to its messages. Changes to other channels are not held.
  useEffect(
    () =>
      on("message", (data) => {
        const event = data as LiveMessage;
        if (event.channelId !== channelRef.current) return;
        setMessages((list) => applyLive(list, event, atNewestRef.current));
      }),
    [],
  );

  useEffect(() => {
    getAccount().then(setAccount, (reason: Error) => setError(reason.message));
  }, []);

  useEffect(() => {
    if (!account?.connected) return;
    getGuilds().then(setGuilds, (reason: Error) => setError(reason.message));
    getDirectMessages().then(setDirectMessages, (reason: Error) => setError(reason.message));
    getMe().then(
      (user) => {
        setMe(user.name);
        setMeAvatar(user.avatarUrl);
        setMeId(user.id);
      },
      () => setMe(null),
    );
  }, [account?.connected]);

  useEffect(() => {
    if (guildId === null) return;
    setChannelId(null);
    setMessages([]);
    getChannels(guildId).then(setChannels, (reason: Error) => setError(reason.message));
  }, [guildId]);

  useEffect(() => {
    guildRef.current = guildId;
  }, [guildId]);

  useEffect(() => {
    channelRef.current = channelId;
    // Opening a channel marks it read here. Nothing is sent to Discord yet.
    if (channelId !== null) void markRead(channelId).catch(() => undefined);
  }, [channelId]);

  useEffect(() => {
    if (channelId === null) return;
    // The cache shows first, if it has anything. The fetched newest page then replaces what it covers, unless it has already arrived.
    let answered = false;
    olderLoadedRef.current = false;
    atNewestRef.current = true;
    setAtNewest(true);
    setOffline(false);
    // The previous channel's answer doesn't carry over: this one's older messages are unknown until its first page arrives.
    setHasOlder(false);
    setLoaded(false);
    setReplyingTo(null);
    setSendError(null);
    setDraft("");
    setPicked([]);
    setDismissedAt(null);
    setMessages([]);
    const stored = getCachedMessages(channelId).catch(() => [] as Message[]);
    stored.then((cached) => {
      if (answered || channelRef.current !== channelId || cached.length === 0) return;
      setMessages(cached);
      setHasOlder(cached.length >= PAGE_SIZE);
    });
    getMessages(channelId).then(
      (list) => {
        answered = true;
        if (channelRef.current !== channelId) return;
        setMessages((current) => mergeLatest(current, list));
        setHasOlder(list.length >= PAGE_SIZE || olderLoadedRef.current);
        setLoaded(true);
        setOffline(false);
      },
      (reason: Error) => {
        // Without a connection, the stored messages for the channel stay readable and the page says it is offline. Without any, the error shows.
        void stored.then((cached) => {
          if (answered || channelRef.current !== channelId) return;
          if (cached.length === 0 && messagesRef.current.length === 0) {
            setError(reason.message);
            return;
          }
          if (messagesRef.current.length === 0) {
            setMessages(cached);
            setHasOlder(cached.length >= PAGE_SIZE);
          }
          setOffline(true);
          setLoaded(false);
        });
      },
    );
  }, [channelId]);

  // Discord changed a server, a channel or a conversation: its list is fetched again.
  useEffect(
    () =>
      on("listChanged", (data) => {
        const event = data as { kind: string; guildId?: string };
        if (event.kind === "guilds") getGuilds().then(setGuilds, (reason: Error) => setError(reason.message));
        else if (event.kind === "directMessages") getDirectMessages().then(setDirectMessages, (reason: Error) => setError(reason.message));
        else if (event.kind === "channels" && event.guildId === guildRef.current && event.guildId)
          getChannels(event.guildId).then(setChannels, (reason: Error) => setError(reason.message));
      }),
    [],
  );

  // The gateway changed a server's active threads: they are fetched again, so the channel list and the threads panel follow.
  useEffect(
    () =>
      on("threadsChanged", (data) => {
        const event = data as { guildId: string };
        if (event.guildId === guildId) getThreads(event.guildId).then(setThreads, () => setThreads(null));
      }),
    [guildId],
  );

  // A reaction was added or taken away on a message in the open channel.
  useEffect(
    () =>
      on("reaction", (data) => {
        const event = data as ReactionEvent;
        if (event.channelId !== channelRef.current) return;
        setMessages((list) => applyReaction(list, event.messageId, event.change));
      }),
    [],
  );

  const setWindowAtNewest = (value: boolean) => {
    atNewestRef.current = value;
    setAtNewest(value);
  };

  // Asks for the page of messages before the oldest one in the window: from the store when it holds a full page, otherwise from Discord.
  // Only one page is asked for at a time.
  const loadOlder = () => {
    const channel = channelId;
    const before = messagesRef.current[0]?.id;
    if (channel === null || before === undefined || loadingRef.current || !hasOlder) return;
    loadingRef.current = true;
    setLoadingOlder(true);
    getStoredMessages(channel, before, "before")
      .catch(() => [] as Message[])
      .then((stored) => (stored.length >= PAGE_SIZE ? stored : getMessages(channel, before)))
      .then(
        (older) => {
          if (channelRef.current !== channel) return;
          const next = addOlder(messagesRef.current, older);
          setMessages(next.messages);
          if (next.trimmed) setWindowAtNewest(false);
          if (older.length > 0) olderLoadedRef.current = true;
          setHasOlder(older.length >= PAGE_SIZE);
        },
        (reason: Error) => setError(reason.message),
      )
      .finally(() => {
        loadingRef.current = false;
        setLoadingOlder(false);
      });
  };

  // Asks for the messages after the newest one in the window, when the window doesn't reach the newest message. The store is read first.
  // When it has no full page, the newest messages come from Discord, which brings the window back to the end of the channel.
  const loadNewer = () => {
    const channel = channelId;
    const after = messagesRef.current[messagesRef.current.length - 1]?.id;
    if (channel === null || after === undefined || loadingRef.current || atNewestRef.current) return;
    loadingRef.current = true;
    setLoadingNewer(true);
    getStoredMessages(channel, after, "after")
      .catch(() => [] as Message[])
      .then((stored) => {
        if (channelRef.current !== channel) return;
        if (stored.length >= PAGE_SIZE) {
          setMessages(addNewer(messagesRef.current, stored));
          return;
        }
        return getMessages(channel).then((latest) => {
          if (channelRef.current !== channel) return;
          setMessages(mergeLatest(addNewer(messagesRef.current, stored), latest));
          setWindowAtNewest(true);
        });
      })
      .catch((reason: Error) => setError(reason.message))
      .finally(() => {
        loadingRef.current = false;
        setLoadingNewer(false);
      });
  };

  const chooseHome = () => {
    setError(null);
    setGuildId(null);
    setChannelId(null);
    setMessages([]);
  };
  const chooseServer = (id: string) => {
    setError(null);
    setGuildId(id);
  };
  const chooseConversation = (id: string) => {
    setError(null);
    setGuildId(null);
    setChannelId(id);
  };
  const chooseChannel = (id: string) => {
    setError(null);
    setChannelId(id);
  };

  // The heading names the channel, or the conversation's person on the home screen.
  const dm = home ? directMessages.find((conversation) => conversation.id === channelId) : undefined;
  // A thread opened from the threads panel isn't in the server's channel list, so its name comes from the threads.
  const channelName = (channels.find((channel) => channel.id === channelId) ?? threads?.find((thread) => thread.id === channelId))?.name ?? "";
  // The panel's content is fetched when it opens, and again when the channel or server changes while it is open.
  // A new channel starts with its first rows of members.
  useEffect(() => {
    setMemberEnd(99);
    setMembers(null);
  }, [channelId]);

  // The member list of a server's channel, fetched again when Discord updates it or more rows are asked for.
  useEffect(() => {
    if (panel !== "members" || guildId === null || channelId === null || home) return;
    getMemberList(guildId, channelId, memberEnd).then(setMembers, (reason: Error) => setPanelError(reason.message));
  }, [panel, guildId, channelId, home, memberEnd, membersVersion]);

  useEffect(
    () =>
      on("membersChanged", (data) => {
        const event = data as { channelId: string };
        if (event.channelId === channelRef.current) setMembersVersion((version) => version + 1);
      }),
    [],
  );

  useEffect(() => {
    setPanelError(null);
    if (panel === "pins" && channelId !== null) {
      setPins(null);
      getPins(channelId).then(setPins, (reason: Error) => setPanelError(reason.message));
    }
  }, [panel, channelId]);

  // A server's active threads, which the channel list shows under their channels: fetched when the server opens.
  useEffect(() => {
    setThreads(null);
    if (guildId === null || home) return;
    getThreads(guildId).then(setThreads, () => setThreads([]));
  }, [guildId, home]);

  // Changes the text of one of the user's messages in the open channel. The changed message replaces the old one once Discord has it.
  const editMessageInChannel = (messageId: string, content: string) => {
    const channel = channelId;
    if (channel === null) return Promise.reject(new Error("No channel is open."));
    return editMessage(channel, messageId, content).then((message) => {
      if (channelRef.current !== channel) return;
      setMessages((list) => applyLive(list, { op: "update", channelId: channel, message }, atNewestRef.current));
    });
  };

  // Deletes one of the user's messages in the open channel. It leaves the list once Discord has removed it.
  const deleteMessageInChannel = (messageId: string) => {
    const channel = channelId;
    if (channel === null) return Promise.reject(new Error("No channel is open."));
    return deleteMessage(channel, messageId).then(() => {
      if (channelRef.current !== channel) return;
      setMessages((list) => applyLive(list, { op: "delete", channelId: channel, id: messageId }, atNewestRef.current));
    });
  };

  // Files waiting to be sent with the draft. A picture also keeps a preview, which is released when the file is taken away or sent.
  const [pending, setPending] = useState<PendingFile[]>([]);
  const pendingKey = useRef(0);
  const fileInput = useRef<HTMLInputElement>(null);
  const attachFiles = (files: File[]) => {
    if (files.length === 0) return;
    const problem = attachLimitError(pending.map((item) => item.file), files);
    if (problem) {
      setSendError(problem);
      return;
    }
    setSendError(null);
    const added = files.map((file) => ({
      key: pendingKey.current++,
      file,
      preview: file.type.startsWith("image/") ? URL.createObjectURL(file) : null,
    }));
    setPending((list) => [...list, ...added]);
  };
  const removeFile = (key: number) => {
    releaseFiles(pending.filter((item) => item.key === key));
    setPending(pending.filter((item) => item.key !== key));
  };
  const releaseFiles = (items: PendingFile[]) => {
    items.forEach((item) => item.preview && URL.revokeObjectURL(item.preview));
  };

  // The mention being typed, and the people it can complete to. Nothing is offered once it has been dismissed with Escape.
  const mention = activeMention(draft, caret);
  const suggestions = useMemo(
    () => (mention !== null && mention.start !== dismissedAt ? matchesFor(mention.query, candidatesFrom(messages, members?.members ?? null)) : []),
    [mention?.start, mention?.query, dismissedAt, messages, members],
  );
  const pickSuggestion = (person: Candidate) => {
    if (mention === null) return;
    const next = insertMention(draft, mention, caret, person.name);
    setDraft(next.text);
    setCaret(next.caret);
    caretToRestore.current = next.caret;
    setSuggestionIndex(0);
    setPicked((list) => (list.some((p) => p.id === person.id) ? list : [...list, person]));
  };
  // After a pick the caret goes just after the inserted name, which React's own update would otherwise move to the end.
  useLayoutEffect(() => {
    if (caretToRestore.current === null || inputRef.current === null) return;
    inputRef.current.setSelectionRange(caretToRestore.current, caretToRestore.current);
    caretToRestore.current = null;
  }, [draft]);

  // Sends the draft to the open channel. The sent message is added the way a message from the gateway is, so it isn't drawn twice.
  const submit = () => {
    const channel = channelId;
    const text = wireText(draft, picked);
    const files = pending;
    if (channel === null || sending || (text.trim() === "" && files.length === 0)) return;
    setSending(true);
    setSendError(null);
    // A message with files is sent with each file's bytes, read here, so a file is never sent without the text the user typed with it.
    const sent =
      files.length === 0
        ? sendMessage(channel, text, replyingTo?.id)
        : Promise.all(
            files.map(async ({ file }) => ({ name: file.name, type: file.type, data: toBase64(await file.arrayBuffer()) })),
          ).then((prepared) => sendMessageWithFiles(channel, text, replyingTo?.id, prepared));
    sent.then(
      (message) => {
        setSending(false);
        // The files were sent, so they leave the box even when the user has moved to another channel.
        setPending((list) => (list === files ? [] : list));
        releaseFiles(files);
        if (channelRef.current !== channel) return;
        setDraft((current) => (current === draft ? "" : current));
        setPicked([]);
        setReplyingTo(null);
        setMessages((list) => applyLive(list, { op: "create", channelId: channel, message }, atNewestRef.current));
        if (!atNewestRef.current) loadNewer();
      },
      (reason: Error) => {
        setSending(false);
        if (channelRef.current === channel) setSendError(reason.message);
      },
    );
  };

  const heading = dm ? { mark: "@", name: dm.name } : { mark: "#", name: channelName };
  // Every channel, thread and conversation's name by id, for the search results. Built each time: it is only read while search is open.
  const channelNames: Record<string, string> = {};
  for (const channel of [...channels, ...(threads ?? [])]) channelNames[channel.id] = channel.name;
  for (const conversation of directMessages) channelNames[conversation.id] = conversation.name;
  const channelKind = channels.find((channel) => channel.id === channelId)?.kind ?? 0;

  const disconnect = () => {
    disconnectAccount().then(
      (state) => {
        setAccount(state);
        setGuilds(null);
        setDirectMessages([]);
        setMe(null);
        setMeAvatar(null);
        chooseHome();
        setChannels([]);
        setError(null);
      },
      (reason: Error) => setError(reason.message),
    );
  };

  return (
    <div className="flex h-screen flex-col bg-[#313338] text-[#dbdee1]">
      <TitleBar
        title="Discord"
        updateAvailable={updateAvailable}
        liveState={account?.connected ? live : null}
        accountHint={account?.connected ? account.hint : null}
        onDisconnect={disconnect}
        onSettings={() => void call("openSettings")}
      />
      {error && (
        <div role="alert" className="border-b border-[#f0b232]/40 bg-[#f0b232]/10 px-4 py-2 text-sm text-[#f0b232]">
          {error}
        </div>
      )}
      {offline && error === null && (
        <div role="status" className="border-b border-[#f0b232]/40 bg-[#f0b232]/10 px-4 py-2 text-sm text-[#f0b232]">
          Offline: showing the messages stored on this computer. They update when the connection returns.
        </div>
      )}
      {account === null && error === null && <p className="p-6 text-sm text-[#949ba4]">Loading…</p>}
      {account !== null && !account.connected && (
        <div className="min-h-0 flex-1 overflow-y-auto">
          <ConnectAccount onConnected={(state) => { setError(null); setAccount(state); }} />
        </div>
      )}
      {account?.connected && (
        <div className="flex min-h-0 flex-1">
          <GuildRail
            entries={entries}
            homeSelected={home}
            selected={guildId}
            openFolder={openFolder}
            unread={unreadGuilds}
            onHome={chooseHome}
            onSelect={chooseServer}
            onToggleFolder={(id) => setOpenFolder((current) => (current === id ? null : id))}
          />
          <div className="flex w-60 shrink-0 flex-col bg-[#2b2d31]">
            {home ? (
              <DirectMessageList conversations={directMessages} selected={channelId} unread={unreadChannels} onSelect={chooseConversation} />
            ) : (
              <ChannelList
                guildName={guilds?.find((guild) => guild.id === guildId)?.name ?? ""}
                channels={channels}
                threads={threads ?? []}
                selected={channelId}
                unread={unreadChannels}
                onSelect={chooseChannel}
              />
            )}
            <UserPanel name={me} avatarUrl={meAvatar} />
          </div>
          <main className="flex min-w-0 flex-1 flex-col bg-[#313338]">
            {channelId !== null && (
              <header className="flex h-12 shrink-0 items-center gap-2 border-b border-[#26272d] px-4 shadow-sm">
                <h1 className="flex min-w-0 items-center gap-2 text-[15px] font-semibold text-white">
                  {dm ? (
                    <span className="text-lg leading-none text-[#80848e]">@</span>
                  ) : (
                    <Icon name={channelKind === 5 ? "megaphone" : "hash"} className="h-5 w-5 shrink-0 text-[#80848e]" />
                  )}
                  <span className="truncate">{heading.name}</span>
                </h1>
                <div className="ml-auto flex shrink-0 items-center gap-4 text-[#b5bac1]">
                    <button aria-label="Search messages" aria-pressed={panel === "search"} title="Search messages" onClick={() => setPanel(panel === "search" ? null : "search")} className={`hover:text-[#dbdee1] ${panel === "search" ? "text-white" : ""}`}>
                    <Icon name="search" className="h-6 w-6" />
                  </button>
                  <button aria-label="Pinned messages" aria-pressed={panel === "pins"} title="Pinned messages" onClick={() => setPanel(panel === "pins" ? null : "pins")} className={`hover:text-[#dbdee1] ${panel === "pins" ? "text-white" : ""}`}>
                    <Icon name="pin" className="h-6 w-6" />
                  </button>
                  <button aria-label="Threads" aria-pressed={panel === "threads"} title="Threads" onClick={() => setPanel(panel === "threads" ? null : "threads")} className={`hover:text-[#dbdee1] ${panel === "threads" ? "text-white" : ""}`}>
                    <Icon name="thread" className="h-6 w-6" />
                  </button>
                  {guildId !== null && !home && (
                    <button aria-label="Member list" aria-pressed={panel === "members"} title="Member list" onClick={() => setPanel(panel === "members" ? null : "members")} className={`hover:text-[#dbdee1] ${panel === "members" ? "text-white" : ""}`}>
                      <Icon name="members" className="h-6 w-6" />
                    </button>
                  )}
                  {(["bell"] as const).map((name) => (
                    <button key={name} title="Not available yet" aria-label={name} disabled className="cursor-default hover:text-[#dbdee1] disabled:opacity-60">
                      <Icon name={name} className="h-6 w-6" />
                    </button>
                  ))}
                  <label className="flex h-6 w-36 items-center gap-1 rounded bg-[#1e1f22] px-1.5 text-xs text-[#949ba4]">
                    <input
                      disabled
                      placeholder={`Search ${dm ? heading.name : "this channel"}`}
                      className="min-w-0 flex-1 bg-transparent placeholder:text-[#949ba4] focus:outline-none disabled:cursor-default"
                    />
                    <Icon name="search" className="h-4 w-4 shrink-0" />
                  </label>
                </div>
              </header>
            )}
            <div className="flex min-h-0 flex-1">
            <div className="flex min-h-0 min-w-0 flex-1 flex-col">
            {channelId !== null ? (
              <MessageList
                key={channelId}
                messages={messages}
                meId={meId}
                hasOlder={hasOlder}
                loadingOlder={loadingOlder}
                onReachTop={loadOlder}
                atNewest={atNewest}
                loadingNewer={loadingNewer}
                onReachBottom={loadNewer}
                intro={loaded && !hasOlder ? { name: heading.name, dm: dm !== undefined } : null}
                onReply={(message) => setReplyingTo(message)}
                onEdit={editMessageInChannel}
                onDelete={deleteMessageInChannel}
                onOpenThread={(thread) => {
                  // A thread that the server's list doesn't have yet is added to it, so its name and place in the list are known.
                  setThreads((list) =>
                    list === null || list.some((item) => item.id === thread.id)
                      ? list
                      : [...list, { id: thread.id, name: thread.name, kind: 11, position: 0, parentId: channelId }],
                  );
                  chooseChannel(thread.id);
                }}
                onReact={(messageId, emoji, add) => {
                  const channel = channelId;
                  if (channel === null) return;
                  // The change shows when it comes back through the gateway, so it is not counted twice.
                  setReaction(channel, messageId, emoji, add).catch((reason: Error) => setSendError(reason.message));
                }}
              />
            ) : (
              <div className="min-h-0 flex-1 overflow-y-auto">
                <Placeholder home={home} guilds={guilds} error={error} />
              </div>
            )}
            {channelId !== null && (
              <form
                className="relative shrink-0 px-4 pb-6"
                onSubmit={(event) => {
                  event.preventDefault();
                  submit();
                }}
              >
                {replyingTo && (
                  <div className="flex items-center justify-between rounded-t-lg bg-[#2b2d31] px-4 py-2 text-sm text-[#b5bac1]">
                    <span className="truncate">
                      Replying to <strong className="text-white">{replyingTo.authorName}</strong>
                    </span>
                    <button type="button" aria-label="Cancel reply" onClick={() => setReplyingTo(null)} className="ml-2 shrink-0 hover:text-white">
                      <Icon name="close" className="h-4 w-4" />
                    </button>
                  </div>
                )}
                {pending.length > 0 && (
                  <ul aria-label="Files to send" className={`flex flex-wrap gap-2 bg-[#2b2d31] px-3 py-2 ${replyingTo ? "" : "rounded-t-lg"}`}>
                    {pending.map((item) => (
                      <li key={item.key} className="flex max-w-[260px] items-center gap-2 rounded bg-[#1e1f22] p-1.5 text-sm text-[#dbdee1]">
                        {item.preview ? (
                          <img src={item.preview} alt="" className="h-10 w-10 shrink-0 rounded object-cover" />
                        ) : (
                          <span className="flex h-10 w-10 shrink-0 items-center justify-center rounded bg-[#383a40] text-xs uppercase text-[#b5bac1]">
                            {item.file.name.includes(".") ? item.file.name.split(".").pop()?.slice(0, 4) : "file"}
                          </span>
                        )}
                        <span className="min-w-0">
                          <span className="block truncate">{item.file.name}</span>
                          <span className="block text-xs text-[#949ba4]">{formatSize(item.file.size)}</span>
                        </span>
                        <button type="button" aria-label={`Remove ${item.file.name}`} onClick={() => removeFile(item.key)} disabled={sending} className="ml-auto shrink-0 hover:text-white disabled:opacity-60">
                          <Icon name="close" className="h-4 w-4" />
                        </button>
                      </li>
                    ))}
                  </ul>
                )}
                <div className={`flex items-center gap-3 bg-[#383a40] px-4 py-2.5 text-[#b5bac1] ${replyingTo || pending.length > 0 ? "rounded-b-lg" : "rounded-lg"}`}>
                  <button
                    type="button"
                    aria-label="Attach a file"
                    title="Attach a file"
                    disabled={sending}
                    onClick={() => fileInput.current?.click()}
                    className="cursor-pointer rounded-full bg-[#b5bac1] p-0.5 text-[#383a40] disabled:cursor-default disabled:opacity-60"
                  >
                    <Icon name="plus" className="h-4 w-4" />
                  </button>
                  <input
                    ref={fileInput}
                    type="file"
                    multiple
                    aria-label="Files"
                    className="hidden"
                    onChange={(event) => {
                      attachFiles(Array.from(event.target.files ?? []));
                      // The same file can be picked again after it was removed.
                      event.target.value = "";
                    }}
                  />
                  <input
                    ref={inputRef}
                    aria-label="Message"
                    aria-autocomplete="list"
                    aria-expanded={suggestions.length > 0}
                    value={draft}
                    onChange={(event) => {
                      setDraft(event.target.value);
                      setCaret(event.target.selectionStart ?? event.target.value.length);
                      setSuggestionIndex(0);
                    }}
                    onSelect={(event) => setCaret(event.currentTarget.selectionStart ?? 0)}
                    onKeyDown={(event) => {
                      if (suggestions.length === 0) return;
                      if (event.key === "ArrowDown" || event.key === "ArrowUp") {
                        event.preventDefault();
                        const step = event.key === "ArrowDown" ? 1 : -1;
                        setSuggestionIndex((index) => (index + step + suggestions.length) % suggestions.length);
                      } else if (event.key === "Enter" || event.key === "Tab") {
                        event.preventDefault();
                        pickSuggestion(suggestions[Math.min(suggestionIndex, suggestions.length - 1)]);
                      } else if (event.key === "Escape") {
                        event.preventDefault();
                        setDismissedAt(mention?.start ?? null);
                      }
                    }}
                    onPaste={(event) => {
                      // Files on the clipboard are attached. Text is pasted as usual.
                      const files = Array.from(event.clipboardData.files);
                      if (files.length === 0) return;
                      event.preventDefault();
                      if (!sending) attachFiles(files);
                    }}
                    disabled={sending}
                    maxLength={4000}
                    placeholder={dm ? `Message @${heading.name}` : `Message #${heading.name}`}
                    className="min-w-0 flex-1 bg-transparent text-[15px] text-[#dbdee1] placeholder:text-[#6d6f78] focus:outline-none disabled:opacity-60"
                  />
                  {(["gift", "gif", "sticker", "emoji", "apps"] as const).map((name) => (
                    <button key={name} type="button" aria-label={name} title="Not available yet" disabled className="cursor-default disabled:opacity-60">
                      <Icon name={name} className="h-6 w-6" />
                    </button>
                  ))}
                </div>
                {suggestions.length > 0 && (
                  <ul role="listbox" aria-label="Mention suggestions" className="absolute bottom-full left-4 right-4 mb-2 max-h-[320px] overflow-y-auto rounded bg-[#2b2d31] py-2 shadow-lg">
                    {suggestions.map((person, index) => (
                      <li
                        key={person.id}
                        role="option"
                        aria-selected={index === Math.min(suggestionIndex, suggestions.length - 1)}
                        onMouseDown={(event) => {
                          // Picked on mouse-down, so the box keeps the focus.
                          event.preventDefault();
                          pickSuggestion(person);
                        }}
                        className={`flex cursor-pointer items-center gap-2 px-3 py-1.5 text-sm text-[#dbdee1] ${
                          index === Math.min(suggestionIndex, suggestions.length - 1) ? "bg-[#404249]" : "hover:bg-[#35373c]"
                        }`}
                      >
                        <span className="font-medium">{person.name}</span>
                      </li>
                    ))}
                  </ul>
                )}
                {sendError && (
                  <p role="alert" className="pt-1 text-sm text-[#f23f43]">
                    {sendError}
                  </p>
                )}
              </form>
            )}
            </div>
            {panel !== null && channelId !== null && (
              <SidePanel
                panel={panel}
                pins={pins}
                threads={threads === null ? null : threads.filter((thread) => thread.parentId === channelId)}
                error={panelError}
                onOpenThread={(thread) => {
                  setPanel(null);
                  chooseChannel(thread.id);
                }}
                members={members}
                onMoreMembers={() => setMemberEnd((end) => Math.min(end + 100, 999))}
                onClose={() => setPanel(null)}
                search={{
                  channelId,
                  channelNames,
                  onOpen: (id) => {
                    setPanel(null);
                    chooseChannel(id);
                  },
                }}
              />
            )}
            </div>
          </main>
        </div>
      )}
    </div>
  );
}

function Placeholder({ home, guilds, error }: { home: boolean; guilds: Guild[] | null; error: string | null }) {
  if (error !== null) {
    return <p className="p-6 text-sm text-[#949ba4]">Nothing to show yet.</p>;
  }
  if (home) {
    return <p className="p-6 text-sm text-[#949ba4]">Choose a conversation to read its messages.</p>;
  }
  if (guilds === null) {
    return <p className="p-6 text-sm text-[#949ba4]">Loading…</p>;
  }
  if (guilds.length === 0) {
    return <p className="p-6 text-sm text-[#949ba4]">No servers yet.</p>;
  }
  return <p className="p-6 text-sm text-[#949ba4]">Choose a channel to read its messages.</p>;
}

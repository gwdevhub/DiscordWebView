import { useEffect, useState } from "react";
import { on, call } from "./host";
import { getChannels, getGuilds, getMessages } from "./data";
import type { Channel, Guild, Message } from "./model";
import { TitleBar } from "./components/TitleBar";
import { GuildRail } from "./components/GuildRail";
import { ChannelList } from "./components/ChannelList";
import { MessageList } from "./components/MessageList";

// The main screen: servers, then the channels of the chosen server, then the messages of the chosen channel. Each list is loaded when
// its parent is chosen, so only what is on screen is held.
export function App() {
  const [guilds, setGuilds] = useState<Guild[] | null>(null);
  const [guildId, setGuildId] = useState<string | null>(null);
  const [channels, setChannels] = useState<Channel[]>([]);
  const [channelId, setChannelId] = useState<string | null>(null);
  const [messages, setMessages] = useState<Message[]>([]);
  const [error, setError] = useState<string | null>(null);
  const [updateAvailable, setUpdateAvailable] = useState(false);

  useEffect(() => on("update", (data) => setUpdateAvailable(Boolean((data as { available?: boolean }).available))), []);

  useEffect(() => {
    getGuilds().then(setGuilds, (reason: Error) => setError(reason.message));
  }, []);

  useEffect(() => {
    if (guildId === null) return;
    setChannelId(null);
    setMessages([]);
    getChannels(guildId).then(setChannels, (reason: Error) => setError(reason.message));
  }, [guildId]);

  useEffect(() => {
    if (channelId === null) return;
    getMessages(channelId).then(setMessages, (reason: Error) => setError(reason.message));
  }, [channelId]);

  const channelName = channels.find((channel) => channel.id === channelId)?.name ?? "";

  return (
    <div className="flex h-screen flex-col bg-zinc-900 text-zinc-100">
      <TitleBar
        title="Discord"
        updateAvailable={updateAvailable}
        onSettings={() => void call("openSettings")}
      />
      {error && (
        <div role="alert" className="border-b border-amber-700 bg-amber-950 px-4 py-2 text-sm text-amber-200">
          {error}
        </div>
      )}
      <div className="flex min-h-0 flex-1">
        <GuildRail guilds={guilds ?? []} selected={guildId} onSelect={(id) => { setError(null); setGuildId(id); }} />
        {guildId !== null && (
          <ChannelList channels={channels} selected={channelId} onSelect={(id) => { setError(null); setChannelId(id); }} />
        )}
        <main className="flex min-w-0 flex-1 flex-col">
          {channelId !== null && (
            <h1 className="border-b border-zinc-800 px-4 py-2 text-sm font-semibold text-zinc-200">#{channelName}</h1>
          )}
          <div className="min-h-0 flex-1 overflow-y-auto">
            {channelId !== null ? (
              <MessageList messages={messages} />
            ) : (
              <Placeholder guilds={guilds} error={error} />
            )}
          </div>
        </main>
      </div>
    </div>
  );
}

function Placeholder({ guilds, error }: { guilds: Guild[] | null; error: string | null }) {
  if (guilds === null && error === null) {
    return <p className="p-6 text-sm text-zinc-500">Loading…</p>;
  }
  if (error !== null) {
    return <p className="p-6 text-sm text-zinc-500">Nothing to show until the account is connected.</p>;
  }
  if (guilds !== null && guilds.length === 0) {
    return <p className="p-6 text-sm text-zinc-500">No servers yet.</p>;
  }
  return <p className="p-6 text-sm text-zinc-500">Choose a channel to read its messages.</p>;
}

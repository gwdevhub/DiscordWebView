// The data the page asks the host for. The host answers from its own state; the page keeps only what's on screen.
import { call } from "./host";
import type { Channel, Guild, Message } from "./model";

export const getGuilds = () => call<Guild[]>("guilds");
export const getChannels = (guildId: string) => call<Channel[]>("channels", guildId);
export const getMessages = (channelId: string) => call<Message[]>("messages", channelId);

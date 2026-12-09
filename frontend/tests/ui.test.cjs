// Drives the built page in WebKitGTK through pwnative, with a stand-in host that answers the bridge from fixtures. It checks what a
// user sees and clicks, and it writes a screenshot of each state to SCREENSHOT_DIR when that is set.
//
//   npm run build && npm run test:ui
//
// pwnative is the submodule at tools/pwnative. Run `git submodule update --init` and `npm ci` in it first.

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { pathToFileURL } = require("node:url");

const pwnativeDir = path.join(__dirname, "..", "..", "tools", "pwnative");
if (!fs.existsSync(path.join(pwnativeDir, "node_modules", "ws"))) {
  console.error("pwnative isn't set up. Run: git submodule update --init && (cd tools/pwnative && npm ci)");
  process.exit(2);
}
const { webkit } = require(pwnativeDir);

const page = path.join(__dirname, "..", "dist", "index.html");
const shots = process.env.SCREENSHOT_DIR;

// The stand-in host. It mirrors the bridge: a request is {id, method, args}, a reply is window.hostReceive({id, result|error}).
const fixtures = `
(() => {
  // Channels the page marked as read, in the order it did.
  window.__marked = [];
  const data = {
    markRead: (id) => {
      window.__marked.push(id);
      return null;
    },
    // Pinned messages of the general channel, and the active threads of the Guild Wars Hub server.
    pins: (channel) => (channel === "11" ? [{ id: "800", authorName: "Ada", authorAvatarUrl: "", content: "Read the rules first",
      timestamp: "2026-12-07T10:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [],
      mentionEveryone: false, reply: null }] : []),
    // The member list of a channel: the first rows up to end. Tests set window.__members to change it, and record each request.
    memberList: (guild, channel, end) => {
      window.__memberCalls = [...(window.__memberCalls || []), end];
      const all = window.__members || { groups: [{ id: "online", name: "Online", count: 2 }, { id: "5", name: "developers", count: 1 }], members: [
        { id: "10", name: "Ada", avatar: "", groupId: "5", color: 16711680 },
        { id: "11", name: "Grace", avatar: "abc", groupId: "online", color: 0 },
        { id: "12", name: "Linus", avatar: "", groupId: "online", color: 255 },
      ] };
      return { groups: all.groups, members: all.members.slice(0, end + 1) };
    },
    // Changed by a test to stand for threads that start or end on Discord.
    threads: (guild) => (guild === "1" ? window.__threads || [{ id: "77", name: "night raid", kind: 11, position: 0, parentId: "11" }] : []),
    // The server order saved from the last connection: none, unless a test sets it.
    cachedLayout: () => window.__layout || [],
    // Records each reaction change the page asks for.
    reaction: (channel, message, emoji, add) => {
      window.__reacted = window.__reacted || [];
      window.__reacted.push({ channel, message, emoji, add });
      return null;
    },
    // Records each message sent. The text "fail" is refused, as Discord would refuse it.
    sendMessage: (channel, content, replyTo) => {
      window.__sent = window.__sent || [];
      window.__sent.push({ channel, content, replyTo: replyTo ?? null });
      if (content === "fail") throw new Error("Discord didn't take that message.");
      return { id: String(9000 + window.__sent.length), authorName: "Jon", authorAvatarUrl: "", content, timestamp: "2026-12-08T09:30:00Z",
        edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false,
        reply: replyTo ? { authorName: "Ada", content: "message 3" } : null };
    },
    // The user's own messages: an edit returns the changed message, and "fail" is refused, as Discord would refuse it. A delete is recorded.
    editMessage: (channel, id, content) => {
      window.__edits = window.__edits || [];
      window.__edits.push({ channel, id, content });
      if (content === "fail") throw new Error("Discord didn't take that edit.");
      return { id, authorId: "42", authorName: "Jon", authorAvatarUrl: "", content, timestamp: "2026-12-08T09:30:00Z", edited: true,
        reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null };
    },
    deleteMessage: (channel, id) => {
      window.__deletes = window.__deletes || [];
      window.__deletes.push({ channel, id });
      return null;
    },
    // Records each message sent with files: its channel, text, reply and each file's name, type and size. "fail" is refused.
    sendMessageWithFiles: (channel, content, replyTo, files) => {
      const sized = files.map((file) => ({ name: file.name, type: file.type, size: atob(file.data).length }));
      window.__sentFiles = window.__sentFiles || [];
      window.__sentFiles.push({ channel, content, replyTo: replyTo ?? null, files: sized });
      if (content === "fail") throw new Error("Discord didn't take that message.");
      return { id: String(9500 + window.__sentFiles.length), authorId: "42", authorName: "Jon", authorAvatarUrl: "", content, timestamp: "2026-12-08T09:30:00Z",
        edited: false, reactions: [], stickers: [], embeds: [], mentions: [], mentionEveryone: false, reply: null,
        attachments: sized.map((file) => ({ filename: file.name, url: "https://cdn.discordapp.com/attachments/1/2/" + file.name, contentType: file.type, size: file.size, width: 0, height: 0 })) };
    },
    // The start of an attached file. Every file is a long text file, except one named broken.txt, which the host refuses as not text.
    previewFile: (url) => {
      window.__previews = window.__previews || [];
      window.__previews.push(url);
      if (url.endsWith("/broken.txt")) throw new Error("This file isn't text, so it can't be previewed.");
      return { text: Array.from({ length: 50 }, (_, i) => "line " + i).join("\\n"), truncated: true };
    },
    // The card of a web link. A link with "nocard" in it has no tags to show, as a page without them would not.
    searchMessages: (query, channel) => {
      window.__searches = window.__searches || [];
      window.__searches.push([query, channel]);
      const stored = [
        { id: "880", channelId: "11", authorId: "77", authorName: "Grey", authorAvatarUrl: "", content: "lunch at noon?", timestamp: "2026-12-08T12:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
        { id: "881", channelId: "12", authorId: "78", authorName: "Ada", authorAvatarUrl: "", content: "Lunch was good", timestamp: "2026-12-07T12:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
      ];
      const scoped = channel ? stored.filter((hit) => hit.channelId === channel) : stored;
      return scoped.filter((hit) => hit.content.toLowerCase().includes(query.toLowerCase()));
    },
    linkPreview: (url) => {
      window.__cards = window.__cards || [];
      window.__cards.push(url);
      if (url.includes("nocard")) throw new Error("There's no preview for this link.");
      return { title: "Example page", description: "A short description of the page", image: "", site: "Example" };
    },
    account: { connected: true, hint: "wxyz" },
    accountState: () => data.account,
    me: { id: "42", name: "Jon", avatarUrl: "https://cdn.discordapp.com/avatars/42/av.webp?size=64" },
    // Many conversations are made by a test that sets window.__dmCount before the page loads.
    directMessages: () =>
      window.__dmCount
        ? Array.from({ length: window.__dmCount }, (_, i) => ({ id: \`d\${i}\`, name: \`Person \${i}\`, kind: 1, iconUrl: "" }))
        : [{ id: "500", name: "Llama Rama", kind: 1, iconUrl: "" }],
    connectAccount: (token) => {
      if (token.indexOf(" ") >= 0) throw new Error("That doesn't look like the code. Copy it again, with nothing before or after it.");
      data.account = { connected: true, hint: token.slice(-4) };
      return data.account;
    },
    openExternal: (url) => { window.__external = window.__external || []; window.__external.push(url); return null; },
    disconnectAccount: () => {
      data.account = { connected: false, hint: "" };
      return data.account;
    },
    guilds: [
      { id: "1", name: "Guild Wars Hub", iconUrl: "https://cdn.discordapp.com/icons/1/abc.webp?size=64" },
      { id: "2", name: "Rust Users", iconUrl: "" },
    ],
    channels: {
      "1": [
        { id: "10", name: "Community", kind: 4, position: 0, parentId: null },
        { id: "11", name: "general", kind: 0, position: 0, parentId: "10" },
        { id: "12", name: "lounge", kind: 2, position: 1, parentId: "10" },
      ],
      "2": [
        { id: "20", name: "help", kind: 0, position: 0, parentId: null },
        { id: "21", name: "long-history", kind: 0, position: 1, parentId: null },
        { id: "22", name: "grouped", kind: 0, position: 2, parentId: null },
      ],
    },
    // Pages of messages, oldest first, as the host sends them: the newest page, or the page before the given message.
    // What the host has cached: set by a test before the page loads.
    cachedMessages: (channel) => (window.__cached && window.__cached[channel]) || [],
    messages: (channel, before) => {
      if (window.__offline) throw new Error("Discord can't be reached.");
      const list = channel === "21" ? Array.from({ length: 300 }, (_, i) => ({
        id: String(1000 + i), authorName: i % 2 ? "Grey" : "Ada", authorAvatarUrl: "", content: \`message \${i}\`,
        timestamp: "2026-12-07T10:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [],
        mentions: [], mentionEveryone: false, reply: null,
      })) : (data.messageData[channel] || []);
      const older = before === undefined ? list : list.filter((message) => Number(message.id) < Number(before));
      return older.slice(-50);
    },
    // The store's copy of the same history: the messages before or after one message, without asking Discord.
    storedMessages: (channel, anchor, direction) => {
      if (channel !== "21") return [];
      const list = Array.from({ length: 300 }, (_, i) => ({
        id: String(1000 + i), authorName: i % 2 ? "Grey" : "Ada", authorAvatarUrl: "", content: \`message \${i}\`,
        timestamp: "2026-12-07T10:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [],
        mentions: [], mentionEveryone: false, reply: null,
      }));
      if (direction === "before") return list.filter((message) => Number(message.id) < Number(anchor)).slice(-50);
      return list.filter((message) => Number(message.id) > Number(anchor)).slice(0, 50);
    },
    messageData: {
      "22": [
        { id: "2001", authorName: "Ada", authorAvatarUrl: "", content: "first", timestamp: "2026-12-07T10:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
        { id: "2002", authorName: "Ada", authorAvatarUrl: "", content: "second, same person", timestamp: "2026-12-07T10:01:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
        { id: "2003", authorName: "Grey", authorAvatarUrl: "", content: "a different person", timestamp: "2026-12-07T10:02:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
        { id: "2004", authorName: "Grey", authorAvatarUrl: "", content: "same person, a reply", timestamp: "2026-12-07T10:03:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: { authorName: "Ada", content: "first" } },
        { id: "2005", authorName: "Grey", authorAvatarUrl: "", content: "same person, after a long gap", timestamp: "2026-12-07T10:20:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
      ],
      "20": [
        {
          id: "700", authorName: "Ada", authorAvatarUrl: "", content: "<@5> **bold** *it* \`code\` ~~gone~~ <t:1765000000:t> <:wave:123> ||secret|| https://example.com/a",
          timestamp: "2026-12-07T11:00:00Z", edited: false,
          reactions: [{ emoji: "pepe", emojiUrl: "https://cdn.discordapp.com/emojis/555.gif?size=48", count: 2, me: false }],
          embeds: [], stickers: [], mentionEveryone: false,
          mentions: [{ id: "5", name: "Ann" }],
          reply: { authorName: "Bob", content: "original words" },
          attachments: [
            { filename: "shot.png", url: "https://cdn.discordapp.com/attachments/1/2/shot.png", contentType: "image/png", size: 2048, width: 640, height: 480 },
            { filename: "notes.zip", url: "https://cdn.discordapp.com/attachments/1/2/notes.zip", contentType: "application/zip", size: 2048, width: 0, height: 0 },
          ],
        },
        {
          id: "701", authorName: "Grey", authorAvatarUrl: "", content: "", timestamp: "2026-12-07T11:05:00Z", edited: false,
          reactions: [], embeds: [], attachments: [], mentions: [], mentionEveryone: false, reply: null,
          stickers: [{ name: "wave", url: "https://cdn.discordapp.com/stickers/70.png?size=160" }],
        },
      ],
      "500": [
        { id: "600", authorName: "Llama Rama", authorAvatarUrl: "", content: "See you tonight", timestamp: "2026-12-07T09:00:00Z", edited: false,
          reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null },
      ],
      "11": [
        {
          id: "100", authorName: "Ada", authorAvatarUrl: "https://cdn.discordapp.com/avatars/1/a.webp?size=64", content: "Hello <img src=x onerror=\\"window.__xss = 1\\"> there",
          timestamp: "2026-12-07T10:00:00Z", edited: true,
          reactions: [{ emoji: "🎉", emojiUrl: "", count: 3, me: true }],
          attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null,
          embeds: [{ title: "Release notes", description: "What changed.", url: "https://example.com/notes", color: 0x5865f2,
                     image: "", footer: "Serein" }],
        },
        {
          id: "101", authorName: "Grey", authorAvatarUrl: "https://example.com/x.png", content: "", timestamp: "2026-12-07T10:05:00Z",
          edited: false, reactions: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null,
          embeds: [{ title: "Unsafe", description: "", url: "javascript:alert(1)", color: null, image: "", footer: "" }],
        },
      ],
    },
  };
  const host = window.__fixtures || data;
  window.webkit = { messageHandlers: { host: { postMessage(text) {
    const { id, method, args } = JSON.parse(text);
    window.__calls = window.__calls || [];
    window.__calls.push(method);
    setTimeout(() => {
      if (method === "version") return window.hostReceive({ id, result: "12" });
      if (method === "ready" || method === "moveDrag" || method === "toggleMaximize") return window.hostReceive({ id, result: null });
      if (!(method in host)) return window.hostReceive({ id, error: "Discord isn't connected yet, so there is nothing to show." });
      const value = host[method];
      let result;
      try {
        result = typeof value === "function" ? value(...args) : (method === "channels" || method === "messages") ? value[args[0]] || [] : value;
      } catch (e) {
        return window.hostReceive({ id, error: e.message });
      }
      window.hostReceive({ id, result });
    }, 5);
  } } } };
})();
`;

async function snap(page, name) {
  if (!shots) return;
  fs.mkdirSync(shots, { recursive: true });
  await page.screenshot({ path: path.join(shots, `${name}.png`) });
}

const tests = [];
const test = (name, fn) => tests.push({ name, fn });

// The text of each element matching selector, as the user reads it.
const texts = (tab, selector) =>
  tab.evaluate((sel) => [...document.querySelectorAll(sel)].map((e) => e.textContent.trim()), selector);
const labels = (tab, selector) =>
  tab.evaluate((sel) => [...document.querySelectorAll(sel)].map((e) => e.getAttribute("aria-label")), selector);

// Every wait in these tests gives up after this long. Nothing here should take longer than 10 seconds.
const DEFAULT_TIMEOUT_MS = 10000;

async function open(browser, init) {
  const context = await browser.newContext();
  await context.setDefaultTimeout(DEFAULT_TIMEOUT_MS);
  await context.addInitScript(init);
  const tab = await context.newPage();
  await tab.goto(pathToFileURL(page).href);
  return { context, tab };
}

// Opens the page and chooses the server and the channel named, with real clicks.
async function openChannel(tab, server, channel) {
  await tab.waitForSelector('nav[aria-label="Servers"] button');
  await tab.locator(`nav[aria-label="Servers"] button[aria-label="${server}"]`).click();
  await tab.waitForSelector('aside[aria-label="Channels"] button');
  await tab.locator('aside[aria-label="Channels"] button').filter({ hasText: channel }).click();
  await tab.waitForSelector("ol li");
}

test("lists the servers the host sends", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button');
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Rust Users"]');
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Direct messages", "Guild Wars Hub", "Rust Users"]);
    await snap(tab, "servers");
  } finally {
    await context.close();
  }
});

test("shows only text channels of the chosen server, under their category", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button');
    await tab.locator('nav[aria-label="Servers"] button[aria-label="Guild Wars Hub"]').click();
    await tab.waitForSelector('aside[aria-label="Channels"] button');
    // The category's own button comes first; its channels follow. The voice channel is listed but can't be opened.
    assert.deepEqual(await texts(tab, 'aside[aria-label="Channels"] button[aria-expanded]'), ["Community"]);
    // The thread sits under its channel, before the next one.
    await tab.waitForFunction(() => [...document.querySelectorAll('aside[aria-label="Channels"] section > button')].some((b) => b.textContent.includes("night raid")));
    assert.deepEqual(await texts(tab, 'aside[aria-label="Channels"] section > button'), ["general", "└night raid", "lounge"]);
    assert.equal(await tab.locator('aside[aria-label="Channels"] button[aria-disabled="true"]').count(), 1, "one voice channel is shown as unavailable");
  } finally {
    await context.close();
  }
});

test("reads a channel's messages, with reactions and embeds", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.deepEqual(await texts(tab, "ol li span.font-medium.text-white"), ["Ada", "Grey"]);
    assert.deepEqual(await texts(tab, "ol li time").then((t) => t.length), 2);
    const ada = await texts(tab, "ol li");
    assert.ok(ada[0].includes("(edited)"), "an edited message says so");
    const chips = await tab.evaluate(() => [...document.querySelectorAll("ol li button[aria-pressed]")].map((chip) => chip.textContent));
    assert.deepEqual(chips, ["🎉3"], "the reaction shows its count");
    // Only Discord's image host is loaded; another host's picture is never requested.
    assert.equal(await tab.evaluate(() => document.querySelectorAll('ol li img[src^="https://cdn.discordapp.com/"]').length), 1,
      "a Discord picture is shown for Ada");
    assert.equal(await tab.evaluate(() => document.querySelectorAll('img[src="https://example.com/x.png"]').length), 0,
      "another host's picture is not loaded");
    assert.deepEqual((await texts(tab, "button")).filter((t) => t === "Release notes").length, 1, "a web link title is a button");
    await snap(tab, "messages");
  } finally {
    await context.close();
  }
});

test("renders mentions, formatting, timestamps, custom emoji and links in message text", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "help");
    const body = await tab.evaluate(() => document.querySelector("ol li p").textContent);
    assert.ok(body.includes("@Ann"), "a mention shows the user's name");
    assert.ok(body.includes("bold") && body.includes("code") && body.includes("gone"), "formatting keeps its words");
    assert.equal(await tab.evaluate(() => document.querySelector("ol li p strong")?.textContent), "bold", "bold text is bold");
    assert.equal(await tab.evaluate(() => document.querySelector("ol li p em")?.textContent), "it", "italic text is italic");
    assert.equal(await tab.evaluate(() => document.querySelector("ol li p code")?.textContent), "code", "inline code is code");
    assert.equal(await tab.evaluate(() => document.querySelector("ol li p s")?.textContent), "gone", "struck text is struck");
    assert.ok(await tab.evaluate(() => document.querySelector("ol li p time")?.getAttribute("datetime")), "a timestamp is a time");
    assert.equal(await tab.evaluate(() => document.querySelector('ol li p img[alt=":wave:"]')?.getAttribute("src")),
      "https://cdn.discordapp.com/emojis/123.webp?size=48", "a custom emoji is its picture");
    // Spoilers stay hidden until clicked.
    const spoiler = tab.locator("ol li p span[role=button]").filter({ hasText: "secret" });
    assert.equal(await spoiler.getAttribute("aria-expanded"), "false", "a spoiler starts hidden");
    await spoiler.click();
    assert.equal(await spoiler.getAttribute("aria-expanded"), "true", "a spoiler shows when clicked");
    // A link opens the browser through the host.
    assert.equal(await tab.evaluate(() => [...document.querySelectorAll("ol li p button")].some((b) => b.textContent === "https://example.com/a")), true,
      "a web address is a link");
  } finally {
    await context.close();
  }
});

test("shows the reply above a message, and attachments and stickers at their sizes", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "help");
    const reply = await texts(tab, "ol li");
    assert.ok(reply[0].includes("Bob") && reply[0].includes("original words"), "the reply shows its author and text");
    // The test machine can't reach Discord's image host, so the picture fails to load and shows as a file, with its name.
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li button")].some((b) => b.textContent.includes("shot.png")));
    assert.equal(await tab.evaluate(() => document.querySelector('ol li img[alt="shot.png"]')), null, "a picture that fails to load is not left as a broken image");
    const file = await tab.evaluate(() => [...document.querySelectorAll("ol li button")].find((b) => b.textContent.includes("notes.zip"))?.textContent);
    assert.equal(file, "notes.zip2.0 KB", "a file shows its name and size");
    assert.ok(file.includes("notes.zip"), "a file is a button that opens it");
    assert.equal(await tab.evaluate(() => document.querySelector('ol li img[alt="wave"]')?.getAttribute("src")),
      "https://cdn.discordapp.com/stickers/70.png?size=160", "a sticker is its picture");
    const reaction = await tab.evaluate(() => document.querySelector('ol li img[alt="pepe"]')?.getAttribute("src"));
    assert.equal(reaction, "https://cdn.discordapp.com/emojis/555.gif?size=48", "a custom reaction is its picture");
    await snap(tab, "message-content");
  } finally {
    await context.close();
  }
});

test("opens the direct messages on the home screen, and reads one", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('aside[aria-label="Direct messages"] button');
    assert.deepEqual(await texts(tab, 'aside[aria-label="Direct messages"] button .truncate'), ["Llama Rama"]);
    assert.equal(await tab.locator('nav[aria-label="Servers"] button[aria-label="Direct messages"]').getAttribute("aria-current"), "true",
      "the home item is selected on the home screen");
    await snap(tab, "home");
    await tab.locator('aside[aria-label="Direct messages"] button').filter({ hasText: "Llama Rama" }).click();
    await tab.waitForSelector("ol li");
    assert.deepEqual(await texts(tab, "main h1"), ["@Llama Rama"]);
    assert.deepEqual(await texts(tab, "ol li p"), ["See you tonight"]);
    assert.equal(await tab.locator('aside[aria-label="Direct messages"] button').getAttribute("aria-current"), "true");
  } finally {
    await context.close();
  }
});

test("draws message text as text and does not run injected markup", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.equal((await tab.evaluate(() => document.querySelectorAll('img[src="x"]').length)), 0, "no image is created from message text");
    assert.notEqual(await tab.evaluate(() => window.__xss), 1, "the injected handler did not run");
    const body = await texts(tab, "ol li p");
    assert.ok(body.some((t) => t.includes("<img src=x")), "the markup is shown as text");
  } finally {
    await context.close();
  }
});

test("does not open a non-web link from an embed", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.equal((await texts(tab, "button")).filter((t) => t === "Unsafe").length, 0, "a javascript: title is plain text, not a link");
    assert.equal((await texts(tab, "p")).filter((t) => t === "Unsafe").length, 1);
  } finally {
    await context.close();
  }
});

test("shows the host's error when the account isn't connected", async (browser) => {
  const { context, tab } = await open(browser, fixtures.replace("const host = window.__fixtures || data;", "const host = {};"));
  try {
    await tab.waitForSelector('[role="alert"]');
    assert.deepEqual(await texts(tab, '[role="alert"]'), ["Discord isn't connected yet, so there is nothing to show."]);
    await snap(tab, "not-connected");
  } finally {
    await context.close();
  }
});

test("shows the update badge when the host sends the update event", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button');
    const badge = () => tab.evaluate(() => document.body.innerText.includes("Update available"));
    assert.equal(await badge(), false);
    await tab.evaluate(() => window.hostReceive({ event: "update", data: { available: true } }));
    await tab.waitForFunction(() => document.body.innerText.includes("Update available"));
    await tab.evaluate(() => window.hostReceive({ event: "update", data: { available: false } }));
    await tab.waitForFunction(() => !document.body.innerText.includes("Update available"));
  } finally {
    await context.close();
  }
});

const disconnected = (init) => init.replace('account: { connected: true, hint: "wxyz" }', 'account: { connected: false, hint: "" }');

test("asks for the token when no account is connected", async (browser) => {
  const { context, tab } = await open(browser, disconnected(fixtures));
  try {
    await tab.waitForSelector('input[type="password"]');
    assert.deepEqual(await texts(tab, "h1"), ["Connect your Discord account"]);
    assert.deepEqual(await texts(tab, "h2"), ["Step 1: Sign in to Discord in your browser", "Step 2: Find the code", "Step 3: Paste the code here"]);
    assert.ok(await tab.evaluate(() => [...document.querySelectorAll("button")].some((b) => b.innerText === "Open Discord in my browser")));
    await snap(tab, "connect");
  } finally {
    await context.close();
  }
});

test("connecting keeps the token out of the page and shows only its last four characters", async (browser) => {
  const { context, tab } = await open(browser, disconnected(fixtures));
  try {
    await tab.waitForSelector('input[type="password"]');
    await tab.locator('input[type="password"]').fill("abc.def-ghi.secret1234");
    await tab.locator('button[type="submit"]').click();
    await tab.waitForFunction(() => document.body.innerText.includes("Connected, code ends in 1234"));
    const html = await tab.evaluate(() => document.documentElement.innerHTML);
    assert.ok(!html.includes("abc.def-ghi.secret"), "the token is not in the page");
    assert.equal(await tab.evaluate(() => document.querySelectorAll('input[type="password"]').length), 0, "the field is gone");
    await tab.waitForSelector('nav[aria-label="Servers"] button');
  } finally {
    await context.close();
  }
});

test("a token with a space is refused, and the page says why", async (browser) => {
  const { context, tab } = await open(browser, disconnected(fixtures));
  try {
    await tab.waitForSelector('input[type="password"]');
    await tab.locator('input[type="password"]').fill("not a token");
    await tab.locator('button[type="submit"]').click();
    await tab.waitForSelector('[role="alert"]');
    assert.deepEqual(await texts(tab, '[role="alert"]'), ["That doesn't look like the code. Copy it again, with nothing before or after it."]);
    assert.equal(await tab.evaluate(() => document.body.innerText.includes("Connected, code ends in")), false);
  } finally {
    await context.close();
  }
});

test("disconnecting returns to the connect screen", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForFunction(() => document.body.innerText.includes("Connected, code ends in wxyz"));
    await tab.locator("button").filter({ hasText: "Sign out" }).click();
    await tab.waitForFunction(() => document.querySelector("h1") && document.querySelector("h1").innerText === "Connect your Discord account");
  } finally {
    await context.close();
  }
});

// Sends the page a host event, as the gateway does through the host.
const sendEvent = (tab, event, data) => tab.evaluate((args) => window.hostReceive({ event: args.event, data: args.data }), { event, data });

const liveMessage = (id, content) => ({
  id, authorName: "Live Person", authorAvatarUrl: "", content, timestamp: "2026-12-08T09:00:00Z", edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null,
});

test("servers and folders follow the user's own layout once the live connection sends it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Rust Users"]');
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Direct messages", "Guild Wars Hub", "Rust Users"]);

    // Rust Users first, then a folder holding Guild Wars Hub.
    await sendEvent(tab, "guildLayout", {
      folders: [
        { id: null, name: "", color: null, guildIds: ["2"] },
        { id: "f1", name: "Games", color: 0x5865f2, guildIds: ["1"] },
      ],
    });
    await tab.waitForFunction(() => document.querySelectorAll('nav[aria-label="Servers"] button')[1].getAttribute("aria-label") === "Rust Users");
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Direct messages", "Rust Users", "Games"]);
    assert.equal(await tab.locator('nav[aria-label="Servers"] button[aria-label="Games"]').getAttribute("aria-expanded"), "false",
      "a folder starts closed");

    // Opening the folder lists its servers under it.
    await tab.locator('nav[aria-label="Servers"] button[aria-label="Games"]').click();
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Guild Wars Hub"]');
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Direct messages", "Rust Users", "Games", "Guild Wars Hub"]);
    await snap(tab, "folder-open");
  } finally {
    await context.close();
  }
});

test("the servers start in the order saved from the last connection, before the live order arrives", async (browser) => {
  const init = fixtures.replace("const host = window.__fixtures || data;", "window.__layout = [\n  { id: null, name: '', color: null, guildIds: ['2'] },\n  { id: 'f1', name: 'Games', color: 0x5865f2, guildIds: ['1'] },\n];\nconst host = window.__fixtures || data;");
  const { context, tab } = await open(browser, init);
  try {
    // Before any live layout, the saved order is shown: Rust Users, then the Games folder.
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Games"]');
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Direct messages", "Rust Users", "Games"]);
  } finally {
    await context.close();
  }
});

test("a new message in the open channel appears as it arrives", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: liveMessage("200", "Fresh from the gateway") });
    await tab.waitForFunction(() => document.body.innerText.includes("Fresh from the gateway"));
    assert.equal((await texts(tab, "ol li")).length, 3, "the new message is added after the two loaded");
    // The same message again is not shown twice.
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: liveMessage("200", "Fresh from the gateway") });
    assert.equal((await texts(tab, "ol li")).length, 3, "a repeated message is not added twice");
  } finally {
    await context.close();
  }
});

test("a message in another channel is not shown in the open one", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "create", channelId: "99", message: liveMessage("300", "Elsewhere") });
    await tab.waitForTimeout(100);
    assert.equal(await tab.evaluate(() => document.body.innerText.includes("Elsewhere")), false);
  } finally {
    await context.close();
  }
});

test("an edit changes its message, and a deletion removes it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "update", channelId: "11", message: { ...liveMessage("101", "Edited text"), authorName: "Grey" } });
    await tab.waitForFunction(() => document.body.innerText.includes("Edited text"));
    await sendEvent(tab, "message", { op: "delete", channelId: "11", id: "100" });
    await tab.waitForFunction(() => !document.body.innerText.includes("Hello"));
    assert.deepEqual(await texts(tab, "ol li span.font-medium.text-white"), ["Grey"]);
  } finally {
    await context.close();
  }
});

test("the user's own message can be edited and deleted, and someone else's cannot", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("300", "my own words"), authorId: "42", authorName: "Jon" } });
    await tab.waitForFunction(() => document.body.innerText.includes("my own words"));
    const hasEdit = (id) => tab.evaluate((rowId) => !!document.querySelector(`li[data-id="${rowId}"] button[aria-label="Edit message"]`), id);
    assert.equal(await hasEdit("300"), true, "the user's own message can be edited");
    assert.equal(await hasEdit("100"), false, "someone else's message can't be edited");
    // The toolbar is shown on hover, so the buttons are clicked in the page as the reply test does.
    const clickIn = (id, label) => tab.evaluate(([rowId, name]) => document.querySelector(`li[data-id="${rowId}"] button[aria-label="${name}"]`).click(), [id, label]);

    // Saving sends the new text, and the message shows it once Discord has it.
    await clickIn("300", "Edit message");
    const box = tab.locator('li[data-id="300"] textarea[aria-label="Edit message"]');
    await box.waitFor();
    assert.equal(await box.inputValue(), "my own words", "the box starts with the message's text");
    await box.fill("changed words");
    await box.press("Enter");
    await tab.waitForFunction(() => document.body.innerText.includes("changed words") && !document.querySelector("textarea"));
    assert.deepEqual(await tab.evaluate(() => window.__edits), [{ channel: "11", id: "300", content: "changed words" }], "the edit is sent once");

    // Escape leaves the message as it was, and nothing is sent.
    await clickIn("300", "Edit message");
    await box.waitFor();
    await box.fill("discarded");
    await box.press("Escape");
    await tab.waitForFunction(() => !document.querySelector("textarea"));
    assert.equal((await tab.evaluate(() => window.__edits)).length, 1, "a cancelled edit sends nothing");
    assert.ok((await tab.locator('li[data-id="300"]').textContent()).includes("changed words"), "the message keeps its text");

    // A refused edit says why, and the box stays open with the text.
    await clickIn("300", "Edit message");
    await box.waitFor();
    await box.fill("fail");
    await box.press("Enter");
    await tab.waitForFunction(() => document.querySelector('li[data-id="300"] [role="alert"]')?.textContent.includes("Discord didn't take that edit."));
    assert.equal(await box.inputValue(), "fail", "the box keeps the text that was refused");
    await box.press("Escape");

    // A delete asks first: Cancel keeps the message, and a second click on Delete removes it.
    await clickIn("300", "Delete message");
    const confirm = tab.locator('li[data-id="300"] [role="group"]');
    await confirm.waitFor();
    await confirm.locator("button").nth(1).click();
    await tab.waitForFunction(() => !document.querySelector('li[data-id="300"] [role="group"]'));
    assert.equal((await tab.evaluate(() => window.__deletes || [])).length, 0, "cancelling the delete sends nothing");
    await clickIn("300", "Delete message");
    await confirm.waitFor();
    await confirm.locator("button").first().click();
    await tab.waitForFunction(() => !document.querySelector('li[data-id="300"]'));
    assert.deepEqual(await tab.evaluate(() => window.__deletes), [{ channel: "11", id: "300" }], "the delete is sent once");
  } finally {
    await context.close();
  }
});

// Files as the composer's picker or a paste hands them over: each is a File built in the page from its text.
const pickFiles = (tab, specs) =>
  tab.evaluate((list) => {
    const dt = new DataTransfer();
    for (const spec of list) dt.items.add(new File([spec.text], spec.name, { type: spec.type }));
    const input = document.querySelector('input[type="file"]');
    input.files = dt.files;
    input.dispatchEvent(new Event("change", { bubbles: true }));
  }, specs);
const chipNames = (tab) => tab.evaluate(() => [...document.querySelectorAll('ul[aria-label="Files to send"] li')].map((li) => li.querySelector("span.truncate")?.textContent));

test("a file from the picker is listed, and it is sent with the message", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.equal(await tab.locator('button[aria-label="Attach a file"]').isEnabled(), true, "the attach button works");
    await pickFiles(tab, [{ name: "note.txt", type: "text/plain", text: "hello" }]);
    await tab.waitForFunction(() => !!document.querySelector('ul[aria-label="Files to send"]'));
    assert.deepEqual(await chipNames(tab), ["note.txt"], "the chosen file is listed above the box");
    // A file can go with no text.
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForFunction(() => window.__sentFiles && window.__sentFiles.length === 1);
    assert.deepEqual(await tab.evaluate(() => window.__sentFiles[0]),
      { channel: "11", content: "", replyTo: null, files: [{ name: "note.txt", type: "text/plain", size: 5 }] }, "the file is sent to the open channel");
    await tab.waitForFunction(() => !document.querySelector('ul[aria-label="Files to send"]'));
    assert.ok((await tab.locator("ol li").last().textContent()).includes("note.txt"), "the sent message shows the file");
  } finally {
    await context.close();
  }
});

test("an image pasted into the box is attached, and it is sent with the text typed", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.evaluate(() => {
      const dt = new DataTransfer();
      dt.items.add(new File([new Uint8Array([137, 80, 78, 71])], "shot.png", { type: "image/png" }));
      document.querySelector('input[aria-label="Message"]').dispatchEvent(new ClipboardEvent("paste", { clipboardData: dt, bubbles: true, cancelable: true }));
    });
    await tab.waitForFunction(() => !!document.querySelector('ul[aria-label="Files to send"] img'));
    assert.deepEqual(await chipNames(tab), ["shot.png"], "the pasted image is listed");
    await tab.locator('input[aria-label="Message"]').fill("look");
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForFunction(() => window.__sentFiles && window.__sentFiles.length === 1);
    assert.deepEqual(await tab.evaluate(() => window.__sentFiles[0]),
      { channel: "11", content: "look", replyTo: null, files: [{ name: "shot.png", type: "image/png", size: 4 }] }, "the text and the image go together");
  } finally {
    await context.close();
  }
});

test("more files than Discord takes are refused, and the reason is shown", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await pickFiles(tab, Array.from({ length: 11 }, (_, i) => ({ name: `f${i}.txt`, type: "text/plain", text: "x" })));
    await tab.waitForFunction(() => document.querySelector('form [role="alert"]')?.textContent.includes("up to 10 files"));
    assert.deepEqual(await chipNames(tab), [], "no file is listed when the set is refused");
  } finally {
    await context.close();
  }
});

test("a refused send keeps the text and the files, so it can be sent again", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await pickFiles(tab, [{ name: "note.txt", type: "text/plain", text: "hello" }]);
    await tab.waitForFunction(() => !!document.querySelector('ul[aria-label="Files to send"]'));
    await tab.locator('input[aria-label="Message"]').fill("fail");
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForFunction(() => document.querySelector('form [role="alert"]')?.textContent.includes("Discord didn't take that message."));
    assert.deepEqual(await chipNames(tab), ["note.txt"], "the file is still listed");
    assert.equal(await tab.locator('input[aria-label="Message"]').inputValue(), "fail", "the text is still in the box");
  } finally {
    await context.close();
  }
});

test("a text file has a preview of its first lines, which hides again; other files have none", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    const file = (name, contentType) => ({ filename: name, url: `https://cdn.discordapp.com/attachments/1/2/${name}`, contentType, size: 100, width: 0, height: 0 });
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("400", "files"), authorName: "Jon", attachments: [
      file("notes.py", "text/x-python"), file("data.bin", "application/octet-stream"), file("broken.txt", "text/plain")] } });
    await tab.waitForFunction(() => document.body.innerText.includes("notes.py"));
    const row = 'li[data-id="400"]';
    assert.equal(await tab.locator(`${row} button`).filter({ hasText: "Preview" }).count(), 2, "text files have a preview, and the binary file doesn't");

    await tab.locator(`${row} button`).filter({ hasText: "Preview" }).first().click();
    await tab.waitForSelector(`${row} pre[aria-label="File preview"]`);
    const shown = await tab.evaluate(() => document.querySelector('li[data-id="400"] pre[aria-label="File preview"]').textContent);
    assert.equal(shown.split("\n").length, 40, "only the first 40 lines are drawn");
    assert.ok(shown.startsWith("line 0\nline 1"), "the preview starts at the top of the file");
    assert.equal(await tab.locator(`${row}`).getByText("Open the full file").count(), 1, "a cut-short file offers the whole file");
    assert.deepEqual(await tab.evaluate(() => window.__previews), ["https://cdn.discordapp.com/attachments/1/2/notes.py"], "only the file asked for is read");

    // The preview uses the width of the message, not the width of the file's chip.
    const widths = await tab.evaluate(() => {
      const row = document.querySelector('li[data-id="400"]');
      return { chip: row.querySelector("button[aria-expanded]").parentElement.getBoundingClientRect().width,
               preview: row.querySelector('pre[aria-label="File preview"]').getBoundingClientRect().width };
    });
    assert.ok(widths.preview > 400 && widths.preview > widths.chip * 1.5, `the preview is as wide as the message: ${JSON.stringify(widths)}`);

    await tab.locator(`${row} button`).filter({ hasText: "Hide" }).click();
    await tab.waitForFunction(() => !document.querySelector('li[data-id="400"] pre'));

    await tab.locator(`${row} button`).filter({ hasText: "Preview" }).nth(1).click();
    await tab.waitForFunction(() => document.querySelector('li[data-id="400"] [role="alert"]')?.textContent.includes("isn't text"));
    assert.ok((await tab.locator(`${row} [role="alert"]`).textContent()).includes("This file isn't text, so it can't be previewed."), "the host's reason is shown");
  } finally {
    await context.close();
  }
});

test("a web link has a preview card, which opens the link when its title is clicked", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("420", "read https://example.com/page)."), authorName: "Grey" } });
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("421", "https://nocard.example.com/"), authorName: "Grey" } });
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("422", "https://example.org/embedded"), authorName: "Grey",
      embeds: [{ title: "Shown", description: "", url: "https://example.org/embedded", color: null, image: "", footer: "" }] } });
    await tab.waitForFunction(() => document.body.innerText.includes("read https://example.com/page"));
    assert.equal(await tab.locator('li[data-id="422"]').getByText("Preview link").count(), 0, "a link Discord already shows as an embed has no card");

    await tab.locator('li[data-id="420"]').getByText("Preview link").click();
    await tab.waitForFunction(() => document.querySelector('li[data-id="420"]')?.innerText.includes("Example page"));
    const card = await tab.locator('li[data-id="420"]').innerText();
    assert.ok(card.includes("A short description of the page") && card.includes("Example"), "the card shows the site and the description");
    assert.deepEqual(await tab.evaluate(() => window.__cards), ["https://example.com/page"], "the link is read without the punctuation after it");
    await tab.locator('li[data-id="420"]').locator("button").filter({ hasText: "Example page" }).click();
    await tab.waitForFunction(() => (window.__external || []).length === 1);
    assert.deepEqual(await tab.evaluate(() => window.__external), ["https://example.com/page"], "the title opens the link");

    await tab.locator('li[data-id="421"]').getByText("Preview link").click();
    await tab.waitForFunction(() => document.querySelector('li[data-id="421"] [role="alert"]')?.textContent.includes("no preview"));
    await tab.locator('li[data-id="420"]').getByText("Hide preview").click();
    await tab.waitForFunction(() => !document.querySelector('li[data-id="420"] [role="group"], li[data-id="420"] .border-l-4'));
  } finally {
    await context.close();
  }
});

test("typing @ offers the people in the channel, and a pick is sent as a real mention", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("430", "hello there"), authorId: "77", authorName: "Grey" } });
    await tab.waitForFunction(() => document.querySelector('li[data-id="430"]') !== null);
    const box = tab.locator('input[aria-label="Message"]');
    const options = () => tab.evaluate(() => [...document.querySelectorAll('[role="listbox"] [role="option"]')].map((o) => o.textContent));

    await box.fill("hi @gr");
    await tab.waitForFunction(() => document.querySelector('[role="option"]')?.textContent === "Grey");
    await box.press("Enter");
    assert.equal(await box.inputValue(), "hi @Grey ", "Enter picks the name and doesn't send");
    assert.equal((await tab.evaluate(() => window.__sent || [])).length, 0, "picking a name sends nothing");

    await box.fill("hi @Grey there");
    await box.press("Enter");
    await tab.waitForFunction(() => (window.__sent || []).length === 1);
    assert.equal((await tab.evaluate(() => window.__sent))[0].content, "hi <@77> there", "the picked name is sent as the user's mention");

    // Escape closes the list, and it stays closed while the same "@" is being typed.
    await box.fill("yo @");
    await tab.waitForFunction(() => document.querySelector('[role="listbox"]') !== null);
    assert.deepEqual(await options(), ["Grey"], "an empty query offers the channel's people");
    await box.press("Escape");
    await tab.waitForFunction(() => document.querySelector('[role="listbox"]') === null);
    await box.fill("yo @g");
    assert.equal(await tab.evaluate(() => document.querySelector('[role="listbox"]')), null, "a dismissed list doesn't come back for the same @");
    await box.fill("");
  } finally {
    await context.close();
  }
});

test("search finds messages kept on this computer, can be limited to the channel, and opens a result", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Search messages"]').click();
    const input = tab.locator('input[aria-label="Search for"]');
    await input.waitFor();
    assert.equal(await tab.locator('[role="list"], [aria-label="Search results"]').count(), 0, "nothing is listed before a search");

    await input.fill("LUNCH");
    await tab.waitForFunction(() => document.querySelectorAll('[aria-label="Search results"] li').length === 2);
    const rows = await tab.evaluate(() => [...document.querySelectorAll('[aria-label="Search results"] li')].map((li) => li.textContent));
    assert.ok(rows[0].includes("Grey") && rows[0].includes("lunch at noon?"), "the first result is the newest match, with its author and text");
    assert.deepEqual((await tab.evaluate(() => window.__searches)).at(-1), ["LUNCH", ""], "the search covers every channel by default");

    await tab.locator('aside[aria-label="Search"] input[type="checkbox"]').check();
    await tab.waitForFunction(() => document.querySelectorAll('[aria-label="Search results"] li').length === 1);
    assert.deepEqual((await tab.evaluate(() => window.__searches)).at(-1), ["LUNCH", "11"], "limited to the open channel, the search is asked for it");

    await input.fill("nothing like this");
    await tab.waitForFunction(() => document.body.innerText.includes("No messages match."));

    await input.fill("lunch");
    await tab.locator('[aria-label="Search results"] li button').first().waitFor();
    await tab.locator('[aria-label="Search results"] li button').first().click();
    await tab.waitForFunction(() => document.querySelector('aside[aria-label="Search"]') === null);
  } finally {
    await context.close();
  }
});

test("the title bar shows the live connection's state", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector("header");
    await sendEvent(tab, "gateway", { state: "online" });
    await tab.waitForFunction(() => document.querySelector("header").innerText.includes("Live"));
    await sendEvent(tab, "gateway", { state: "reconnecting" });
    await tab.waitForFunction(() => document.querySelector("header").innerText.includes("Reconnecting"));
    await sendEvent(tab, "gateway", { state: "rejected" });
    await tab.waitForFunction(() => document.querySelector("header").innerText.includes("didn't accept the code"));
    await snap(tab, "rejected");
  } finally {
    await context.close();
  }
});

test("unread servers and channels show their markers and mention counts, and opening one marks it read", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Rust Users"]');
    await sendEvent(tab, "unread", {
      channels: [{ id: "11", unread: true, mentions: 2 }],
      guilds: [{ id: "1", unread: true, mentions: 2 }],
    });
    await tab.waitForSelector('nav[aria-label="Servers"] button[aria-label="Guild Wars Hub"][data-unread="true"]');
    assert.equal(await tab.locator('nav[aria-label="Servers"] button[aria-label="Guild Wars Hub"]').getAttribute("data-mentions"), "2",
      "the server shows its mention count");
    assert.equal(await tab.locator('nav[aria-label="Servers"] button[aria-label="Rust Users"]').getAttribute("data-unread"), null,
      "a server with nothing unread has no marker");
    await snap(tab, "unread-rail");

    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.waitForFunction(() => window.__marked.includes("11"));
    assert.equal(await tab.evaluate(() => document.querySelector('aside[aria-label="Channels"] button[data-unread="true"]') !== null), true,
      "the channel is still marked until the host says it is read");
  } finally {
    await context.close();
  }
});

// The scrolling list that holds the messages, and where it is scrolled to.
const messageScroller = (tab) => tab.evaluate(() => {
  const el = document.querySelector("ol").closest(".overflow-y-auto");
  return { top: el.scrollTop, bottomGap: el.scrollHeight - el.scrollTop - el.clientHeight };
});

test("a long channel opens at its newest message, and draws only the rows near it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    const rows = await tab.evaluate(() => document.querySelectorAll("ol li").length);
    assert.ok(rows > 0 && rows < 50, `only the rows near the window are drawn (${rows} of 300)`);
    const { bottomGap } = await messageScroller(tab);
    assert.ok(bottomGap < 60, "the list opens at the bottom, on the newest message");
  } finally {
    await context.close();
  }
});

test("scrolling up a little from the newest message moves the list, and it stays where the user left it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    const top = () => tab.evaluate(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop);
    const start = await top();
    for (let i = 0; i < 10; i++) await tab.mouse.wheel(0, -20);
    await new Promise((r) => setTimeout(r, 500));
    const after = await top();
    assert.ok(after < start - 100, `small steps up move the list (${start} to ${after})`);
    await new Promise((r) => setTimeout(r, 800));
    assert.equal(await top(), after, "the list stays where the user left it, not back at the bottom");
  } finally {
    await context.close();
  }
});

test("scrolling to the top loads older messages and keeps the view on the same message", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = 0;
      el.dispatchEvent(new Event("scroll"));
    });
    // The older page is loaded: the message that was at the top is still in the window, and older ones are drawn above it.
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li")].some((li) => li.textContent.includes("message 249")));
    await tab.waitForFunction(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop > 300);
    const top = await tab.evaluate(() => document.querySelector("ol li")?.textContent ?? "");
    const drawnNumbers = await tab.evaluate(() => [...document.querySelectorAll("ol li")].map((li) => Number(li.textContent.match(/message (\d+)/)?.[1])));
    assert.ok(drawnNumbers.some((n) => n < 250), `older messages are drawn (first drawn: ${top.slice(0, 20)})`);
    assert.ok(drawnNumbers.some((n) => n >= 250), "the view still includes messages it had before");
  } finally {
    await context.close();
  }
});

test("older messages come from the store when it has them, without asking Discord again", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = 0;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li")].some((li) => li.textContent.includes("message 249")));
    const calls = await tab.evaluate(() => window.__calls);
    assert.ok(calls.includes("storedMessages"), "the store is asked for the older messages");
    assert.equal(calls.filter((name) => name === "messages").length, 1, "Discord is asked only for the newest page");
  } finally {
    await context.close();
  }
});

test("the page keeps a window of the channel, and scrolling back down returns to the newest message", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    // Each scroll to the top loads one older page, until the start of the history is loaded. The window moves with them, so it drops the newest.
    for (let step = 0; step < 8; step++) {
      await tab.evaluate(() => {
        const el = document.querySelector("ol").closest(".overflow-y-auto");
        el.scrollTop = 0;
        el.dispatchEvent(new Event("scroll"));
      });
      await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 400)));
      await tab.waitForFunction(() => !document.body.innerText.includes("Loading older messages"), null);
    }
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li")].some((li) => li.textContent.includes("message 0")), null);
    // Scrolling back down returns to the newest message.
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = el.scrollHeight;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li")].some((li) => li.textContent.includes("message 299")), null);
  } finally {
    await context.close();
  }
});

test("when Discord can't be reached, the stored messages stay readable and the page says it is offline", async (browser) => {
  const cached = "window.__cached = { '20': [{ id: '900', authorName: 'Old', authorAvatarUrl: '', content: 'Stored earlier', timestamp: '2026-12-07T10:00:00Z', edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null }] };\nwindow.__offline = true;\n";
  const { context, tab } = await open(browser, cached + fixtures);
  try {
    await openChannel(tab, "Rust Users", "help");
    await tab.waitForFunction(() => document.body.innerText.includes("Offline: showing the messages stored"));
    const body = await tab.evaluate(() => document.querySelector("ol")?.textContent ?? "");
    assert.ok(body.includes("Stored earlier"), "the stored message is still readable");
    assert.equal(await tab.evaluate(() => document.querySelectorAll('[role="alert"]').length), 0, "no error is shown while the store has messages");
  } finally {
    await context.close();
  }
});

const distanceFromBottom = (tab) => tab.evaluate(() => {
  const el = document.querySelector("ol").closest(".overflow-y-auto");
  return el.scrollHeight - el.scrollTop - el.clientHeight;
});

test("a channel with a few messages that opens at its top does not ask for older ones", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 1500)));
    const calls = await tab.evaluate(() => window.__calls);
    assert.ok(!calls.includes("storedMessages"), "the store is not asked for older messages before the user scrolls up");
    assert.equal(calls.filter((name) => name === "messages").length, 1, "Discord is asked only for the newest page");
  } finally {
    await context.close();
  }
});

test("a list at its bottom stays there when new messages arrive", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    for (let i = 0; i < 3; i++) {
      await sendEvent(tab, "message", { op: "create", channelId: "21", message: liveMessage(String(1300 + i), `Arrived ${i}`) });
    }
    await tab.waitForFunction(() => document.body.innerText.includes("Arrived 2"));
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 300)));
    const gap = await distanceFromBottom(tab);
    assert.ok(gap < 60, `the newest message is still in view (${gap}px from the bottom)`);
  } finally {
    await context.close();
  }
});

test("a small scroll up from the bottom is not pulled back down by a new message", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    // A wheel turn up of one notch, as the browser sends it: the wheel event comes before the scroll it causes.
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.dispatchEvent(new WheelEvent("wheel", { deltaY: -20, bubbles: true }));
      el.scrollTop = el.scrollTop - 20;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 200)));
    const before = await tab.evaluate(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop);
    await sendEvent(tab, "message", { op: "create", channelId: "21", message: liveMessage("1401", "Small step") });
    await tab.waitForFunction(() => document.body.innerText.includes("Small step"));
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 300)));
    const after = await tab.evaluate(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop);
    assert.ok(Math.abs(after - before) < 3, `the view stays after a small scroll up (${before} → ${after})`);
  } finally {
    await context.close();
  }
});

test("a list the user has scrolled up keeps its place when new messages arrive", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = el.scrollHeight - el.clientHeight - 500;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 200)));
    const before = await tab.evaluate(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop);
    await sendEvent(tab, "message", { op: "create", channelId: "21", message: liveMessage("1400", "Not pulled down") });
    await tab.waitForFunction(() => window.__calls.length > 0);
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 300)));
    const after = await tab.evaluate(() => document.querySelector("ol").closest(".overflow-y-auto").scrollTop);
    assert.ok(Math.abs(after - before) < 3, `the view stays where the user left it (${before} → ${after})`);
  } finally {
    await context.close();
  }
});

// The message at the top of the list's view, and how far below the top of the view it starts.
const topRow = (tab) => tab.evaluate(() => {
  const scroller = document.querySelector("ol").closest(".overflow-y-auto");
  const top = scroller.getBoundingClientRect().top;
  for (const row of scroller.querySelectorAll("li[data-id]")) {
    const rect = row.getBoundingClientRect();
    if (rect.bottom > top) return { id: row.dataset.id, offset: rect.top - top };
  }
  return null;
});

test("loading older messages above the view does not move the message the user is reading", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "long-history");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("message 299"));
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = 1500;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 300)));
    // Scrolling near the top asks for the older page, and the message at the top of the view is the one to keep in place.
    const calls = await tab.evaluate(() => window.__calls.length);
    await tab.evaluate(() => {
      const el = document.querySelector("ol").closest(".overflow-y-auto");
      el.scrollTop = 250;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.waitForFunction((n) => window.__calls.length > n, calls);
    const before = await topRow(tab);
    assert.ok(before && before.id, "a message is at the top of the view");
    await tab.waitForFunction(() => !document.body.innerText.includes("Loading older messages"), null);
    await tab.evaluate(() => new Promise((resolve) => setTimeout(resolve, 300)));
    const after = await tab.evaluate((id) => {
      const scroller = document.querySelector("ol").closest(".overflow-y-auto");
      const row = scroller.querySelector(`li[data-id="${id}"]`);
      return row ? row.getBoundingClientRect().top - scroller.getBoundingClientRect().top : null;
    }, before.id);
    assert.ok(after !== null, "the message the user was reading is still drawn");
    assert.ok(Math.abs(after - before.offset) < 3, `the message stays where it was (${before.offset} → ${after})`);
  } finally {
    await context.close();
  }
});

test("a reaction chip adds or removes the user's reaction, and the quick row adds one", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    // The first chip on the first message is someone else's reaction: clicking it adds the user's own.
    const chips = await tab.evaluate(() => [...document.querySelectorAll("ol li button[aria-pressed]")].map((b) => b.getAttribute("aria-pressed")));
    assert.ok(chips.length > 0, "the messages have reaction chips");
    await tab.locator("ol li button[aria-pressed]").first().click();
    await tab.waitForFunction(() => window.__reacted && window.__reacted.length === 1);
    const first = await tab.evaluate(() => window.__reacted[0]);
    assert.equal(first.channel, "11", "the reaction is for the open channel");
    assert.equal(first.add, chips[0] !== "true", "a chip the user hasn't reacted to adds the reaction");

    // The quick row opens from the message's toolbar and adds the chosen emoji.
    await tab.evaluate(() => document.querySelector('ol li button[aria-label="Add reaction"]').click());
    await tab.waitForSelector('button[aria-label="React 👍"]');
    await tab.locator('button[aria-label="React 👍"]').click();
    await tab.waitForFunction(() => window.__reacted.length === 2);
    const second = await tab.evaluate(() => window.__reacted[1]);
    assert.deepEqual([second.emoji, second.add], ["👍", true], "the quick row adds the emoji");
  } finally {
    await context.close();
  }
});

test("the quick reaction row closes on a click elsewhere, and on Escape", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    const open = () => tab.evaluate(() => document.querySelector("[data-quick-reactions]") !== null);
    await tab.evaluate(() => document.querySelector('ol li button[aria-label="Add reaction"]').click());
    assert.ok(await open(), "the row opens");
    await tab.locator("h1").click();
    assert.ok(!(await open()), "a click elsewhere closes it");
    await tab.evaluate(() => document.querySelector('ol li button[aria-label="Add reaction"]').click());
    await tab.keyboard.press("Escape");
    assert.ok(!(await open()), "Escape closes it");
  } finally {
    await context.close();
  }
});

test("a message that mentions the user is marked, and one that doesn't is not", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.waitForSelector("ol li");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("300", "ping @Jon"), mentions: [{ id: "42", name: "Jon" }] } });
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: liveMessage("301", "no ping here") });
    await tab.waitForSelector('li[data-id="300"]');
    assert.equal(await tab.locator('li[data-id="300"]').getAttribute("data-mentioned"), "true", "a mention of the user is marked");
    assert.equal(await tab.locator('li[data-id="301"]').getAttribute("data-mentioned"), null, "other messages are not");
  } finally {
    await context.close();
  }
});

test("the pins button shows the channel's pinned messages beside them, read-only", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Pinned messages"]').click();
    await tab.waitForSelector('aside[aria-label="Pinned messages"] li');
    assert.equal(await tab.locator('aside[aria-label="Pinned messages"] li').first().textContent().then((t) => t.includes("Read the rules first")), true, "the pinned message is listed");
    assert.equal(await tab.locator('button[aria-label="Pinned messages"]').getAttribute("aria-pressed"), "true", "the button shows the panel is open");
    await tab.locator('aside[aria-label="Pinned messages"] button[aria-label="Close"]').click();
    await tab.waitForFunction(() => !document.querySelector('aside[aria-label="Pinned messages"]'));
    assert.equal(await tab.locator('aside[aria-label="Pinned messages"]').count(), 0, "the close button hides the panel");
  } finally {
    await context.close();
  }
});

test("a channel's active threads are listed under it in the channel list, and open like a channel", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.waitForFunction(() => [...document.querySelectorAll('aside[aria-label="Channels"] button')].some((b) => b.textContent.includes("night raid")));
    await tab.locator('aside[aria-label="Channels"] button').filter({ hasText: "night raid" }).click();
    await tab.waitForFunction(() => document.querySelector("header h1")?.textContent.includes("night raid"));
    assert.equal(await tab.locator('aside[aria-label="Channels"] button[aria-current="true"]').textContent(), "└night raid", "the open thread is marked in the list");
  } finally {
    await context.close();
  }
});

test("the threads button lists the open channel's active threads, and opens one", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Threads"]').click();
    await tab.waitForSelector('aside[aria-label="Threads"] ul button');
    await tab.locator('aside[aria-label="Threads"] button').filter({ hasText: "night raid" }).click();
    await tab.waitForFunction(() => document.querySelector("header h1")?.textContent.includes("night raid"));
    assert.equal(await tab.locator('aside[aria-label="Threads"]').count(), 0, "opening a thread closes the panel");
    assert.equal(await tab.locator('input[aria-label="Message"]').getAttribute("placeholder"), "Message #night raid", "the thread's composer names it");
  } finally {
    await context.close();
  }
});

test("a thread that starts on Discord appears in the open threads panel, without reopening it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Threads"]').click();
    await tab.waitForSelector('aside[aria-label="Threads"] ul button');
    await tab.evaluate(() => {
      window.__threads = [
        { id: "77", name: "night raid", kind: 11, position: 0, parentId: "11" },
        { id: "78", name: "dawn patrol", kind: 11, position: 0, parentId: "11" },
      ];
    });
    await sendEvent(tab, "threadsChanged", { guildId: "1" });
    await tab.waitForFunction(() => document.querySelector('aside[aria-label="Threads"]')?.textContent.includes("dawn patrol"));
    assert.equal(await tab.locator('aside[aria-label="Threads"] ul button').count(), 2, "both threads are listed");
  } finally {
    await context.close();
  }
});

test("a message that started a thread shows a card for it, and the card opens the thread", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.waitForSelector("ol li");
    await sendEvent(tab, "message", { op: "create", channelId: "11", message: { ...liveMessage("310", "lets talk loot"),
      thread: { id: "79", name: "loot talk", messageCount: 4 } } });
    await tab.waitForSelector('li[data-id="310"] button:has-text("loot talk")');
    const card = tab.locator('li[data-id="310"] button').filter({ hasText: "loot talk" });
    assert.ok((await card.textContent()).includes("4 messages"), "the card shows the count");
    await card.click();
    await tab.waitForFunction(() => document.querySelector("header h1")?.textContent.includes("loot talk"));
    assert.equal(await tab.locator('input[aria-label="Message"]').getAttribute("placeholder"), "Message #loot talk", "the thread opens as a channel");
    assert.ok(await tab.locator('aside[aria-label="Channels"] button').filter({ hasText: "loot talk" }).count() >= 1, "the thread is listed under its channel");
  } finally {
    await context.close();
  }
});

test("sends a typed message to the open channel and shows it at the end", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "grouped");
    await tab.locator('input[aria-label="Message"]').fill("hello there");
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForFunction(() => document.querySelector("ol li:last-child")?.textContent.includes("hello there"));
    const sent = await tab.evaluate(() => window.__sent);
    assert.deepEqual(sent, [{ channel: "22", content: "hello there", replyTo: null }], "the message goes to the open channel");
    assert.equal(await tab.locator('input[aria-label="Message"]').inputValue(), "", "the box is cleared after sending");
    assert.equal(await tab.evaluate(() => document.querySelectorAll("ol li").length), 6, "the sent message is added once, not drawn twice");
  } finally {
    await context.close();
  }
});

test("replies to a message: the reply names it, and it is sent with the reference", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "grouped");
    // The reply button is in the hover toolbar, which the page keeps out of sight until the row is hovered.
    await tab.evaluate(() => document.querySelector('li[data-id="2003"] button[aria-label="Reply"]').click());
    assert.ok((await tab.locator("form").textContent()).includes("Replying to Grey"), "the box says who is being replied to");
    await tab.locator('input[aria-label="Message"]').fill("agreed");
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForFunction(() => window.__sent && window.__sent.length === 1);
    assert.deepEqual(await tab.evaluate(() => window.__sent[0].replyTo), "2003", "the reply refers to the message it answers");
    assert.ok(!(await tab.locator("form").textContent()).includes("Replying to"), "the reply is cleared once sent");
  } finally {
    await context.close();
  }
});

test("a message Discord refuses stays in the box, with the reason", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "grouped");
    await tab.locator('input[aria-label="Message"]').fill("fail");
    await tab.locator('input[aria-label="Message"]').press("Enter");
    await tab.waitForSelector('form [role="alert"]');
    assert.equal(await tab.locator('form [role="alert"]').textContent(), "Discord didn't take that message.");
    assert.equal(await tab.locator('input[aria-label="Message"]').inputValue(), "fail", "the text is kept to send again");
  } finally {
    await context.close();
  }
});

test("a channel that has no older messages starts with its welcome, and its composer names it", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "grouped");
    await tab.waitForSelector("main h2");
    assert.equal(await tab.locator("main h2").first().textContent(), "Welcome to #grouped!");
    assert.equal(await tab.locator('input[disabled]').count(), 1, "the search box is shown, unavailable");
    assert.equal(await tab.locator('input[aria-label="Message"]').getAttribute("placeholder"), "Message #grouped", "the composer names the channel");
  } finally {
    await context.close();
  }
});

test("consecutive messages from one person share the first one's header", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "grouped");
    await tab.waitForFunction(() => document.querySelectorAll("ol li").length === 5);
    // Row 2 continues Ada's run; row 3 starts Grey's; row 4 is a reply; row 5 comes after a long gap. Four headers, one per row except row 2.
    const headers = await tab.evaluate(() => [...document.querySelectorAll("ol li")].map((row) => Boolean(row.querySelector(".font-medium.text-white"))));
    assert.deepEqual(headers, [true, false, true, true, true], `headers by row: ${headers}`);
  } finally {
    await context.close();
  }
});

test("a long list of direct messages draws only the rows near the window, and reaches the last one", async (browser) => {
  const { context, tab } = await open(browser, "window.__dmCount = 500;\n" + fixtures);
  try {
    await tab.waitForSelector('aside[aria-label="Direct messages"] button');
    const drawn = await tab.evaluate(() => document.querySelectorAll('aside[aria-label="Direct messages"] button').length);
    assert.ok(drawn > 0 && drawn < 60, `only the rows near the window are drawn (${drawn} of 500)`);
    await tab.evaluate(() => {
      const el = document.querySelector('aside[aria-label="Direct messages"] button').parentElement;
      el.scrollTop = el.scrollHeight;
      el.dispatchEvent(new Event("scroll"));
    });
    await tab.waitForFunction(() => [...document.querySelectorAll('aside[aria-label="Direct messages"] button')].some((b) => b.textContent.endsWith("Person 499")));
  } finally {
    await context.close();
  }
});

test("the cache is asked for first, and the newest page replaces what it covers", async (browser) => {
  const cached = "window.__cached = { '20': [{ id: '900', authorName: 'Old', authorAvatarUrl: '', content: 'Gone since', timestamp: '2026-12-07T10:00:00Z', edited: false, reactions: [], embeds: [], attachments: [], stickers: [], mentions: [], mentionEveryone: false, reply: null }] };\n";
  const { context, tab } = await open(browser, cached + fixtures);
  try {
    await openChannel(tab, "Rust Users", "help");
    await tab.waitForFunction(() => window.__calls.includes("messages"));
    const calls = await tab.evaluate(() => window.__calls);
    assert.ok(calls.indexOf("cachedMessages") < calls.indexOf("messages"), "the cache is asked for before the newest messages");
    await tab.waitForFunction(() => document.querySelector("ol")?.textContent.includes("Ada"));
    const body = await tab.evaluate(() => document.querySelector("ol")?.textContent ?? "");
    assert.ok(!body.includes("Gone since"), "a cached message the newest page doesn't have is removed");
  } finally {
    await context.close();
  }
});

test("a reaction from the gateway changes the reactions on the message it is for", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Rust Users", "help");
    await tab.waitForSelector("ol li");
    await sendEvent(tab, "reaction", { channelId: "20", messageId: "700", change: { op: "add", emoji: "👍", emojiUrl: "", me: false } });
    await tab.waitForFunction(() => [...document.querySelectorAll("ol li button[aria-pressed]")].some((chip) => chip.textContent === "👍1"));
    await sendEvent(tab, "reaction", { channelId: "20", messageId: "700", change: { op: "remove", emoji: "👍", emojiUrl: "", me: false } });
    await tab.waitForFunction(() => ![...document.querySelectorAll("ol li button[aria-pressed]")].some((chip) => chip.textContent === "👍1"));
  } finally {
    await context.close();
  }
});

test("a change to the servers or conversations is fetched again", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.waitForSelector('nav[aria-label="Servers"] button');
    const before = await tab.evaluate(() => (window.__calls || []).filter((c) => c === "guilds").length);
    await sendEvent(tab, "listChanged", { kind: "guilds" });
    await tab.waitForFunction((n) => (window.__calls || []).filter((c) => c === "guilds").length > n, before);
    const dms = await tab.evaluate(() => (window.__calls || []).filter((c) => c === "directMessages").length);
    await sendEvent(tab, "listChanged", { kind: "directMessages" });
    await tab.waitForFunction((n) => (window.__calls || []).filter((c) => c === "directMessages").length > n, dms);
  } finally {
    await context.close();
  }
});

(async () => {
  const browser = await webkit.launch({ headless: true });
  let failed = 0;
  try {
    for (const { name, fn } of tests) {
      try {
        await fn(browser);
        console.log("ok   " + name);
      } catch (error) {
        failed += 1;
        console.log("FAIL " + name + "\n     " + (error && error.message ? error.message : error));
      }
    }
  } finally {
    await browser.close();
  }
  console.log(failed === 0 ? `ui tests: all ${tests.length} passed` : `ui tests: ${failed} of ${tests.length} failed`);
  process.exit(failed === 0 ? 0 : 1);
})();

test("the member list groups members under their roles and online state, in their role colours", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Member list"]').click();
    await tab.waitForSelector('aside[aria-label="Member list"] li[data-id="10"]');
    assert.deepEqual(await texts(tab, 'aside[aria-label="Member list"] h3'), ["Online — 2", "developers — 1"]);
    assert.equal(await tab.locator('aside[aria-label="Member list"] li[data-id="10"] span.truncate').evaluate((el) => getComputedStyle(el).color), "rgb(255, 0, 0)",
      "a member's name takes its highest role's colour");
    assert.equal(await tab.locator('aside[aria-label="Member list"] li[data-id="11"] span.truncate').evaluate((el) => getComputedStyle(el).color), "rgb(219, 222, 225)",
      "a member with no coloured role keeps the default text colour");
    assert.equal(await tab.locator('aside[aria-label="Member list"] button').filter({ hasText: "Load more" }).count(), 0, "no more to load");
  } finally {
    await context.close();
  }
});

test("the member list loads more rows when asked, and closes with its panel", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await tab.evaluate(() => {
      window.__members = {
        groups: [{ id: "offline", name: "Offline", count: 150 }],
        members: Array.from({ length: 150 }, (_, index) => ({ id: String(1000 + index), name: `m${index}`, avatar: "", groupId: "offline", color: 0 })),
      };
    });
    await openChannel(tab, "Guild Wars Hub", "general");
    await tab.locator('button[aria-label="Member list"]').click();
    await tab.waitForSelector('aside[aria-label="Member list"] li[data-id="1099"]');
    assert.equal(await tab.locator('aside[aria-label="Member list"] li').count(), 100, "the first 100 rows are shown");
    await tab.locator('aside[aria-label="Member list"] button').filter({ hasText: "Load more" }).click();
    await tab.waitForSelector('aside[aria-label="Member list"] li[data-id="1149"]');
    assert.equal(await tab.locator('aside[aria-label="Member list"] li').count(), 150, "the rest are loaded");
    assert.equal(await tab.locator('aside[aria-label="Member list"] button').filter({ hasText: "Load more" }).count(), 0, "nothing left to load");
    await tab.locator('aside[aria-label="Member list"] button[aria-label="Close"]').click();
    assert.equal(await tab.locator('aside[aria-label="Member list"]').count(), 0, "closing hides the list");
  } finally {
    await context.close();
  }
});

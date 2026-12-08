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
  const data = {
    guilds: [{ id: "1", name: "Guild Wars Hub" }, { id: "2", name: "Rust Users" }],
    channels: {
      "1": [
        { id: "10", name: "Community", kind: 4, position: 0, parentId: null },
        { id: "11", name: "general", kind: 0, position: 0, parentId: "10" },
        { id: "12", name: "lounge", kind: 2, position: 1, parentId: "10" },
      ],
      "2": [{ id: "20", name: "help", kind: 0, position: 0, parentId: null }],
    },
    messages: {
      "11": [
        {
          id: "100", authorName: "Ada", content: "Hello <img src=x onerror=\\"window.__xss = 1\\"> there",
          timestamp: "2026-12-07T10:00:00Z", edited: true,
          reactions: [{ emoji: "🎉", count: 3, me: true }],
          embeds: [{ title: "Release notes", description: "What changed.", url: "https://example.com/notes", color: 0x5865f2,
                     image: "", footer: "Serein" }],
        },
        {
          id: "101", authorName: "Grey", content: "", timestamp: "2026-12-07T10:05:00Z", edited: false, reactions: [],
          embeds: [{ title: "Unsafe", description: "", url: "javascript:alert(1)", color: null, image: "", footer: "" }],
        },
      ],
    },
  };
  const host = window.__fixtures || data;
  window.webkit = { messageHandlers: { host: { postMessage(text) {
    const { id, method, args } = JSON.parse(text);
    setTimeout(() => {
      if (method === "version") return window.hostReceive({ id, result: "12" });
      if (method === "ready" || method === "moveDrag" || method === "toggleMaximize") return window.hostReceive({ id, result: null });
      if (!(method in host)) return window.hostReceive({ id, error: "Discord isn't connected yet, so there is nothing to show." });
      const value = host[method];
      const result = typeof value === "function" ? value(...args) : (method === "channels" || method === "messages") ? value[args[0]] || [] : value;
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

async function open(browser, init) {
  const context = await browser.newContext();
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
    assert.deepEqual(await labels(tab, 'nav[aria-label="Servers"] button'), ["Guild Wars Hub", "Rust Users"]);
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
    assert.deepEqual(await texts(tab, 'aside[aria-label="Channels"] button'), ["#general"],
      "the voice channel and the category itself are not listed");
    assert.deepEqual(await texts(tab, "aside h2"), ["Community"]);
  } finally {
    await context.close();
  }
});

test("reads a channel's messages, with reactions and embeds", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.deepEqual(await texts(tab, "ol li .font-medium"), ["Ada", "Grey"]);
    assert.deepEqual(await texts(tab, "ol li time").then((t) => t.length), 2);
    const ada = await texts(tab, "ol li");
    assert.ok(ada[0].includes("(edited)"), "an edited message says so");
    assert.ok(ada[0].includes("🎉 3"), "the reaction shows its count");
    assert.deepEqual((await texts(tab, "button")).filter((t) => t === "Release notes").length, 1, "a web link title is a button");
    await snap(tab, "messages");
  } finally {
    await context.close();
  }
});

test("draws message text as text and does not run injected markup", async (browser) => {
  const { context, tab } = await open(browser, fixtures);
  try {
    await openChannel(tab, "Guild Wars Hub", "general");
    assert.equal((await tab.evaluate(() => document.querySelectorAll("ol li img").length)), 0, "no image is created from message text");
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

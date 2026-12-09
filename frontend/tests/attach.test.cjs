// Drives the debug build's window through the endpoint, with pwnative's connectOverCDP. Unlike ui.test.cjs, which opens its own
// window, this attaches to the app that is already running, so it checks the app as it runs.
//
//   DW_DEBUG_PORT=9333 bin/linux/debug/discord_webview --ui      (from the repo root, after a debug build)
//   npm run test:attach
//
// PWNATIVE_DIR points at a pwnative checkout with connectOverCDP. It defaults to the tools/pwnative submodule.
// The test is non-destructive: it adds one probe element and removes it, and restores the window size it changed.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");

const pwnativeDir = process.env.PWNATIVE_DIR || path.join(__dirname, "..", "..", "tools", "pwnative");
if (!fs.existsSync(path.join(pwnativeDir, "src", "index.js"))) {
  console.error(`pwnative isn't at ${pwnativeDir}. Set PWNATIVE_DIR, or run: git submodule update --init`);
  process.exit(2);
}
const { webkit } = require(pwnativeDir);

const port = process.env.DW_DEBUG_PORT || "9333";
const endpoint = `http://127.0.0.1:${port}`;
const DEFAULT_TIMEOUT_MS = 10000;

const results = [];
async function check(name, fn) {
  try {
    await fn();
    results.push({ name, ok: true });
    console.log(`  ok    ${name}`);
  } catch (error) {
    results.push({ name, ok: false, error });
    console.log(`  FAIL  ${name}\n        ${error.message.split("\n").join("\n        ")}`);
  }
}

(async () => {
  let browser;
  try {
    browser = await webkit.connectOverCDP(endpoint);
  } catch (error) {
    console.error(`Could not attach to ${endpoint}: ${error.message}`);
    console.error(`Start the debug build with DW_DEBUG_PORT=${port} first.`);
    process.exit(2);
  }
  const page = await browser.newPage();
  page.setDefaultTimeout(DEFAULT_TIMEOUT_MS);
  const shots = fs.mkdtempSync(path.join(os.tmpdir(), "dw-attach-"));
  console.log(`Attached to ${endpoint}`);

  try {
    await check("the page has a title", async () => {
      assert.equal(typeof (await page.title()), "string");
    });

    await check("evaluates expressions and awaits promises", async () => {
      assert.equal(await page.evaluate("1 + 2"), 3);
      assert.deepEqual(await page.evaluate("Promise.resolve({ a: [1, 2] })"), { a: [1, 2] });
    });

    await check("reports a page exception as an error", async () => {
      await assert.rejects(page.evaluate("missingVariable()"), /missingVariable/);
    });

    await check("a click reaches the element under the pointer", async () => {
      await page.evaluate(`(() => {
        const probe = document.createElement("input");
        probe.id = "pwn-attach-probe";
        probe.style.cssText = "position:fixed;left:20px;top:20px;width:200px;height:30px";
        document.body.appendChild(probe);
        window.__pwnClicks = 0;
        probe.addEventListener("mousedown", () => window.__pwnClicks++);
      })()`);
      const box = await page.evaluate(`(() => {
        const r = document.getElementById("pwn-attach-probe").getBoundingClientRect();
        return [r.left + r.width / 2, r.top + r.height / 2];
      })()`);
      await page.mouse.click(box[0], box[1]);
      assert.equal(await page.evaluate("window.__pwnClicks"), 1);
    });

    await check("typed text reaches the focused input", async () => {
      await page.evaluate('document.getElementById("pwn-attach-probe").focus()');
      await page.keyboard.type("hi");
      assert.equal(await page.evaluate('document.getElementById("pwn-attach-probe").value'), "hi");
    });

    await check("a fetch can be routed and answered", async () => {
      await page.route("**/*", route => route.fulfill({ status: 200, body: "from the attach test" }));
      try {
        assert.equal(await page.evaluate("fetch('https://example.invalid/attach').then(r => r.text())"), "from the attach test");
      } finally {
        await page.unroute("**/*");
      }
      assert.equal(await page.evaluate("window.__dwFetch.enabled"), false);
    });

    await check("a screenshot is a PNG", async () => {
      const file = path.join(shots, "page.png");
      await page.screenshot({ path: file });
      const bytes = fs.readFileSync(file);
      assert.deepEqual([...bytes.subarray(1, 4)], [...Buffer.from("PNG")]);
    });

    await check("the viewport can be set and comes back", async () => {
      const before = await page.evaluate("[innerWidth, innerHeight]");
      try {
        await page.setViewportSize({ width: 700, height: 500 });
        await new Promise(resolve => setTimeout(resolve, 300));
        assert.deepEqual(await page.evaluate("[innerWidth, innerHeight]"), [700, 500]);
      } finally {
        await page.setViewportSize({ width: before[0], height: before[1] });
      }
    });
  } finally {
    await page.evaluate('document.getElementById("pwn-attach-probe")?.remove()').catch(() => {});
    await browser.close();
    fs.rmSync(shots, { recursive: true, force: true });
  }

  const failed = results.filter(r => !r.ok).length;
  console.log(`\n${results.length - failed} passed, ${failed} failed`);
  process.exit(failed ? 1 : 0);
})().catch(error => {
  console.error(error);
  process.exit(1);
});

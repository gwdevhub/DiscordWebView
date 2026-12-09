import { useState, type FormEvent } from "react";
import { call } from "../host";
import { connectAccount } from "../data";
import type { AccountState } from "../model";

interface Props {
  onConnected: (state: AccountState) => void;
}

// Asks for the code once. The text is cleared as soon as it's sent, and it's kept only on this computer.
export function ConnectAccount({ onConnected }: Props) {
  const [code, setCode] = useState("");
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const submit = (event: FormEvent) => {
    event.preventDefault();
    const sent = code.trim();
    setCode("");
    setBusy(true);
    setError(null);
    connectAccount(sent).then(
      (state) => {
        setBusy(false);
        onConnected(state);
      },
      (reason: Error) => {
        setBusy(false);
        setError(reason.message);
      },
    );
  };

  return (
    <div className="mx-auto max-w-2xl space-y-6 p-8 text-base text-zinc-300">
      <div>
        <h1 className="text-2xl font-semibold text-zinc-100">Connect your Discord account</h1>
        <p className="mt-2">
          To show your servers and messages, this program needs a short code from your Discord login. You copy it once, from
          your web browser. It stays on this computer.
        </p>
      </div>

      <section className="space-y-3">
        <h2 className="text-lg font-semibold text-zinc-100">Step 1: Sign in to Discord in your browser</h2>
        <button
          type="button"
          onClick={() => void call("openExternal", "https://discord.com/app")}
          className="rounded bg-zinc-700 px-4 py-2 font-medium text-zinc-100 hover:bg-zinc-600"
        >
          Open Discord in my browser
        </button>
        <p>Sign in as you normally do, and wait for Discord to show your servers.</p>
      </section>

      <section className="space-y-3">
        <h2 className="text-lg font-semibold text-zinc-100">Step 2: Find the code</h2>
        <ol className="list-decimal space-y-2 pl-6">
          <li>
            Press <strong>F12</strong> on your keyboard. (On some laptops, hold Fn and press F12.) A panel opens at the side or
            bottom of the window.
          </li>
          <li>
            At the top of that panel, click <strong>Network</strong>. Then press <strong>F5</strong> to reload Discord.
          </li>
          <li>
            In the box above the list, type <strong>api</strong>. Click the first line in the list.
          </li>
          <li>
            On the right, find the line that says <strong>authorization</strong>. Drag the mouse across the long text next to
            it to select it, then press <strong>Ctrl+C</strong> to copy it.
          </li>
        </ol>
        <p className="text-sm text-zinc-500">
          On a Mac, use Command+C instead of Ctrl+C. The steps are the same in Chrome, Edge and Firefox, though the panel may look a
          little different.
        </p>
      </section>

      <section className="space-y-3">
        <h2 className="text-lg font-semibold text-zinc-100">Step 3: Paste the code here</h2>
        <form onSubmit={submit} className="flex gap-2">
          <input
            type="password"
            value={code}
            onChange={(event) => setCode(event.target.value)}
            autoComplete="off"
            spellCheck={false}
            aria-label="Code from Discord"
            placeholder="Paste the code here"
            className="min-w-0 flex-1 rounded border border-zinc-700 bg-zinc-800 px-3 py-2 text-zinc-100 outline-none focus:border-indigo-500"
          />
          <button
            type="submit"
            disabled={busy || code.trim() === ""}
            className="rounded bg-indigo-600 px-4 py-2 font-medium text-white hover:bg-indigo-500 disabled:opacity-50"
          >
            Connect
          </button>
        </form>
        {error && (
          <p role="alert" className="text-red-300">
            {error}
          </p>
        )}
      </section>

      <div className="rounded border border-amber-700 bg-amber-950 p-4 text-amber-200">
        <p className="font-semibold">Please read before you continue</p>
        <ul className="mt-2 list-disc space-y-1 pl-5 text-sm">
          <li>The code works like your password. Never share it with anyone.</li>
          <li>Only copy it from Discord's own page. Never paste anything into that panel because someone told you to.</li>
          <li>Discord's terms don't allow programs like this one, so your account could be restricted. You use this at your own risk.</li>
        </ul>
      </div>
    </div>
  );
}

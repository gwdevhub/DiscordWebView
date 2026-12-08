// The page's side of the host bridge. The host answers each call with window.hostReceive({id, result|error}) and pushes events
// with window.hostReceive({event, data}).

interface HostMessage {
  id?: number;
  result?: unknown;
  error?: string;
  event?: string;
  data?: unknown;
}

declare global {
  interface Window {
    hostReceive: (message: HostMessage) => void;
  }
}

type Pending = { resolve: (value: unknown) => void; reject: (error: Error) => void };
type Listener = (data: unknown) => void;

const pending = new Map<number, Pending>();
const listeners = new Map<string, Set<Listener>>();
let nextId = 1;

interface HostChannel {
  postMessage(text: string): void;
}

// WebView2 (Windows) and WebKitGTK (Linux) expose the host under different names.
function channel(): HostChannel | undefined {
  const w = window as unknown as {
    chrome?: { webview?: HostChannel };
    webkit?: { messageHandlers?: { host?: HostChannel } };
  };
  return w.chrome?.webview ?? w.webkit?.messageHandlers?.host;
}

window.hostReceive = (message: HostMessage) => {
  if (message.event !== undefined) {
    listeners.get(message.event)?.forEach((listener) => listener(message.data));
    return;
  }
  if (message.id === undefined) return;
  const waiting = pending.get(message.id);
  if (!waiting) return;
  pending.delete(message.id);
  if (message.error !== undefined) waiting.reject(new Error(message.error));
  else waiting.resolve(message.result);
};

// Calls a host method and resolves with its result, or rejects with the host's error message.
export function call<T = unknown>(method: string, ...args: unknown[]): Promise<T> {
  const host = channel();
  if (!host) return Promise.reject(new Error("The host bridge is not available."));
  const id = nextId++;
  return new Promise<T>((resolve, reject) => {
    pending.set(id, { resolve: resolve as (value: unknown) => void, reject });
    host.postMessage(JSON.stringify({ id, method, args }));
  });
}

// Runs a listener for each host event of that name. Returns a function that removes it.
export function on(event: string, listener: Listener): () => void {
  let set = listeners.get(event);
  if (!set) {
    set = new Set();
    listeners.set(event, set);
  }
  set.add(listener);
  return () => set.delete(listener);
}

// Tells the host the page has drawn its first screen, so the loading window can close.
export function ready(): void {
  void call("ready").catch(() => undefined);
}

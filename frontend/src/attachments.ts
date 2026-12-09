// Files sent with a message. Discord takes up to this many files, and this many bytes in all, with one message. The host checks the same.
export const MAX_FILES = 10;
export const MAX_FILE_BYTES = 10 * 1024 * 1024;

// The reason a set of files can't be attached to the ones already there, or null when they can.
export function attachLimitError(existing: File[], added: File[]): string | null {
  const count = existing.length + added.length;
  const bytes = [...existing, ...added].reduce((total, file) => total + file.size, 0);
  if (count > MAX_FILES || bytes > MAX_FILE_BYTES) {
    return `Discord takes up to ${MAX_FILES} files of ${MAX_FILE_BYTES / (1024 * 1024)} MB in all with a message.`;
  }
  return null;
}

// The bytes as base64, for the host. Built in pieces, so a large file doesn't overflow the argument list.
export function toBase64(buffer: ArrayBuffer): string {
  const bytes = new Uint8Array(buffer);
  let binary = "";
  for (let i = 0; i < bytes.length; i += 0x8000) binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(binary);
}

// A size the way the page shows it: bytes, kilobytes or megabytes.
export function formatSize(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${Math.round(bytes / 1024)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

// The file types that are offered a preview, by extension: plain text and the usual source and config files.
const TEXT_EXTENSIONS = new Set([
  "txt", "md", "log", "csv", "tsv", "json", "xml", "yml", "yaml", "toml", "ini", "cfg", "conf", "py", "js", "jsx", "ts", "tsx", "c", "h",
  "cc", "cpp", "hpp", "cs", "java", "kt", "rs", "go", "rb", "php", "lua", "sh", "ps1", "bat", "sql", "html", "css", "swift", "gradle", "lock",
]);

// True when a file's name says it is text, so a preview is offered.
export function canPreview(filename: string): boolean {
  const dot = filename.lastIndexOf(".");
  return dot > 0 && TEXT_EXTENSIONS.has(filename.slice(dot + 1).toLowerCase());
}

import { useState } from "react";

// Colours for the letter circles. Each name always gets the same one.
const COLOURS = ["#5865f2", "#57f287", "#fee75c", "#eb459e", "#ed4245", "#3ba55d", "#faa61a"];

export function avatarColour(name: string): string {
  let hash = 0;
  for (const char of name) hash = (hash * 31 + char.codePointAt(0)!) >>> 0;
  return COLOURS[hash % COLOURS.length];
}

// Only pictures from Discord's image host are loaded. Anything else is ignored, so a message can't point the page at another host.
export function isDiscordImage(url: string | undefined | null): boolean {
  return typeof url === "string" && url.startsWith("https://cdn.discordapp.com/");
}

interface Props {
  // The picture's address, or empty for none.
  url: string;
  // The name the colour and the letter come from.
  name: string;
  // The letter to show when there is no picture. Defaults to the name's first letter.
  label?: string;
  // Sizing and shape. The picture fills this box, and it is drawn with object-cover so it isn't stretched.
  className: string;
  // A Tailwind background class. When given it replaces the colour the name gives, so a control can keep its own colours.
  background?: string;
}

// A picture with a letter circle underneath it. The letter is always in the page, so when a picture can't load it stays visible.
// Pictures load lazily and decode off the main thread, and they are requested small (see DiscordApi.cpp), which keeps memory down.
export function Avatar({ url, name, label, className, background }: Props) {
  const [failed, setFailed] = useState(false);
  // Once the picture has loaded it covers the whole circle, so neither the letter nor the background is drawn behind it.
  const [loaded, setLoaded] = useState(false);
  const letter = label ?? (name.slice(0, 1).toUpperCase() || "?");
  return (
    <span
      aria-hidden
      className={`relative flex shrink-0 items-center justify-center overflow-hidden text-white ${className} ${loaded ? "" : (background ?? "")}`}
      style={loaded || background ? undefined : { backgroundColor: avatarColour(name) }}
    >
      {!loaded && letter}
      {isDiscordImage(url) && (
        <img
          src={url}
          alt=""
          loading="lazy"
          decoding="async"
          referrerPolicy="no-referrer"
          onLoad={() => setLoaded(true)}
          onError={() => setFailed(true)}
          style={{ display: failed ? "none" : undefined }}
          className="absolute inset-0 h-full w-full rounded-[inherit] object-cover"
        />
      )}
    </span>
  );
}

import { useCallback, useLayoutEffect, useRef, useState, type RefObject } from "react";

// Pixels kept rendered above and below the viewport, so a fast scroll doesn't reach rows that aren't drawn yet.
const OVERSCAN = 800;

export interface Windowed {
  // The rows to draw: keys[start] up to, not including, keys[end].
  start: number;
  end: number;
  // Heights of the rows above and below the drawn ones, drawn as spacers so the scroll bar keeps its full length.
  before: number;
  after: number;
  // Ref callback for a drawn row: it measures the row so its height is known when it is scrolled to.
  refFor: (key: string) => (el: HTMLElement | null) => void;
  // Where a row starts, from the top of the rows, whether or not it is drawn. Undefined for a key that isn't in the list.
  offsetOf: (key: string) => number | undefined;
  // Call on every scroll of the scroller.
  onScroll: () => void;
}

// Windowed rendering for a long list whose rows can differ in height. Rows that haven't been drawn yet count as `estimate` pixels
// tall until they are measured. Rows are found by key, so a list can grow at either end, and the heights stay with their rows.
export function useWindowed(keys: string[], estimate: number, scroller: RefObject<HTMLElement | null>): Windowed {
  const heights = useRef(new Map<string, number>());
  const elements = useRef(new Map<string, HTMLElement>());
  const keyOf = useRef(new WeakMap<Element, string>());
  const refs = useRef(new Map<string, (el: HTMLElement | null) => void>());
  const rows = useRef<ResizeObserver | null>(null);
  const [, setVersion] = useState(0);
  const [view, setView] = useState({ top: 0, height: 0 });
  // The scroll position is read at most once per frame, however many scroll events arrive in it.
  const frame = useRef<number | null>(null);

  // Measurements and row callbacks are kept only for rows still in the list. Without this they would build up for every message
  // the user has scrolled past, over a whole session.
  useLayoutEffect(() => {
    const current = new Set(keys);
    for (const key of heights.current.keys()) if (!current.has(key)) heights.current.delete(key);
    for (const key of refs.current.keys()) if (!current.has(key)) refs.current.delete(key);
  }, [keys]);

  // The scroller's position and size, and the row measurements, are tracked for as long as the list is shown.
  useLayoutEffect(() => {
    const el = scroller.current;
    if (!el) return;
    const size = new ResizeObserver(() => setView((v) => (v.height === el.clientHeight ? v : { top: el.scrollTop, height: el.clientHeight })));
    size.observe(el);
    rows.current = new ResizeObserver((entries) => {
      let changed = false;
      for (const entry of entries) {
        const key = keyOf.current.get(entry.target);
        if (key === undefined) continue;
        const height = (entry.target as HTMLElement).offsetHeight;
        if (Math.abs((heights.current.get(key) ?? -1) - height) > 0.5) {
          heights.current.set(key, height);
          changed = true;
        }
      }
      if (changed) setVersion((v) => v + 1);
    });
    setView({ top: el.scrollTop, height: el.clientHeight });
    return () => {
      size.disconnect();
      rows.current?.disconnect();
      rows.current = null;
      if (frame.current !== null) cancelAnimationFrame(frame.current);
      frame.current = null;
    };
  }, [scroller]);

  // Stable for the life of the list, so a memoized row isn't redrawn because its ref callback changed.
  const refFor = useCallback((key: string) => {
    let callback = refs.current.get(key);
    if (!callback) {
      callback = (el: HTMLElement | null) => {
        const previous = elements.current.get(key);
        if (previous && previous !== el) rows.current?.unobserve(previous);
        if (el) {
          elements.current.set(key, el);
          keyOf.current.set(el, key);
          rows.current?.observe(el);
        } else {
          elements.current.delete(key);
        }
      };
      refs.current.set(key, callback);
    }
    return callback;
  }, []);

  // Offsets of every row, from the top of the list. Row i starts at offsets[i].
  const offsets = new Array<number>(keys.length + 1);
  offsets[0] = 0;
  for (let i = 0; i < keys.length; i++) {
    offsets[i + 1] = offsets[i] + (heights.current.get(keys[i]) ?? estimate);
  }
  const total = offsets[keys.length];
  const from = view.top - OVERSCAN;
  const to = view.top + view.height + OVERSCAN;
  // The first row that ends below the top of the window, and the first row that starts past its bottom.
  const start = firstRow(keys.length, (row) => offsets[row + 1] > from);
  const end = firstRow(keys.length, (row) => offsets[row] >= to);

  return {
    start,
    end: Math.max(start, end),
    before: offsets[start],
    after: total - offsets[Math.max(start, end)],
    refFor,
    offsetOf: (key: string) => {
      const index = keys.indexOf(key);
      return index < 0 ? undefined : offsets[index];
    },
    onScroll: () => {
      if (frame.current !== null) return;
      frame.current = requestAnimationFrame(() => {
        frame.current = null;
        const el = scroller.current;
        if (!el) return;
        setView((v) => (v.top === el.scrollTop && v.height === el.clientHeight ? v : { top: el.scrollTop, height: el.clientHeight }));
      });
    },
  };
}

// The smallest row index for which `holds` is true. Rows are in order, so it holds from some row onwards: a binary search.
function firstRow(count: number, holds: (row: number) => boolean): number {
  let low = 0;
  let high = count;
  while (low < high) {
    const middle = (low + high) >> 1;
    if (holds(middle)) high = middle;
    else low = middle + 1;
  }
  return low;
}

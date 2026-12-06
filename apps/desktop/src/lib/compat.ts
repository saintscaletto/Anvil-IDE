// Runtime compatibility for the oldest supported WebKitGTK engine.
//
// The floor is Astra Linux 2.12 (Orel), which ships WebKitGTK 2.18 — a 2017
// JavaScriptCore. Ubuntu 20.04 (2.38) and 22.04 (2.36) are newer but also
// predate several ES2019–ES2022 library additions. A missing built-in is a
// TypeError at the call site, silent until the affected screen opens, so the
// small set Anvil needs is installed once, before any other module runs.
//
// Parse-time syntax cannot be polyfilled. The bundle is built for ES2017
// (see vite.config.ts) and apps/desktop/scripts/check-compat.mjs fails the
// build if a newer construct survives minification.

// globalThis itself is ES2020, so it cannot be used before it is defined.
const globalScope: Record<string, unknown> =
  typeof globalThis !== "undefined"
    ? (globalThis as unknown as Record<string, unknown>)
    : (typeof self !== "undefined"
        ? (self as unknown as Record<string, unknown>)
        : (Function("return this")() as Record<string, unknown>));

if (typeof globalScope.globalThis === "undefined") {
  Object.defineProperty(globalScope, "globalThis", {
    value: globalScope,
    writable: true,
    configurable: true,
  });
}

type ArrayAt = (this: ArrayLike<unknown>, index: number) => unknown;

const arrayAt: ArrayAt = function at(this: ArrayLike<unknown>, index: number): unknown {
  const length = this.length >>> 0;
  if (length === 0) return undefined;
  let normalized = Math.trunc(index) || 0;
  if (normalized < 0) normalized += length;
  if (normalized < 0 || normalized >= length) return undefined;
  return this[normalized];
};

const arrayPrototype = Array.prototype as unknown as {
  at?: ArrayAt;
  flat?: unknown;
  flatMap?: unknown;
  fill?: unknown;
  find?: unknown;
  findIndex?: unknown;
  includes?: unknown;
};

if (typeof arrayPrototype.at !== "function") {
  Object.defineProperty(Array.prototype, "at", {
    value: arrayAt,
    writable: true,
    configurable: true,
  });
}

if (typeof arrayPrototype.flat !== "function") {
  // ES2019. Depth defaults to 1 and is clamped by the engine's spec rules;
  // Anvil only ever calls flat() and flat(Infinity) through dependencies.
  Object.defineProperty(Array.prototype, "flat", {
    value: function flat(this: unknown[], depth?: number): unknown[] {
      const limit = depth === undefined ? 1 : Math.trunc(depth);
      if (!(limit > 0)) return this.slice();
      const result: unknown[] = [];
      for (const item of this) {
        if (Array.isArray(item)) {
          result.push(...(item as unknown[]).flat(limit - 1));
        } else {
          result.push(item);
        }
      }
      return result;
    },
    writable: true,
    configurable: true,
  });
}

if (typeof arrayPrototype.flatMap !== "function") {
  // ES2019.
  Object.defineProperty(Array.prototype, "flatMap", {
    value: function flatMap<T, U>(
      this: T[],
      callback: (value: T, index: number, array: T[]) => U | U[],
      thisArg?: unknown,
    ): U[] {
      const mapped: unknown[] = [];
      for (let index = 0; index < this.length; index += 1) {
        mapped.push(callback.call(thisArg, this[index], index, this));
      }
      return (mapped as unknown[]).flat(1) as U[];
    },
    writable: true,
    configurable: true,
  });
}

type StringAt = (this: string, index: number) => string | undefined;

const stringPrototype = String.prototype as unknown as { at?: StringAt };
if (typeof stringPrototype.at !== "function") {
  const stringAt: StringAt = function at(this: string, index: number): string | undefined {
    // Array.from splits on code points, matching String.prototype.at semantics
    // for astral characters.
    return arrayAt.call(Array.from(this), index) as string | undefined;
  };
  Object.defineProperty(String.prototype, "at", {
    value: stringAt,
    writable: true,
    configurable: true,
  });
}

type HasOwn = (target: object, key: PropertyKey) => boolean;

const objectConstructor = Object as unknown as { hasOwn?: HasOwn; fromEntries?: unknown };
if (typeof objectConstructor.hasOwn !== "function") {
  const hasOwn: HasOwn = (target, key) =>
    Object.prototype.hasOwnProperty.call(target, key);
  Object.defineProperty(Object, "hasOwn", {
    value: hasOwn,
    writable: true,
    configurable: true,
  });
}

if (typeof objectConstructor.fromEntries !== "function") {
  // ES2019.
  Object.defineProperty(Object, "fromEntries", {
    value: function fromEntries(entries: Iterable<readonly [PropertyKey, unknown]>) {
      const result: Record<PropertyKey, unknown> = {};
      for (const [key, value] of entries) {
        result[key] = value;
      }
      return result;
    },
    writable: true,
    configurable: true,
  });
}

if (typeof globalScope.structuredClone !== "function") {
  // Only JSON-shaped state crosses this boundary in Anvil (settings and
  // workspace state), so a JSON round-trip is an honest implementation rather
  // than a silent behaviour change.
  globalScope.structuredClone = (<T,>(value: T): T =>
    JSON.parse(JSON.stringify(value)) as T) as unknown;
}

// ResizeObserver: absent in WebKitGTK 2.18 and used by Monaco to lay out the
// editor. The polyfill measures targets once per animation frame and reports
// content-box changes, which is what Monaco reacts to.
type ResizeObserverCallback = (
  entries: Array<{ target: Element; contentRect: { width: number; height: number } }>,
) => void;

if (typeof (globalScope as { ResizeObserver?: unknown }).ResizeObserver !== "function") {
  class MinimalResizeObserver {
    private readonly callback: ResizeObserverCallback;
    private readonly targets = new Map<Element, { width: number; height: number }>();
    private frame = 0;

    constructor(callback: ResizeObserverCallback) {
      this.callback = callback;
    }

    observe(target: Element): void {
      if (this.targets.has(target)) return;
      const rect = target.getBoundingClientRect();
      this.targets.set(target, { width: rect.width, height: rect.height });
      this.schedule();
    }

    unobserve(target: Element): void {
      this.targets.delete(target);
    }

    disconnect(): void {
      this.targets.clear();
      if (this.frame !== 0) {
        window.cancelAnimationFrame(this.frame);
        this.frame = 0;
      }
    }

    private schedule(): void {
      if (this.frame !== 0 || this.targets.size === 0) return;
      this.frame = window.requestAnimationFrame(() => {
        this.frame = 0;
        const entries: Array<{
          target: Element;
          contentRect: { width: number; height: number };
        }> = [];
        for (const [target, previous] of this.targets) {
          const rect = target.getBoundingClientRect();
          if (rect.width !== previous.width || rect.height !== previous.height) {
            this.targets.set(target, { width: rect.width, height: rect.height });
            entries.push({
              target,
              contentRect: { width: rect.width, height: rect.height },
            });
          }
        }
        if (entries.length > 0) this.callback(entries);
        this.schedule();
      });
    }
  }
  (globalScope as { ResizeObserver?: unknown }).ResizeObserver = MinimalResizeObserver;
}

// APIs that WebKitGTK 2.18 does not provide but that React, Monaco or the
// scheduler call unconditionally. Each is a small, faithful implementation;
// none changes behaviour on an engine that already has it.
const g = globalScope as {
  queueMicrotask?: (callback: () => void) => void;
  requestIdleCallback?: (callback: (deadline: { didTimeout: boolean; timeRemaining: () => number }) => void, options?: { timeout?: number }) => number;
  cancelIdleCallback?: (handle: number) => void;
  AbortController?: unknown;
  AbortSignal?: unknown;
};

if (typeof g.queueMicrotask !== "function") {
  g.queueMicrotask = (callback: () => void) => {
    Promise.resolve().then(callback);
  };
}

if (typeof g.requestIdleCallback !== "function") {
  // A 1 ms timer is the honest approximation: it yields to the event loop and
  // reports the whole frame as available time.
  g.requestIdleCallback = (callback, options) => {
    const start = Date.now();
    return window.setTimeout(() => {
      callback({
        didTimeout: options !== undefined && options.timeout !== undefined &&
          Date.now() - start >= options.timeout,
        timeRemaining: () => 16,
      });
    }, 1) as unknown as number;
  };
  g.cancelIdleCallback = (handle: number) => window.clearTimeout(handle);
}

type PromiseWithFinally = Promise<unknown> & { finally?: unknown };
const promisePrototype = Promise.prototype as PromiseWithFinally;
if (typeof promisePrototype.finally !== "function") {
  // ES2018. Must re-throw on rejection and pass through on resolution.
  Object.defineProperty(Promise.prototype, "finally", {
    value: function finally_(this: Promise<unknown>, onFinally?: () => void) {
      return this.then(
        (value) => Promise.resolve(onFinally?.()).then(() => value),
        (reason) =>
          Promise.resolve(onFinally?.()).then(() => {
            throw reason;
          }),
      );
    },
    writable: true,
    configurable: true,
  });
}

if (typeof g.AbortController !== "function") {
  // Minimal AbortController: Monaco and our fetch-free code use signal.aborted
  // and the "abort" event only.
  let nextId = 1;
  const Controllers = new Map<number, { aborted: boolean; listeners: Array<() => void> }>();
  class MinimalAbortSignal {
    readonly id: number;
    aborted = false;
    onabort: (() => void) | null = null;
    constructor(id: number) {
      this.id = id;
    }
    addEventListener(type: string, listener: () => void) {
      if (type !== "abort") return;
      const state = Controllers.get(this.id);
      if (state !== undefined) state.listeners.push(listener);
    }
    removeEventListener(type: string, listener: () => void) {
      if (type !== "abort") return;
      const state = Controllers.get(this.id);
      if (state === undefined) return;
      const index = state.listeners.indexOf(listener);
      if (index >= 0) state.listeners.splice(index, 1);
    }
    dispatchEvent() {
      return true;
    }
  }
  class MinimalAbortController {
    readonly signal: MinimalAbortSignal;
    constructor() {
      const id = nextId++;
      Controllers.set(id, { aborted: false, listeners: [] });
      this.signal = new MinimalAbortSignal(id);
    }
    abort() {
      const state = Controllers.get(this.signal.id);
      if (state === undefined || state.aborted) return;
      state.aborted = true;
      this.signal.aborted = true;
      for (const listener of state.listeners.slice()) listener();
      this.signal.onabort?.();
    }
  }
  g.AbortController = MinimalAbortController;
  g.AbortSignal = MinimalAbortSignal;
}

// MediaQueryListEvent-based listeners (addEventListener on a MediaQueryList)
// arrived with the 2020 media queries spec. WebKitGTK 2.18 only has the older
// addListener/removeListener pair, so a theme that follows the system scheme
// would throw on startup. The wrapper keeps the modern API on top of the old
// one; on newer engines matchMedia is returned untouched.
type MediaQueryListener = (event: { matches: boolean; media: string }) => void;

if (typeof window !== "undefined" && typeof window.matchMedia === "function") {
  const nativeMatchMedia = window.matchMedia.bind(window);
  window.matchMedia = function patchedMatchMedia(query: string) {
    const media = nativeMatchMedia(query);
    const list = media as unknown as {
      addEventListener?: unknown;
      removeEventListener?: unknown;
      addListener?: (listener: MediaQueryListener) => void;
      removeListener?: (listener: MediaQueryListener) => void;
      matches: boolean;
      media: string;
    };
    if (typeof list.addEventListener === "function" || typeof list.addListener !== "function") {
      return media;
    }
    const toLegacy = (listener: MediaQueryListener) => (event: { matches: boolean }) =>
      listener({ matches: event.matches, media: list.media });
    const bound = new WeakMap<MediaQueryListener, (event: { matches: boolean }) => void>();
    Object.defineProperty(list, "addEventListener", {
      value: (_type: string, listener: MediaQueryListener) => {
        const legacy = toLegacy(listener);
        bound.set(listener, legacy);
        list.addListener?.(legacy);
      },
      writable: true,
      configurable: true,
    });
    Object.defineProperty(list, "removeEventListener", {
      value: (_type: string, listener: MediaQueryListener) => {
        const legacy = bound.get(listener);
        if (legacy !== undefined) list.removeListener?.(legacy);
        bound.delete(listener);
      },
      writable: true,
      configurable: true,
    });
    return media;
  } as typeof window.matchMedia;
}

export {};

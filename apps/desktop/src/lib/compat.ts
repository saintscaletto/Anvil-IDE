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

export {};

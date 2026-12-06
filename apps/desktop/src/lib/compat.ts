// Runtime compatibility for the WebKitGTK 4.0 engine (Ubuntu 20.04).
//
// 20.04 ships WebKitGTK 2.38 and 22.04 ships a 2.36-era JavaScriptCore. Both
// predate a few ES2021/ES2022 library additions that React, Monaco or a
// dependency may call. A missing built-in is a TypeError at the call site —
// silent until the affected screen opens — so the small set Anvil needs is
// installed once, before any other module runs.
//
// Parse-time syntax is a different problem and cannot be polyfilled: see
// apps/desktop/scripts/check-compat.mjs, which fails the build when the bundle
// contains a construct the old engine rejects outright.

type ArrayAt = (this: ArrayLike<unknown>, index: number) => unknown;

const arrayAt: ArrayAt = function at(this: ArrayLike<unknown>, index: number): unknown {
  const length = this.length >>> 0;
  if (length === 0) return undefined;
  let normalized = Math.trunc(index) || 0;
  if (normalized < 0) normalized += length;
  if (normalized < 0 || normalized >= length) return undefined;
  return this[normalized];
};

const arrayPrototype = Array.prototype as unknown as { at?: ArrayAt };
if (typeof arrayPrototype.at !== "function") {
  Object.defineProperty(Array.prototype, "at", {
    value: arrayAt,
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

const objectConstructor = Object as unknown as { hasOwn?: HasOwn };
if (typeof objectConstructor.hasOwn !== "function") {
  const hasOwn: HasOwn = (target, key) =>
    Object.prototype.hasOwnProperty.call(target, key);
  Object.defineProperty(Object, "hasOwn", {
    value: hasOwn,
    writable: true,
    configurable: true,
  });
}

type StructuredClone = <T>(value: T) => T;

const globalScope = globalThis as unknown as { structuredClone?: StructuredClone };
if (typeof globalScope.structuredClone !== "function") {
  // Only JSON-shaped state crosses this boundary in Anvil (settings and
  // workspace state), so a JSON round-trip is an honest implementation rather
  // than a silent behaviour change.
  globalScope.structuredClone = <T,>(value: T): T =>
    JSON.parse(JSON.stringify(value)) as T;
}

export {};

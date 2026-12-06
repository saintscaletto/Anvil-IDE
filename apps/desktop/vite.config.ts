import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

const classicBuild = {
  name: "anvil-classic-build",
  apply: "build" as const,
  transformIndexHtml(html: string) {
    return html
      .replace('<script type="module" crossorigin ', '<script defer ')
      .replace(' crossorigin href=', " href=");
  },
};

export default defineConfig({
  plugins: [react(), classicBuild],
  base: "./",
  build: {
    // es2017, not es2020: Astra Linux (2.12/Orel) ships WebKitGTK 2.18, whose
    // JavaScriptCore predates optional chaining and nullish coalescing. A
    // single unsupported token makes the engine reject the whole bundle, so the
    // target is set by the oldest supported engine. esbuild downlevels ?. and
    // ?? here; library functions are handled in src/lib/compat.ts.
    target: "es2017",
    outDir: "dist",
    assetsDir: "assets",
    assetsInlineLimit: 0,
    sourcemap: false,
    cssCodeSplit: false,
    reportCompressedSize: false,
    rollupOptions: {
      output: {
        format: "iife",
        inlineDynamicImports: true,
        entryFileNames: "assets/[name].js",
        chunkFileNames: "assets/[name].js",
        assetFileNames: "assets/[name][extname]",
      },
    },
  },
  server: {
    port: 5173,
    strictPort: true,
  },
});

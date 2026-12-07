import { monaco } from "./models";
import type { GitBlameLine } from "../ipc/types";

// Blame annotations are rendered at the end of every contiguous block that
// shares one commit, which is how an annotate view reads in a gutter: the line
// itself stays untouched, and the commit that last changed it is visible
// without opening a tooltip.
//
// A decoration collection is reused per editor so switching files or clearing
// blame never leaves stale text behind.
let collection: monaco.editor.IEditorDecorationsCollection | null = null;

function labelFor(line: GitBlameLine): string {
  const author = line.author.length > 18 ? `${line.author.slice(0, 17)}…` : line.author;
  return `${line.shortHash} ${author}`;
}

export function applyBlame(
  editor: monaco.editor.IStandaloneCodeEditor,
  lines: GitBlameLine[],
): void {
  if (!collection) {
    collection = editor.createDecorationsCollection([]);
  }
  if (lines.length === 0) {
    collection.clear();
    return;
  }
  const decorations: monaco.editor.IModelDeltaDecoration[] = [];
  for (let index = 0; index < lines.length; index += 1) {
    const current = lines[index]!;
    const next = lines[index + 1];
    // One annotation per block: the last line of the contiguous run.
    if (next && next.hash === current.hash) continue;
    decorations.push({
      range: new monaco.Range(current.line, 1, current.line, 1),
      options: {
        isWholeLine: false,
        after: {
          content: `  ${labelFor(current)}  `,
          inlineClassName: "anvil-blame-annotation",
        },
      },
    });
  }
  collection.set(decorations);
}

export function clearBlame(editor: monaco.editor.IStandaloneCodeEditor | null): void {
  if (collection) {
    collection.clear();
  }
  if (editor) {
    // The collection is bound to the editor that created it; dropping the
    // reference when the editor goes away avoids writing to a disposed object.
    collection = null;
  }
}

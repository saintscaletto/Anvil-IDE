// Minimal AST walker: visits every node of an acorn tree.
//
// acorn-walk would be another dependency for one traversal; this covers the
// generic case of "look at every node that has a type" without needing to know
// the node shapes.
export function walk(node, visit) {
  if (node === null || typeof node !== "object") return;
  if (Array.isArray(node)) {
    for (const item of node) walk(item, visit);
    return;
  }
  if (typeof node.type === "string") visit(node);
  for (const key of Object.keys(node)) {
    if (key === "type" || key === "start" || key === "end") continue;
    const value = node[key];
    if (value !== null && typeof value === "object") walk(value, visit);
  }
}

import type { ReactNode } from "react";

/**
 * Release notes and the site's own guides, as React elements. No HTML string is ever produced, so
 * nothing in a text can become a script. Covers what those texts use: headings, lists, tables,
 * code, quotes, links, bold, italics and strikethrough.
 */
const safe = (url: string) => (/^(https?:\/\/|\/(?!\/)|#)/.test(url) ? url : undefined);

export function inline(text: string, base = ""): ReactNode[] {
  const out: ReactNode[] = [];
  const re = /(`+)([\s\S]*?[^`])\1(?!`)|!\[([^\]]*)\]\([^)\s]*\)|\[((?:[^[\]]|\[[^\]]*\])+)\]\(([^)\s]+)\)|\*\*([\s\S]+?)\*\*|~~([\s\S]+?)~~|(?<![\w*])\*([^*\s](?:[^*]*[^*\s])?)\*(?!\w)|(?<!\w)_([^_\s](?:[^_]*[^_\s])?)_(?!\w)|<(https?:\/\/[^>\s]+)>|<\/?[a-z][^>]*>|\\([\\`*_{}[\]()#+\-.!|~])/gi;
  let at = 0;
  for (const m of text.matchAll(re)) {
    if (m.index > at) out.push(text.slice(at, m.index));
    at = m.index + m[0].length;
    const k = out.length;
    if (m[2] !== undefined) out.push(<code key={k}>{m[2].trim()}</code>);
    else if (m[3] !== undefined) out.push(m[3]);
    else if (m[4] !== undefined) {
      const url = safe(m[5]!) ?? (base && !/^[a-z]+:|^\/\//i.test(m[5]!) ? base + m[5] : undefined);
      out.push(url ? <a key={k} href={url} rel={url.startsWith("http") ? "noopener" : undefined}>{inline(m[4])}</a> : m[4]);
    } else if (m[6] !== undefined) out.push(<strong key={k}>{inline(m[6], base)}</strong>);
    else if (m[7] !== undefined) out.push(<s key={k}>{inline(m[7], base)}</s>);
    else if (m[8] !== undefined || m[9] !== undefined) out.push(<em key={k}>{inline((m[8] ?? m[9])!, base)}</em>);
    else if (m[10] !== undefined) out.push(<a key={k} href={m[10]} rel="noopener">{m[10]}</a>);
    else if (m[11] !== undefined) out.push(m[11]);
  }
  if (at < text.length) out.push(text.slice(at));
  return out;
}

export const slugify = (s: string) =>
  s.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^\p{L}\p{N}]+/gu, "-").replace(/^-|-$/g, "");

const ITEM = /^(\s*)([-*+]|\d+[.)])\s+(.*)$/;
const cells = (row: string) => row.trim().replace(/^\||\|$/g, "").split(/(?<!\\)\|/).map((c) => c.trim());

/** `top` is the level that a single # becomes, so notes fit under the title of their page. */
export function Markdown({ text, top = 2, base = "", ids = false }: { text: string; top?: number; base?: string; ids?: boolean }) {
  return <div className="prose">{blocks(text.replace(/\r/g, "").replace(/<!--[\s\S]*?-->/g, "").split("\n"), top, base, ids)}</div>;
}

function blocks(lines: string[], top: number, base: string, ids: boolean): ReactNode[] {
  const out: ReactNode[] = [];
  const starts = (l: string) => /^\s*$|^#{1,6} |^```|^>|^(-{3,}|\*{3,})\s*$/.test(l) || ITEM.test(l);
  for (let i = 0; i < lines.length; ) {
    const line = lines[i]!;
    const key = i;
    if (!line.trim()) { i++; continue; }
    const h = /^(#{1,6}) (.*?)#*$/.exec(line);
    if (h) {
      const H = `h${Math.min(6, h[1]!.length + top - 1)}` as "h2";
      out.push(<H key={key} id={ids ? slugify(h[2]!) : undefined}>{inline(h[2]!.trim(), base)}</H>);
      i++;
    } else if (/^\s*```/.test(line)) {
      const code: string[] = [];
      for (i++; i < lines.length && !/^\s*```/.test(lines[i]!); i++) code.push(lines[i]!);
      i++;
      out.push(<pre key={key} tabIndex={0}><code>{code.join("\n")}</code></pre>);
    } else if (/^(-{3,}|\*{3,})\s*$/.test(line)) {
      out.push(<hr key={key} />);
      i++;
    } else if (line.startsWith(">")) {
      const inner: string[] = [];
      for (; i < lines.length && lines[i]!.startsWith(">"); i++) inner.push(lines[i]!.replace(/^> ?/, "").replace(/^\[!(\w+)\]$/, "**$1**"));
      out.push(<blockquote key={key}>{blocks(inner, top, base, false)}</blockquote>);
    } else if (line.trim().startsWith("|") && /^\s*\|?[\s:|-]+\|[\s:|-]*$/.test(lines[i + 1] ?? "")) {
      const head = cells(line);
      const rows: string[][] = [];
      for (i += 2; i < lines.length && lines[i]!.trim().startsWith("|"); i++) rows.push(cells(lines[i]!));
      out.push(
        <div key={key} className="table-scroll" tabIndex={0}><table>
          <thead><tr>{head.map((c, n) => <th key={n} scope="col">{inline(c, base)}</th>)}</tr></thead>
          <tbody>{rows.map((r, y) => <tr key={y}>{r.map((c, n) => <td key={n}>{inline(c, base)}</td>)}</tr>)}</tbody>
        </table></div>,
      );
    } else if (ITEM.test(line)) {
      const first = ITEM.exec(line)!;
      const depth = first[1]!.length;
      const ordered = /\d/.test(first[2]!);
      const items: string[][] = [];
      while (i < lines.length) {
        const m = ITEM.exec(lines[i]!);
        if (m && m[1]!.length <= depth) {
          if (m[1]!.length < depth || /\d/.test(m[2]!) !== ordered) break;
          items.push([m[3]!]);
          i++;
        } else if (/^\s*$/.test(lines[i]!)) {
          // A blank line ends the list unless what follows still belongs to it.
          const next = lines[i + 1] ?? "";
          const n = ITEM.exec(next);
          if (!(n && n[1]!.length >= depth) && !/^\s{2,}\S/.test(next)) break;
          items.at(-1)!.push("");
          i++;
        } else if (m || /^\s+\S/.test(lines[i]!) || !starts(lines[i]!)) {
          items.at(-1)!.push(lines[i]!.replace(new RegExp(`^\\s{0,${depth + (ordered ? 3 : 2)}}`), ""));
          i++;
        } else break;
      }
      const L = ordered ? "ol" : "ul";
      out.push(<L key={key}>{items.map((it, n) => <li key={n}>{tight(blocks(it, top, base, false))}</li>)}</L>);
    } else {
      const p = [line.trim()];
      for (i++; i < lines.length && !starts(lines[i]!) && !lines[i]!.trim().startsWith("|"); i++) p.push(lines[i]!.trim());
      const nodes = inline(p.join(" "), base);
      if (nodes.some((n) => typeof n !== "string" || n.trim())) out.push(<p key={key}>{nodes}</p>);
    }
  }
  return out;
}

/** An item with a single paragraph does not need the paragraph. */
function tight(nodes: ReactNode[]): ReactNode {
  const first = nodes[0] as { type?: string; props?: { children: ReactNode } } | undefined;
  if (first?.type !== "p") return nodes;
  return [<span key="text">{first.props!.children}</span>, ...nodes.slice(1)];
}

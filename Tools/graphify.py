#!/usr/bin/env python3
"""graphify - build a knowledge graph of this repository.

Extracts files, directories, C/C++ types and member functions, Kotlin/Java
types and methods, and the edges between them (includes, imports, inheritance,
identifier use, JNI), then writes a self-contained viewer.

    python3 Tools/graphify.py build          # writes graphify-out/
    python3 Tools/graphify.py serve          # serves graphify-out/ on :8000

Output is derived data and is git-ignored (see .gitignore: **/graphify-out/).
"""

import argparse
import json
import os
import re
import subprocess
import sys
from collections import Counter, defaultdict

CPP_EXT = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl"}
JVM_EXT = {".kt", ".kts", ".java"}
SCRIPT_EXT = {".py", ".sh"}
SHADER_EXT = {".glsl", ".vert", ".frag", ".comp", ".geom"}

LANG_OF = {}
for _e in CPP_EXT:
    LANG_OF[_e] = "c++"
for _e in JVM_EXT:
    LANG_OF[_e] = "kotlin" if _e.startswith(".kt") else "java"
for _e in SCRIPT_EXT:
    LANG_OF[_e] = "script"
for _e in SHADER_EXT:
    LANG_OF[_e] = "shader"

SKIP_DIR_PARTS = {".git", "build", "Build", "node_modules", "__pycache__", "graphify-out"}


# --------------------------------------------------------------------------- io

def repo_files(root):
    try:
        out = subprocess.run(["git", "ls-files", "-z"], cwd=root, check=True,
                             capture_output=True).stdout
        names = [n for n in out.decode("utf-8", "replace").split("\0") if n]
    except (subprocess.CalledProcessError, FileNotFoundError):
        names = []
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIR_PARTS]
            for f in filenames:
                names.append(os.path.relpath(os.path.join(dirpath, f), root))
    files = []
    for n in names:
        if os.path.splitext(n)[1] not in LANG_OF:
            continue
        if SKIP_DIR_PARTS & set(n.split("/")):
            continue
        files.append(n)
    return sorted(files)


def read_text(path):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            return fh.read()
    except OSError:
        return ""


def strip_comments(text):
    """Blank out comments and string/char literals, preserving newlines."""
    out = []
    i, n = 0, len(text)
    state = None  # None | 'line' | 'block' | 'str' | 'chr'
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state is None:
            if c == "/" and nxt == "/":
                state = "line"
                out.append("  ")
                i += 2
                continue
            if c == "/" and nxt == "*":
                state = "block"
                out.append("  ")
                i += 2
                continue
            if c == '"':
                state = "str"
                out.append(" ")
                i += 1
                continue
            if c == "'":
                state = "chr"
                out.append(" ")
                i += 1
                continue
            out.append(c)
            i += 1
            continue
        if state == "line":
            if c == "\n":
                state = None
                out.append("\n")
            else:
                out.append(" ")
            i += 1
            continue
        if state == "block":
            if c == "*" and nxt == "/":
                state = None
                out.append("  ")
                i += 2
                continue
            out.append("\n" if c == "\n" else " ")
            i += 1
            continue
        # string / char literal
        if c == "\\":
            out.append("  ")
            i += 2
            continue
        if (state == "str" and c == '"') or (state == "chr" and c == "'"):
            state = None
        out.append("\n" if c == "\n" else " ")
        i += 1
    return "".join(out)


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


# ------------------------------------------------------------------- extraction

CPP_TYPE_RE = re.compile(
    r"^[ \t]*(?:template[ \t]*<[^>]*>[ \t]*\n?[ \t]*)?"
    r"(class|struct|union|enum[ \t]+class|enum)\s+"
    r"([A-Za-z_]\w*)\s*"
    r"([^{;]{0,300}?)\{",
    re.MULTILINE)

CPP_FUNC_RE = re.compile(
    r"^[ \t]*(?:template[ \t]*<[^>]*>[ \t]*\n?[ \t]*)?"
    r"[A-Za-z_][\w:<>,*&\[\] \t]*?"
    r"\b([A-Za-z_]\w*)::(~?[A-Za-z_]\w*)\s*\(",
    re.MULTILINE)

JVM_TYPE_RE = re.compile(
    r"^[ \t]*(?:(?:public|private|protected|internal|abstract|final|open|sealed|"
    r"static|data|value|inner|annotation|enum)\s+)*"
    r"(class|interface|object|enum\s+class|record)\s+([A-Za-z_]\w*)",
    re.MULTILINE)

KT_FUN_RE = re.compile(r"\bfun\s+(?:<[^>]*>\s*)?(?:[\w.<>?]+\.)?([A-Za-z_]\w*)\s*\(")
JAVA_METHOD_RE = re.compile(
    r"^[ \t]*(?:@\w+[^\n]*\n[ \t]*)*"
    r"(?:(?:public|private|protected|static|final|abstract|synchronized|native|"
    r"default|strictfp)\s+)+"
    r"[\w<>\[\],.? ]+?\s+([A-Za-z_]\w*)\s*\(",
    re.MULTILINE)
JAVA_NATIVE_RE = re.compile(
    r"^[ \t]*(?:(?:public|private|protected|static|final|synchronized)\s+)+"
    r"native\s+[\w<>\[\],.? ]+?\s+([A-Za-z_]\w*)\s*\(", re.MULTILINE)

INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*[<"]([^">]+)[">]', re.MULTILINE)
JVM_IMPORT_RE = re.compile(r"^[ \t]*import\s+(?:static\s+)?([\w.]+)(?:\.\*)?\s*;?",
                           re.MULTILINE)
PKG_RE = re.compile(r"^[ \t]*package\s+([\w.]+)", re.MULTILINE)
JNI_EXPORT_RE = re.compile(r"JNICALL\s+(Java_[A-Za-z0-9_]+)")
LOAD_LIB_RE = re.compile(r'loadLibrary\s*\(\s*"([^"]+)"')

IDENT_RE = re.compile(r"[A-Za-z_]\w*")

KEYWORD_NAMES = {
    "class", "struct", "union", "enum", "interface", "object", "return", "if", "for",
    "while", "switch", "case", "sizeof", "new", "delete", "void", "int", "float",
    "bool", "char", "double", "long", "short", "unsigned", "signed", "const",
}


def brace_ranges(text, start):
    """Return (open_pos, close_pos) of the brace block that opens at/after start."""
    i = text.find("{", start)
    if i < 0:
        return None
    depth = 0
    for j in range(i, len(text)):
        c = text[j]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return (i, j)
    return (i, len(text) - 1)


def parse_cpp(rel, raw, code, nodes, name_index):
    """Collect types and the member functions they define."""
    types = []
    for m in CPP_TYPE_RE.finditer(code):
        keyword = " ".join(m.group(1).split())
        name = m.group(2)
        if name in KEYWORD_NAMES:
            continue
        bases = []
        tail = m.group(3).strip()
        if tail.startswith(":"):
            for part in tail[1:].split(","):
                part = re.sub(r"\b(public|protected|private|virtual)\b", " ", part)
                ids = [t for t in IDENT_RE.findall(part) if t not in KEYWORD_NAMES]
                if ids:
                    bases.append(ids[-1])
        kind = {"enum class": "enum", "enum": "enum", "union": "union"}.get(keyword, "class")
        types.append({
            "id": "t:%s#%d" % (rel, m.start()),
            "kind": kind,
            "name": name,
            "file": rel,
            "line": line_of(code, m.start()),
            "bases": bases,
        })
        name_index[name].append(types[-1]["id"])

    own = {t["name"]: t["id"] for t in types if t["kind"] != "method"}
    for m in CPP_FUNC_RE.finditer(code):
        cls, fn = m.group(1), m.group(2)
        types.append({
            "id": "t:%s#%d" % (rel, m.start()),
            "kind": "method",
            "name": fn.lstrip("~"),
            "file": rel,
            "line": line_of(code, m.start()),
            "bases": [],
            "parent_type": own.get(cls),
            "owner": cls,
        })
    return types


def parse_jvm(rel, raw, code, lang, nodes, name_index):
    types = []
    ranges = []
    for m in JVM_TYPE_RE.finditer(code):
        keyword = " ".join(m.group(1).split())
        name = m.group(2)
        if name in KEYWORD_NAMES:
            continue
        rng = brace_ranges(code, m.end())
        kind = {"interface": "interface", "object": "object", "enum class": "enum",
                "record": "record"}.get(keyword, "class")
        types.append({
            "id": "t:%s#%d" % (rel, m.start()),
            "kind": kind,
            "name": name,
            "file": rel,
            "line": line_of(code, m.start()),
            "bases": [],
            "range": rng,
        })
        name_index[name].append(types[-1]["id"])
        if rng:
            ranges.append(rng)
    for t in types:
        rng = t.pop("range", None)
        if not rng:
            continue
        body = code[rng[0]:rng[1]]
        offset = rng[0]
        pattern = KT_FUN_RE if lang == "kotlin" else JAVA_METHOD_RE
        seen = set()
        for m in pattern.finditer(body):
            pos = offset + m.start()
            if pos in seen:
                continue
            seen.add(pos)
            name = m.group(1)
            if name in KEYWORD_NAMES or name == t["name"]:
                continue
            types.append({
                "id": "t:%s#%d" % (rel, pos),
                "kind": "method",
                "name": name,
                "file": rel,
                "line": line_of(code, pos),
                "bases": [],
                "parent_type": t["id"],
            })
    return types


def build_include_index(files):
    """Map every path suffix to the files that end with it."""
    index = defaultdict(list)
    for rel in files:
        parts = rel.split("/")
        for i in range(len(parts)):
            index["/".join(parts[i:])].append(rel)
    return index


def resolve_include(inc, includer, index, ci_index):
    """Resolve an include string to a repo file; Windows-style case fallback."""
    inc = inc.replace("\\", "/").lstrip("./")
    cands = index.get(inc)
    if not cands:
        base = inc.split("/")[-1]
        cands = index.get(base) or ci_index.get(base.lower())
    if not cands:
        return None
    same_tree = [c for c in cands if c.split("/")[0] == includer.split("/")[0]]
    pool = same_tree or cands
    return min(pool, key=lambda p: (len(p), p))


def pick_def(name, rel, name_index, by_id):
    """Pick the definition of `name` that lives closest to `rel`.

    Generals/ and GeneralsMD/ hold parallel copies of the engine, so an
    unqualified name usually means the copy in the caller's own tree.
    """
    cands = name_index.get(name) or []
    if not cands:
        return None
    tree = rel.split("/")[0]

    def score(cid):
        other = by_id[cid]["path"]
        prefix = 0
        for a, b in zip(rel.split("/"), other.split("/")):
            if a != b:
                break
            prefix += 1
        return (other.split("/")[0] != tree, -prefix, len(other), other)

    return min(cands, key=score)



# ------------------------------------------------------------------------ build

def build(root, out_dir):
    files = repo_files(root)
    print("graphify: %d source files" % len(files), file=sys.stderr)

    nodes = {}
    raw_edges = []
    name_index = defaultdict(list)
    include_index = build_include_index(files)
    ci_include_index = defaultdict(list)
    for rel in files:
        ci_include_index[rel.split("/")[-1].lower()].append(rel)

    dirs = set()
    texts = {}
    file_names = {}
    stats = Counter()

    for rel in files:
        ext = os.path.splitext(rel)[1]
        lang = LANG_OF[ext]
        path = os.path.join(root, rel)
        raw = read_text(path)
        code = strip_comments(raw)
        texts[rel] = (raw, code)
        parts = rel.split("/")
        for i in range(1, len(parts)):
            dirs.add("/".join(parts[:i]))

        nodes["f:" + rel] = {
            "id": "f:" + rel,
            "kind": "file",
            "name": parts[-1],
            "path": rel,
            "lang": lang,
            "loc": raw.count("\n") + 1,
            "size": len(raw),
            "parent": ("d:" + "/".join(parts[:-1])) if len(parts) > 1 else None,
        }

        if lang == "c++":
            types = parse_cpp(rel, raw, code, nodes, name_index)
        elif lang in ("kotlin", "java"):
            types = parse_jvm(rel, raw, code, lang, nodes, name_index)
        else:
            types = []

        file_names[rel] = {t["name"] for t in types}
        for t in types:
            nodes[t["id"]] = {
                "id": t["id"],
                "kind": t["kind"],
                "name": t["name"],
                "path": rel,
                "line": t["line"],
                "lang": lang,
                "parent": t.get("parent_type") or ("f:" + rel),
                "bases": t["bases"],
                "owner": t.get("owner"),
            }

    # directory nodes
    for d in sorted(dirs):
        parts = d.split("/")
        nodes["d:" + d] = {
            "id": "d:" + d,
            "kind": "dir",
            "name": parts[-1],
            "path": d,
            "parent": ("d:" + "/".join(parts[:-1])) if len(parts) > 1 else None,
        }

    type_names = {n["name"] for n in nodes.values() if n["kind"] in
                  ("class", "struct", "interface", "enum", "union", "object", "record")}

    # inheritance
    for n in list(nodes.values()):
        for base in n.get("bases") or []:
            target = pick_def(base, n["path"], name_index, nodes)
            if target and target != n["id"]:
                raw_edges.append((n["id"], target, "inherits", 1))
                stats["inherits"] += 1

    # includes / imports
    jvm_fqn = {}
    for rel, (raw, code) in texts.items():
        if LANG_OF[os.path.splitext(rel)[1]] in ("kotlin", "java"):
            pkg = PKG_RE.search(code)
            cls = os.path.splitext(rel.split("/")[-1])[0]
            if pkg:
                jvm_fqn.setdefault(pkg.group(1) + "." + cls, rel)

    for rel, (raw, code) in texts.items():
        lang = LANG_OF[os.path.splitext(rel)[1]]
        if lang == "c++":
            for m in INCLUDE_RE.finditer(raw):
                target = resolve_include(m.group(1), rel, include_index,
                                          ci_include_index)
                if target:
                    raw_edges.append(("f:" + rel, "f:" + target, "includes", 1))
                    stats["includes"] += 1
                else:
                    stats["includes_unresolved"] += 1
        elif lang in ("kotlin", "java"):
            for m in JVM_IMPORT_RE.finditer(code):
                fqn = m.group(1)
                target = jvm_fqn.get(fqn)
                if not target:
                    cls = fqn.split(".")[-1]
                    cands = [r for r in files if os.path.splitext(r.split("/")[-1])[0] == cls]
                    target = cands[0] if len(cands) == 1 else None
                if target and target != rel:
                    raw_edges.append(("f:" + rel, "f:" + target, "imports", 1))
                    stats["imports"] += 1

    # identifier use (types only, per file, capped).  A name that appears in a
    # quarter of all files is a scalar typedef, not an architectural dependency.
    doc_freq = Counter()
    use_counts = {}
    for rel, (raw, code) in texts.items():
        own = file_names.get(rel, ())
        counts = Counter(t for t in IDENT_RE.findall(code)
                         if t in type_names and t not in own)
        use_counts[rel] = counts
        doc_freq.update(counts.keys())
    ubiquitous = {name for name, c in doc_freq.items() if c > 0.25 * len(files)}
    for rel, counts in use_counts.items():
        edges = [(c, name) for name, c in counts.items() if name not in ubiquitous]
        edges.sort(reverse=True)
        for c, name in edges[:40]:
            target = pick_def(name, rel, name_index, nodes)
            if target:
                raw_edges.append(("f:" + rel, target, "uses", min(c, 99)))
                stats["uses"] += 1

    # JNI: Java native declarations <-> C JNIEXPORT entry points
    exports = {}
    for rel, (raw, code) in texts.items():
        for m in JNI_EXPORT_RE.finditer(code):
            exports[m.group(1)] = (rel, line_of(code, m.start()))
    for rel, (raw, code) in texts.items():
        if LANG_OF[os.path.splitext(rel)[1]] != "java":
            continue
        pkg = PKG_RE.search(code)
        cls = os.path.splitext(rel.split("/")[-1])[0]
        prefix = "Java_" + ((pkg.group(1).replace(".", "_") + "_") if pkg else "") + cls + "_"
        for m in JAVA_NATIVE_RE.finditer(code):
            sym = prefix + m.group(1)
            hit = exports.get(sym)
            if hit:
                raw_edges.append(("f:" + rel, "f:" + hit[0], "jni", 1))
                stats["jni"] += 1
            else:
                stats["jni_unresolved"] += 1

    # collapse duplicate edges
    merged = {}
    for s, t, kind, w in raw_edges:
        if s == t:
            continue
        key = (s, t, kind)
        merged[key] = merged.get(key, 0) + w

    edges = [{"source": s, "target": t, "kind": k, "weight": w}
             for (s, t, k), w in merged.items()]

    out_nodes = list(nodes.values())
    graph = {
        "meta": {
            "root": os.path.basename(os.path.abspath(root)),
            "files": len(files),
            "nodes": len(out_nodes),
            "edges": len(edges),
            "generated_by": "Tools/graphify.py",
        },
        "nodes": out_nodes,
        "edges": edges,
    }

    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "graph.json"), "w", encoding="utf-8") as fh:
        json.dump(graph, fh, separators=(",", ":"), sort_keys=False)
    with open(os.path.join(out_dir, "index.html"), "w", encoding="utf-8") as fh:
        fh.write(HTML)
    check_viewer(out_dir)
    write_summary(out_dir, graph, stats)
    print("graphify: wrote %s (%d nodes, %d edges)" %
          (out_dir, len(out_nodes), len(edges)), file=sys.stderr)
    print("graphify: serve with  python3 Tools/graphify.py serve", file=sys.stderr)


def check_viewer(out_dir):
    """Refuse to ship a viewer that does not parse (needs node, skipped if absent)."""
    import shutil
    import tempfile
    node = shutil.which("node")
    if not node:
        return
    html = HTML
    script = html.split("<script>", 1)[1].rsplit("</script>", 1)[0]
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as fh:
        fh.write(script)
        tmp = fh.name
    try:
        res = subprocess.run([node, "--check", tmp], capture_output=True, text=True)
        if res.returncode != 0:
            raise SystemExit("graphify: generated viewer has a syntax error:\n" +
                             res.stderr.strip())
    finally:
        os.unlink(tmp)


def write_summary(out_dir, graph, stats):
    deg = Counter()
    for e in graph["edges"]:
        deg[e["source"]] += 1
        deg[e["target"]] += 1
    by_id = {n["id"]: n for n in graph["nodes"]}
    langs = Counter(n.get("lang") for n in graph["nodes"] if n["kind"] == "file")
    kinds = Counter(n["kind"] for n in graph["nodes"])
    ekind = Counter(e["kind"] for e in graph["edges"])

    def label(nid):
        n = by_id[nid]
        where = n.get("path") or ""
        if n["kind"] not in ("file", "dir"):
            where = "%s:%s" % (where, n.get("line", ""))
        return "%s [%s] %s" % (n["name"], n["kind"], where)

    lines = [
        "# graphify summary",
        "",
        "| metric | value |",
        "| --- | --- |",
        "| source files | %d |" % graph["meta"]["files"],
        "| nodes | %d |" % graph["meta"]["nodes"],
        "| edges | %d |" % graph["meta"]["edges"],
        "| unresolved includes | %d |" % stats["includes_unresolved"],
        "| JNI links resolved | %d |" % stats["jni"],
        "| JNI declarations unmatched | %d |" % stats["jni_unresolved"],
        "",
        "## nodes by kind",
        "",
    ]
    for k, c in kinds.most_common():
        lines.append("- %s: %d" % (k, c))
    lines += ["", "## edges by kind", ""]
    for k, c in ekind.most_common():
        lines.append("- %s: %d" % (k, c))
    lines += ["", "## files by language", ""]
    for k, c in langs.most_common():
        lines.append("- %s: %d" % (k, c))
    lines += ["", "## most connected", ""]
    for nid, d in deg.most_common(25):
        lines.append("- %d edges - %s" % (d, label(nid)))
    with open(os.path.join(out_dir, "SUMMARY.md"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")


# ------------------------------------------------------------------------- main

def main(argv=None):
    ap = argparse.ArgumentParser(prog="graphify")
    ap.add_argument("command", choices=["build", "serve"])
    ap.add_argument("--root", default=".")
    ap.add_argument("--out", default="graphify-out")
    ap.add_argument("--port", type=int, default=8000)
    args = ap.parse_args(argv)
    root = os.path.abspath(args.root)
    out = args.out if os.path.isabs(args.out) else os.path.join(root, args.out)

    if args.command == "build":
        build(root, out)
        return 0

    import functools
    import http.server
    import socketserver
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=out)
    with socketserver.TCPServer(("0.0.0.0", args.port), handler) as httpd:
        print("graphify: http://localhost:%d/  (serving %s)" % (args.port, out),
              file=sys.stderr)
        httpd.serve_forever()
    return 0


HTML = r"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>graphify</title>
<style>
  :root {
    --bg: #0b0f14; --panel: #121821; --line: #1e2733; --text: #d7e0ea;
    --muted: #7f8fa3; --accent: #4ea3ff;
  }
  * { box-sizing: border-box; }
  html, body { margin: 0; height: 100%; overflow: hidden; background: var(--bg);
    color: var(--text); font: 13px/1.45 ui-sans-serif, system-ui, -apple-system, "Segoe UI", sans-serif; }
  #app { display: flex; height: 100%; }
  #side { width: 300px; flex: 0 0 300px; border-right: 1px solid var(--line);
    background: var(--panel); display: flex; flex-direction: column; }
  #main { position: relative; flex: 1; min-width: 0; }
  canvas { display: block; width: 100%; height: 100%; cursor: grab; }
  canvas.dragging { cursor: grabbing; }
  h1 { font-size: 13px; letter-spacing: .12em; text-transform: uppercase; margin: 0;
    padding: 14px 16px; border-bottom: 1px solid var(--line); color: var(--muted); }
  .section { padding: 12px 16px; border-bottom: 1px solid var(--line); }
  .row { display: flex; gap: 6px; flex-wrap: wrap; }
  button { background: #1a2330; color: var(--text); border: 1px solid #263241;
    border-radius: 6px; padding: 5px 9px; font: inherit; cursor: pointer; }
  button:hover { border-color: #35506e; }
  button.on { background: #17324d; border-color: var(--accent); color: #cfe6ff; }
  button:disabled { opacity: .4; cursor: default; }
  input[type=search] { width: 100%; background: #0d131b; color: var(--text);
    border: 1px solid #263241; border-radius: 6px; padding: 6px 8px; font: inherit; }
  .muted { color: var(--muted); }
  .stat { display: flex; justify-content: space-between; padding: 1px 0; }
  .stat b { font-weight: 600; font-variant-numeric: tabular-nums; }
  #results { max-height: 190px; overflow: auto; margin-top: 6px; }
  #results div { padding: 3px 6px; border-radius: 5px; cursor: pointer; white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; }
  #results div:hover, #results div.active { background: #1a2330; }
  #legend { font-size: 11px; }
  #legend span { display: inline-flex; align-items: center; gap: 5px; margin: 0 8px 4px 0; }
  .dot { width: 9px; height: 9px; border-radius: 50%; display: inline-block; }
  #inspector { flex: 1; overflow: auto; padding: 12px 16px; }
  #inspector h2 { font-size: 14px; margin: 0 0 2px; word-break: break-word; }
  #inspector .kind { color: var(--muted); font-size: 11px; text-transform: uppercase;
    letter-spacing: .08em; }
  #inspector table { width: 100%; border-collapse: collapse; margin-top: 8px; font-size: 12px; }
  #inspector td { padding: 2px 0; vertical-align: top; word-break: break-word; }
  #inspector td:first-child { color: var(--muted); width: 74px; }
  .neigh { margin-top: 10px; }
  .neigh div { padding: 2px 6px; border-radius: 5px; cursor: pointer;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .neigh div:hover { background: #1a2330; }
  #hud { position: absolute; left: 12px; bottom: 12px; font-size: 11px; color: var(--muted);
    background: rgba(11,15,20,.75); padding: 5px 9px; border-radius: 6px;
    border: 1px solid var(--line); pointer-events: none; }
  #crumb { position: absolute; left: 12px; top: 12px; display: flex; gap: 6px;
    align-items: center; background: rgba(11,15,20,.75); padding: 6px 9px;
    border-radius: 6px; border: 1px solid var(--line); }
  #crumb a { color: var(--accent); cursor: pointer; text-decoration: none; }
  #banner { position: absolute; right: 12px; top: 12px; max-width: 330px; background: #221a10;
    border: 1px solid #5a4520; color: #f0d8a8; padding: 8px 10px; border-radius: 6px;
    font-size: 12px; display: none; }
</style>
</head>
<body>
<div id="app">
  <aside id="side">
    <h1>graphify</h1>
    <div class="section">
      <div class="row" id="levels">
        <button data-level="dir">Directories</button>
        <button data-level="file">Files</button>
        <button data-level="symbol">Symbols</button>
      </div>
    </div>
    <div class="section">
      <input id="q" type="search" placeholder="Search names, paths, symbols">
      <div id="results"></div>
    </div>
    <div class="section" id="stats"></div>
    <div class="section">
      <div class="row" id="edgeFilters"></div>
    </div>
    <div class="section">
      <label class="muted" for="k">links per node: <b id="kv">3</b></label>
      <input id="k" type="range" min="1" max="20" value="3" style="width:100%">
    </div>
    <div class="section" id="legend"></div>
    <div id="inspector"><span class="muted">Select a node.</span></div>
  </aside>
  <main id="main">
    <canvas id="cv"></canvas>
    <div id="crumb"></div>
    <div id="banner"></div>
    <div id="hud"></div>
  </main>
</div>
<script>
"use strict";
const COLORS = {
  cpp: "#4ea3ff", kotlin: "#b07cff", java: "#f2a33c", script: "#3ecf8e",
  shader: "#ff7ab2", other: "#8a97a8"
};
const KIND_COLOR = {
  class: "#4ea3ff", struct: "#7fd0ff", interface: "#b07cff", enum: "#ffd166",
  union: "#ff9f68", object: "#c08cff", record: "#b07cff", method: "#9fb3c8",
  dir: "#6b7a8c", file: "#5d6b7d"
};
const EDGE_COLORS = {
  includes: "#4ea3ff", imports: "#b07cff", inherits: "#ffd166", uses: "#3ecf8e",
  jni: "#ff7ab2"
};
const LEVELS = ["dir", "file", "symbol"];

let G = null;                 // raw graph
let byId = new Map();
let level = "dir";
let focus = null;             // node id of the focused subtree (dir or file)
let shown = { nodes: [], edges: [], index: new Map() };
let selected = null, hovered = null, searchHits = new Set();
let enabledKinds = new Set(Object.keys(EDGE_COLORS));
let sim = null;
let view = { x: 0, y: 0, k: 1 };

const cv = document.getElementById("cv");
const ctx = cv.getContext("2d");
const hud = document.getElementById("hud");
const banner = document.getElementById("banner");
const crumb = document.getElementById("crumb");
const inspector = document.getElementById("inspector");
const results = document.getElementById("results");

function pathOf(id) { const n = byId.get(id); return n ? (n.path || n.name) : id; }
function depthOf(n) { return (n.path || "").split("/").length; }

function ancestors(id) {
  const out = [];
  let n = byId.get(id);
  while (n) { out.push(n.id); n = n.parent ? byId.get(n.parent) : null; }
  return out;
}

function visible(id) {
  // project a raw node id to the nearest node visible at the current level
  const chain = ancestors(id);
  if (level === "dir") {
    const lim = dirDepth();
    for (const c of chain) {
      const n = byId.get(c);
      if (n.kind === "dir" && depthOfPath(n.path) <= lim) return c;
    }
    return null;
  }
  if (level === "file") {
    for (const c of chain) if (byId.get(c).kind === "file") return c;
    return null;
  }
  return chain[0];
}

function depthOfPath(p) { return p ? p.split("/").length : 0; }

function dirDepth() {
  if (focus) return depthOfPath(pathOf(focus)) + 1;
  return 3;
}

function inFocus(id) {
  if (!focus) return true;
  return id === focus || id.startsWith(focus + "/") ||
         ancestors(id).includes(focus);
}

let ADJ = null;
function adjacency() {
  if (ADJ) return ADJ;
  ADJ = new Map();
  for (const e of G.edges) {
    if (!ADJ.has(e.source)) ADJ.set(e.source, []);
    if (!ADJ.has(e.target)) ADJ.set(e.target, []);
    ADJ.get(e.source).push(e);
    ADJ.get(e.target).push(e);
  }
  return ADJ;
}

function buildShown() {
  const index = new Map();
  let nodes = [];
  const limit = level === "symbol" ? 1200 : 9000;
  let note = "";

  const ego = level === "symbol" && !focus && selected && byId.has(selected);
  if (ego) {
    const keep = new Set([selected]);
    for (const e of adjacency().get(selected) || []) {
      keep.add(e.source === selected ? e.target : e.source);
      if (keep.size > 250) break;
    }
    nodes = [...keep].map(id => byId.get(id)).filter(Boolean);
    note = "ego network of " + byId.get(selected).name + " \u2014 " +
      (nodes.length - 1) + " direct neighbours";
  } else {
    for (const n of G.nodes) {
      if (level === "dir" && (n.kind !== "dir" || depthOfPath(n.path) !== dirDepth())) continue;
      if (level === "file" && n.kind !== "file") continue;
      if (level === "symbol" && !["class", "struct", "interface", "enum", "union",
          "object", "record", "method"].includes(n.kind)) continue;
      if (focus && !inFocus(n.id)) continue;
      nodes.push(n);
    }
  }

  let truncated = false;
  if (nodes.length > limit) {
    const deg = degreeMap();
    nodes.sort((a, b) => (deg.get(b.id) || 0) - (deg.get(a.id) || 0));
    nodes.length = limit;
    truncated = true;
  }
  for (const n of nodes) index.set(n.id, n);

  const agg = new Map();
  for (const e of G.edges) {
    if (!enabledKinds.has(e.kind)) continue;
    const s = visible(e.source), t = visible(e.target);
    if (!s || !t || s === t || !index.has(s) || !index.has(t)) continue;
    const key = s + "\u0000" + t + "\u0000" + e.kind;
    const cur = agg.get(key);
    if (cur) cur.weight += e.weight;
    else agg.set(key, { source: s, target: t, kind: e.kind, weight: e.weight });
  }
  let edges = [...agg.values()];
  const budget = parseInt(document.getElementById("k").value, 10) || 3;
  if (budget < 20) {
    const perNode = new Map();
    for (const e of edges) {
      for (const end of [e.source, e.target]) {
        let list = perNode.get(end);
        if (!list) perNode.set(end, list = []);
        list.push(e);
      }
    }
    const keep = new Set();
    for (const list of perNode.values()) {
      list.sort((a, b) => b.weight - a.weight);
      for (const e of list.slice(0, budget)) keep.add(e);
    }
    edges = [...keep];
  }
  const deg = new Map();
  for (const e of edges) {
    deg.set(e.source, (deg.get(e.source) || 0) + 1);
    deg.set(e.target, (deg.get(e.target) || 0) + 1);
  }
  shown = { nodes, edges, index, deg, labels: shortLabels(nodes) };
  banner.style.display = (truncated || note) ? "block" : "none";
  banner.textContent = note || ("Showing the " + limit +
    " most connected nodes. Focus a directory to see the rest.");
}

function shortLabels(nodes) {
  const parts = new Map();
  const byName = new Map();
  for (const n of nodes) {
    const seg = (n.path || n.name).split("/");
    parts.set(n.id, seg);
    const k = seg[seg.length - 1];
    if (!byName.has(k)) byName.set(k, []);
    byName.get(k).push(n.id);
  }
  const labels = new Map();
  for (const [id, seg] of parts) {
    let take = 1;
    while (take < seg.length) {
      const suffix = seg.slice(-take).join("/");
      const clash = (byName.get(seg[seg.length - 1]) || []).some(other => {
        if (other === id) return false;
        return parts.get(other).slice(-take).join("/") === suffix;
      });
      if (!clash) break;
      take++;
    }
    labels.set(id, seg.slice(-take).join("/"));
  }
  return labels;
}

let _deg = null;
function degreeMap() {
  if (_deg) return _deg;
  _deg = new Map();
  for (const e of G.edges) {
    _deg.set(e.source, (_deg.get(e.source) || 0) + 1);
    _deg.set(e.target, (_deg.get(e.target) || 0) + 1);
  }
  return _deg;
}

let dirLang = new Map();
function computeDirLang() {
  for (const n of G.nodes) {
    if (n.kind !== "file") continue;
    let p = n.parent;
    while (p) {
      let m = dirLang.get(p);
      if (!m) dirLang.set(p, m = {});
      m[n.lang] = (m[n.lang] || 0) + 1;
      const parent = byId.get(p);
      p = parent ? parent.parent : null;
    }
  }
}
function dirColor(id) {
  const m = dirLang.get(id);
  if (!m) return "#6b7a8c";
  let best = null, bestN = 0, total = 0;
  for (const [k, v] of Object.entries(m)) { total += v; if (v > bestN) { bestN = v; best = k; } }
  return bestN / total > 0.7 ? (COLORS[best] || COLORS.other) : "#8a97a8";
}

function nodeRadius(n, deg) {
  const base = level === "dir" ? 3.2 : level === "file" ? 2.0 : 2.6;
  return base + Math.min(10, Math.log2(1 + deg) * 1.6);
}

function layout() {
  const nodes = shown.nodes;
  const n = nodes.length;
  const idx = new Map(nodes.map((x, i) => [x.id, i]));
  const px = new Float64Array(n), py = new Float64Array(n);
  const rad = new Float64Array(n);
  const deg = shown.deg;
  let seed = 0x2f6e2b1;
  const rnd = () => ((seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff);
  const R = 800;
  // Seed by subsystem so the force pass refines clusters instead of mixing them:
  // every node gets a home on a ring, groups keep their members together.
  const groups = new Map();
  for (const node of nodes) {
    const key = (node.path || "").split("/").slice(0, 3).join("/");
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(node);
  }
  const names = [...groups.keys()].sort();
  const gx = new Float64Array(n), gy = new Float64Array(n);
  const gindex = new Map(nodes.map((x, i) => [x.id, i]));
  names.forEach((key, gi) => {
    const a = (gi / names.length) * 6.2832 - 1.5708;
    const ring = R * 0.92;
    const cx = Math.cos(a) * ring, cy = Math.sin(a) * ring;
    for (const node of groups.get(key)) {
      const i = gindex.get(node.id);
      const spread = 26 * Math.sqrt(groups.get(key).length);
      gx[i] = cx; gy[i] = cy;
      px[i] = cx + (rnd() - 0.5) * spread;
      py[i] = cy + (rnd() - 0.5) * spread;
      rad[i] = nodeRadius(node, deg.get(node.id) || 0);
    }
  });
  const edges = [];
  for (const e of shown.edges) {
    const a = idx.get(e.source), b = idx.get(e.target);
    if (a === undefined || b === undefined) continue;
    edges.push([a, b, Math.min(3, Math.log2(1 + e.weight) / 2)]);
  }
  sim = {
    n, px, py, rad, edges, idx, gx, gy, t: 1,
    k: 1.25 * Math.sqrt((4 * R * R) / Math.max(1, n)),
  };
  return sim;
}

function step() {
  if (!sim) return;
  const { n, px, py, rad, edges, gx, gy } = sim;
  const k = sim.k, t = sim.t;
  const dispX = new Float64Array(n), dispY = new Float64Array(n);
  const cell = k;
  const buckets = new Map();
  for (let i = 0; i < n; i++) {
    const key = Math.floor(px[i] / cell) + "," + Math.floor(py[i] / cell);
    let b = buckets.get(key);
    if (!b) buckets.set(key, b = []);
    b.push(i);
  }
  for (let i = 0; i < n; i++) {
    const gx = Math.floor(px[i] / cell), gy = Math.floor(py[i] / cell);
    for (let ox = -1; ox <= 1; ox++) for (let oy = -1; oy <= 1; oy++) {
      const b = buckets.get((gx + ox) + "," + (gy + oy));
      if (!b) continue;
      for (const j of b) {
        if (j <= i) continue;
        let dx = px[j] - px[i], dy = py[j] - py[i];
        let d2 = dx * dx + dy * dy;
        if (d2 < 0.01) { dx = 0.1 * ((i % 5) + 1); dy = 0.1 * ((j % 3) + 1); d2 = dx * dx + dy * dy; }
        const d = Math.sqrt(d2);
        const f = (k * k) / d;
        dispX[i] -= (dx / d) * f; dispY[i] -= (dy / d) * f;
        dispX[j] += (dx / d) * f; dispY[j] += (dy / d) * f;
        // keep circles from overlapping
        const minD = rad[i] + rad[j] + 3;
        if (d < minD) {
          const g = (minD - d) * 1.6;
          dispX[i] -= (dx / d) * g; dispY[i] -= (dy / d) * g;
          dispX[j] += (dx / d) * g; dispY[j] += (dy / d) * g;
        }
      }
    }
  }
  for (const [a, b, w] of edges) {
    const dx = px[b] - px[a], dy = py[b] - py[a];
    const d = Math.sqrt(dx * dx + dy * dy) || 0.01;
    const f = d * (0.40 + 0.40 * w);
    dispX[a] += (dx / d) * f; dispY[a] += (dy / d) * f;
    dispX[b] -= (dx / d) * f; dispY[b] -= (dy / d) * f;
  }
  const maxStep = k * 0.55 * t;
  for (let i = 0; i < n; i++) {
    dispX[i] -= px[i] * 0.02 + (px[i] - gx[i]) * 0.06;
    dispY[i] -= py[i] * 0.02 + (py[i] - gy[i]) * 0.06;
    const d = Math.sqrt(dispX[i] * dispX[i] + dispY[i] * dispY[i]);
    if (d > maxStep) { dispX[i] *= maxStep / d; dispY[i] *= maxStep / d; }
    px[i] += dispX[i]; py[i] += dispY[i];
  }
  sim.t = Math.max(0, t * 0.955 - 0.002);
}

function bounds() {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (let i = 0; i < sim.n; i++) {
    x0 = Math.min(x0, sim.px[i] - sim.rad[i]); x1 = Math.max(x1, sim.px[i] + sim.rad[i]);
    y0 = Math.min(y0, sim.py[i] - sim.rad[i]); y1 = Math.max(y1, sim.py[i] + sim.rad[i]);
  }
  if (!isFinite(x0)) return { x0: -1, y0: -1, x1: 1, y1: 1 };
  return { x0, y0, x1, y1 };
}

function fit(animate) {
  if (!sim || !sim.n) return;
  const b = bounds();
  const W = cv.clientWidth, H = cv.clientHeight;
  const k = Math.min(W / (b.x1 - b.x0 + 80), H / (b.y1 - b.y0 + 80));
  const target = {
    k: Math.max(0.05, Math.min(4, k)),
    x: W / 2 - ((b.x0 + b.x1) / 2) * Math.max(0.05, Math.min(4, k)),
    y: H / 2 - ((b.y0 + b.y1) / 2) * Math.max(0.05, Math.min(4, k)),
  };
  if (!animate) { view = target; return; }
  const from = { ...view }, t0 = performance.now();
  (function tween(t) {
    const p = Math.min(1, (t - t0) / 350);
    const e = 1 - Math.pow(1 - p, 3);
    view = { x: from.x + (target.x - from.x) * e, y: from.y + (target.y - from.y) * e,
             k: from.k + (target.k - from.k) * e };
    draw();
    if (p < 1) requestAnimationFrame(tween);
  })(t0);
}

function resize() {
  const dpr = window.devicePixelRatio || 1;
  cv.width = cv.clientWidth * dpr;
  cv.height = cv.clientHeight * dpr;
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
}

function draw() {
  const W = cv.clientWidth, H = cv.clientHeight;
  ctx.clearRect(0, 0, W, H);
  if (!sim) return;
  const sel = selected && shown.index.get(selected);
  const neigh = new Set();
  if (sel) {
    for (const e of shown.edges) {
      if (e.source === selected) neigh.add(e.target);
      else if (e.target === selected) neigh.add(e.source);
    }
  }
  const active = sel ? sel.id : hovered;
  ctx.save();
  ctx.translate(view.x, view.y);
  ctx.scale(view.k, view.k);
  const showLabels = view.k > 0.18;

  // edges
  ctx.lineWidth = 1 / view.k;
  for (const e of shown.edges) {
    const a = sim.idx.get(e.source), b = sim.idx.get(e.target);
    if (a === undefined || b === undefined) continue;
    const touches = active && (e.source === active || e.target === active);
    const w = Math.log2(1 + e.weight);
    ctx.globalAlpha = touches ? 0.85 : (active ? 0.04 : Math.min(0.45, 0.08 + w * 0.06));
    ctx.lineWidth = (touches ? 1.6 : Math.min(2.4, 0.5 + w * 0.25)) / view.k;
    ctx.strokeStyle = EDGE_COLORS[e.kind] || "#556";
    ctx.beginPath();
    ctx.moveTo(sim.px[a], sim.py[a]);
    ctx.lineTo(sim.px[b], sim.py[b]);
    ctx.stroke();
  }
  ctx.globalAlpha = 1;

  // nodes
  const deg = shown.deg;
  for (let i = 0; i < sim.n; i++) {
    const node = shown.nodes[i];
    const r = sim.rad[i];
    const hit = node.id === active || neigh.has(node.id) || searchHits.has(node.id);
    const dim = active && !hit;
    ctx.globalAlpha = dim ? 0.22 : 1;
    const color = level === "file" ? (COLORS[node.lang] || COLORS.other)
      : level === "dir" ? dirColor(node.id)
      : (KIND_COLOR[node.kind] || "#8a97a8");
    ctx.beginPath();
    ctx.arc(sim.px[i], sim.py[i], r, 0, 6.2832);
    ctx.fillStyle = color;
    ctx.fill();
    if (node.id === selected) {
      ctx.lineWidth = 2 / view.k;
      ctx.strokeStyle = "#fff";
      ctx.stroke();
    } else if (node.id === hovered) {
      ctx.lineWidth = 1.5 / view.k;
      ctx.strokeStyle = "#cfe6ff";
      ctx.stroke();
    }
  }
  ctx.globalAlpha = 1;

  ctx.restore();
  ctx.globalAlpha = 1;

  // labels are drawn in screen space: constant size, collision-culled
  if (view.k > 0.14) {
    ctx.font = "10px ui-sans-serif, system-ui, sans-serif";
    ctx.textAlign = "center";
    ctx.textBaseline = "top";
    const placed = [];
    const fits = (x, y, w, h) => {
      for (const r of placed) {
        if (x < r[0] + r[2] && x + w > r[0] && y < r[1] + r[3] && y + h > r[1]) return false;
      }
      placed.push([x, y, w, h]);
      return true;
    };
    const order = [];
    const labelBudget = level === "dir" ? 200 : level === "file" ? 90 : 120;
    const minDeg = level === "dir" ? 2 : level === "file" ? 10 : 4;
    for (let i = 0; i < sim.n; i++) {
      const node = shown.nodes[i];
      const d = deg.get(node.id) || 0;
      const isActive = node.id === active || neigh.has(node.id) || node.id === selected;
      if (!isActive && d < minDeg) continue;
      if (active && !isActive) continue;
      order.push({ i, node, d, isActive });
    }
    order.sort((a, b) => (b.isActive - a.isActive) || (b.d - a.d));
    let drawn = 0;
    for (const item of order) {
      if (drawn >= labelBudget) break;
      const { i, node } = item;
      const sx = sim.px[i] * view.k + view.x;
      const sy = sim.py[i] * view.k + view.y;
      if (sx < -80 || sy < -20 || sx > cv.clientWidth + 80 || sy > cv.clientHeight + 20) continue;
      let label = shown.labels.get(node.id) || node.name;
      if (label.length > 34) label = "\u2026" + label.slice(-33);
      const w = ctx.measureText(label).width;
      const ly = sy + sim.rad[i] * view.k + 3;
      if (!fits(sx - w / 2 - 4, ly - 1, w + 8, 14)) continue;
      ctx.globalAlpha = 0.92;
      ctx.fillStyle = item.isActive ? "#ffffff" : "#a9bacd";
      ctx.fillText(label, sx, ly);
      drawn++;
    }
    ctx.globalAlpha = 1;
  }
  hud.textContent = shown.nodes.length + " nodes / " + shown.edges.length +
    " edges \u00b7 " + view.k.toFixed(2) + "\u00d7" +
    (active ? " \u00b7 active " + (byId.get(active) || {}).name : " \u00b7 none");
}

let running = false;
let userMoved = false;
let fitted = false;
function tick() {
  if (!sim) return;
  if (sim.t > 0.006) {
    const budget = sim.n > 3000 ? 1 : 3;
    for (let i = 0; i < budget; i++) step();
    draw();
    requestAnimationFrame(tick);
  } else {
    sim.t = 0;
    if (!userMoved && !fitted) { fitted = true; fit(true); }
    draw();
    running = false;
  }
}
function kick(alpha) {
  if (!sim) return;
  fitted = false;
  sim.t = Math.max(sim.t, alpha || 0.9);
  if (!running) { running = true; requestAnimationFrame(tick); }
}

function pick(mx, my) {
  if (!sim) return null;
  const x = (mx - view.x) / view.k, y = (my - view.y) / view.k;
  let best = null, bestD = Infinity;
  for (let i = 0; i < sim.n; i++) {
    const dx = sim.px[i] - x, dy = sim.py[i] - y;
    const d2 = dx * dx + dy * dy;
    const r = sim.rad[i] + 5 / view.k;
    if (d2 <= r * r && d2 < bestD) { bestD = d2; best = shown.nodes[i]; }
  }
  return best;
}

function describe(n) {
  const rows = [];
  if (n.path) rows.push(["path", n.path]);
  if (n.line) rows.push(["line", n.line]);
  if (n.lang) rows.push(["language", n.lang]);
  if (n.loc) rows.push(["loc", n.loc]);
  if (n.owner) rows.push(["class", n.owner]);
  if (n.bases && n.bases.length) rows.push(["bases", n.bases.join(", ")]);
  const deg = degreeMap();
  rows.push(["connections", deg.get(n.id) || 0]);
  let html = "<h2>" + esc(n.name) + "</h2><div class='kind'>" + esc(n.kind) +
    (n.lang && n.kind !== "file" ? " \u00b7 " + esc(n.lang) : "") + "</div><table>";
  for (const [k, v] of rows) html += "<tr><td>" + k + "</td><td>" + esc(String(v)) + "</td></tr>";
  html += "</table>";

  const groups = {};
  for (const e of shown.edges) {
    let other = null, dir = null;
    if (e.source === n.id) { other = e.target; dir = "\u2192"; }
    else if (e.target === n.id) { other = e.source; dir = "\u2190"; }
    if (!other) continue;
    (groups[e.kind] = groups[e.kind] || []).push({ other, dir, weight: e.weight });
  }
  for (const kind of Object.keys(groups).sort()) {
    const list = groups[kind].sort((a, b) => b.weight - a.weight).slice(0, 40);
    html += "<div class='neigh'><div class='kind'>" + kind + " (" + groups[kind].length +
      ")</div>";
    for (const item of list) {
      const o = byId.get(item.other);
      html += "<div data-goto='" + esc(item.other) + "'>" + item.dir + " " +
        esc(o ? (o.path || o.name) : item.other) + "</div>";
    }
    html += "</div>";
  }
  inspector.innerHTML = html;
  inspector.querySelectorAll("[data-goto]").forEach(el => {
    el.addEventListener("click", () => {
      const id = el.getAttribute("data-goto");
      selectNode(id, true);
    });
  });
}

function esc(s) {
  return String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;",
    '"': "&quot;", "'": "&#39;" }[c]));
}

function egoFocus(id) {
  level = "symbol";
  focus = null;
  selected = id;
  syncLevelButtons();
  legendPanel();
  buildShown();
  layout();
  fit(false);
  kick(1);
  const node = byId.get(id);
  if (node) describe(node);
  updateCrumb();
}

function selectNode(id, centre) {
  selected = id;
  const node = byId.get(id);
  if (!node) return;
  if (!shown.index.has(id)) {
    // switch to a level where the node exists, then focus its parent
    const kind = node.kind;
    const want = kind === "dir" ? "dir" : (kind === "file" ? "file" : "symbol");
    if (want !== level) { level = want; syncLevelButtons(); }
    if (!shown.index.has(id)) {
      focus = node.kind === "file" ? node.parent : (node.kind === "dir" ? node.id : (byId.get(node.parent)?.parent || null));
      buildShown(); layout(); kick(1);
    }
  }
  describe(node);
  if (centre) {
    const i = sim && sim.idx.get(id);
    if (i !== undefined) {
      view.x = cv.clientWidth / 2 - sim.px[i] * view.k;
      view.y = cv.clientHeight / 2 - sim.py[i] * view.k;
    }
  }
  draw();
}

function syncLevelButtons() {
  document.querySelectorAll("#levels button").forEach(b => {
    b.classList.toggle("on", b.dataset.level === level);
  });
  updateCrumb();
}

function updateCrumb() {
  let html = "<a data-focus=''>" + esc(G.meta.root) + "</a>";
  if (focus) {
    const parts = pathOf(focus).split("/");
    const isDir = byId.get(focus).kind === "dir";
    let acc = [];
    parts.forEach((p, i) => {
      acc.push(p);
      const last = i === parts.length - 1;
      const id = isDir || !last ? "d:" + acc.join("/") : focus;
      html += " <span class='muted'>/</span> <a data-focus='" + esc(id) + "'>" + esc(p) + "</a>";
    });
  }
  html += " <span class='muted'>\u00b7 " + level + "s</span>";
  crumb.innerHTML = html;
  crumb.querySelectorAll("[data-focus]").forEach(el => el.addEventListener("click", () => {
    const id = el.getAttribute("data-focus");
    focus = id || null;
    buildShown(); layout(); fit(false); kick(1); updateCrumb();
  }));
}

function setLevel(next) {
  level = next;
  if (level === "dir" && focus && byId.get(focus).kind === "file") focus = byId.get(focus).parent;
  syncLevelButtons();
  legendPanel();
  buildShown(); layout(); fit(false); kick(1);
  results.innerHTML = "";
  if (selected && !shown.index.has(selected)) {
    selected = null;
    inspector.innerHTML = "<div class='muted'>Select a node.</div>";
  }
}

function search(term) {
  results.innerHTML = "";
  searchHits = new Set();
  const t = term.trim().toLowerCase();
  if (t.length < 2) { draw(); return; }
  const hits = [];
  for (const n of G.nodes) {
    const name = n.name.toLowerCase();
    const path = (n.path || "").toLowerCase();
    let rank = -1;
    if (name === t) rank = 0;
    else if (name.startsWith(t)) rank = 1;
    else if (name.includes(t)) rank = 2;
    else if (path.includes(t)) rank = 3;
    if (rank < 0) continue;
    hits.push({ n, rank });
    if (hits.length > 6000) break;
  }
  hits.sort((a, b) => a.rank - b.rank || a.n.name.length - b.n.name.length);
  const top = hits.slice(0, 60).map(h => h.n);
  for (const n of top) {
    const d = document.createElement("div");
    d.textContent = n.name + (n.kind === "file" || n.kind === "dir" ? "" : "  \u00b7 " + n.kind);
    d.title = n.path || n.name;
    d.addEventListener("click", () => {
      searchHits = new Set([n.id]);
      if (n.kind === "file" || n.kind === "dir") {
        selectNode(n.id, true);
        return;
      }
      egoFocus(n.id);
    });
    results.appendChild(d);
  }
  for (const h of hits.slice(0, 300)) searchHits.add(h.n.id);
  if (!top.length) results.innerHTML = "<div class='muted'>no match</div>";
  draw();
  for (const n of hits.slice(0, 300)) searchHits.add(n.id);
  if (!top.length) results.innerHTML = "<div class='muted'>no match</div>";
  draw();
}

function statsPanel() {
  const deg = degreeMap();
  const m = G.meta;
  let top = "";
  const nodes = G.nodes.filter(n => n.kind === "file" || n.kind === "dir");
  nodes.sort((a, b) => (deg.get(b.id) || 0) - (deg.get(a.id) || 0));
  for (const n of nodes.slice(0, 6)) {
    top += "<div class='stat'><span title='" + esc(n.path) + "'>" + esc(n.name) +
      "</span><b>" + (deg.get(n.id) || 0) + "</b></div>";
    // name only; the full path is in the tooltip
  }
  document.getElementById("stats").innerHTML =
    "<div class='stat'><span>source files</span><b>" + m.files + "</b></div>" +
    "<div class='stat'><span>nodes</span><b>" + m.nodes + "</b></div>" +
    "<div class='stat'><span>edges</span><b>" + m.edges + "</b></div>" +
    "<div class='stat' style='margin-top:8px'><span class='muted'>most connected</span></div>" +
    top;
}

function edgeFilterPanel() {
  const wrap = document.getElementById("edgeFilters");
  const counts = {};
  for (const e of G.edges) counts[e.kind] = (counts[e.kind] || 0) + 1;
  for (const kind of Object.keys(EDGE_COLORS)) {
    const b = document.createElement("button");
    b.className = "on";
    b.textContent = kind + " " + (counts[kind] || 0);
    b.style.borderColor = EDGE_COLORS[kind];
    b.addEventListener("click", () => {
      if (enabledKinds.has(kind)) { enabledKinds.delete(kind); b.classList.remove("on"); }
      else { enabledKinds.add(kind); b.classList.add("on"); }
      buildShown(); layout(); kick(1);
    });
    wrap.appendChild(b);
  }
}

function legendPanel() {
  const el = document.getElementById("legend");
  const symbol = level === "symbol";
  let html = "<div class='muted' style='margin-bottom:6px'>" +
    (symbol ? "colour = symbol kind" : "colour = language (dirs: dominant)") + "</div>";
  const map = symbol ? KIND_COLOR : COLORS;
  for (const [k, v] of Object.entries(map)) {
    if (k === "other" || (symbol && k === "method")) continue;
    html += "<span><i class='dot' style='background:" + v + "'></i>" + k + "</span>";
  }
  el.innerHTML = html;
}

// ---- interaction -----------------------------------------------------------
let drag = null;
cv.addEventListener("mousedown", e => {
  const r = cv.getBoundingClientRect();
  drag = { x: e.clientX, y: e.clientY, vx: view.x, vy: view.y, moved: false };
  cv.classList.add("dragging");
});
window.addEventListener("mouseup", e => {
  if (drag && !drag.moved) {
    const r = cv.getBoundingClientRect();
    const n = pick(e.clientX - r.left, e.clientY - r.top);
    if (n) selectNode(n.id, false); else { selected = null; inspector.innerHTML = "<span class='muted'>Select a node.</span>"; draw(); }
  }
  drag = null;
  cv.classList.remove("dragging");
});
window.addEventListener("mousemove", e => {
  if (drag) {
    const dx = e.clientX - drag.x, dy = e.clientY - drag.y;
    if (Math.abs(dx) + Math.abs(dy) > 3) drag.moved = true;
    if (drag.moved) { userMoved = true; view.x = drag.vx + dx; view.y = drag.vy + dy; draw(); }
    return;
  }
  const r = cv.getBoundingClientRect();
  if (e.target !== cv) return;
  const n = pick(e.clientX - r.left, e.clientY - r.top);
  const id = n ? n.id : null;
  if (id !== hovered) {
    hovered = id;
    cv.style.cursor = id ? "pointer" : "grab";
    draw();
  }
});
cv.addEventListener("dblclick", e => {
  const r = cv.getBoundingClientRect();
  const n = pick(e.clientX - r.left, e.clientY - r.top);
  if (!n) return;
  if (n.kind === "dir") { focus = n.id; buildShown(); layout(); fit(false); kick(1); updateCrumb(); }
  else if (n.kind === "file") { focus = n.id; level = "symbol"; syncLevelButtons(); buildShown(); layout(); fit(false); kick(1); updateCrumb(); }
  else { egoFocus(n.id); }
});
cv.addEventListener("wheel", e => {
  e.preventDefault();
  const r = cv.getBoundingClientRect();
  const mx = e.clientX - r.left, my = e.clientY - r.top;
  userMoved = true;
  const k2 = Math.max(0.03, Math.min(8, view.k * Math.exp(-e.deltaY * 0.0015)));
  view.x = mx - (mx - view.x) * (k2 / view.k);
  view.y = my - (my - view.y) * (k2 / view.k);
  view.k = k2;
  draw();
}, { passive: false });
window.addEventListener("keydown", e => {
  if (e.key === "Escape") {
    if (focus) { focus = null; buildShown(); layout(); fit(false); kick(1); updateCrumb(); }
    else { selected = null; draw(); }
  }
  if (e.key === "f") fit(true);
});
window.addEventListener("resize", () => { resize(); draw(); });
document.querySelectorAll("#levels button").forEach(b => {
  b.addEventListener("click", () => setLevel(b.dataset.level));
});
document.getElementById("q").addEventListener("input", e => search(e.target.value));
document.getElementById("k").addEventListener("input", e => {
  document.getElementById("kv").textContent = e.target.value;
  buildShown(); layout(); fit(false); kick(1);
});

// ---- boot ------------------------------------------------------------------
async function boot() {
  resize();
  try {
    const res = await fetch("graph.json");
    if (!res.ok) throw new Error("HTTP " + res.status);
    G = await res.json();
  } catch (err) {
    document.body.innerHTML = "<div style='padding:24px;font:14px system-ui;color:#d7e0ea'>" +
      "Could not load <code>graph.json</code> (" + esc(err.message) + ").<br><br>" +
      "Serve the folder instead of opening the file:<br><code>python3 Tools/graphify.py serve</code>" +
      "</div>";
    return;
  }
  for (const n of G.nodes) byId.set(n.id, n);
  computeDirLang();
  statsPanel();
  edgeFilterPanel();
  legendPanel();
  syncLevelButtons();
  buildShown();
  layout();
  fit(false);
  kick(1);
  draw();
}
window.addEventListener("error", e => {
  hud.textContent = "error: " + e.message + " @" + e.lineno;
});
boot();
</script>
</body>
</html>
"""


if __name__ == "__main__":
    sys.exit(main())

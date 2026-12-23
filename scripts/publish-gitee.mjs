#!/usr/bin/env node
/**
 * Mirror a GitHub release into the Gitee release of the same tag.
 *
 * Gitee has no GitHub-Actions equivalent of its own, so the GitHub release is
 * the source of truth and this script copies its assets (and notes) into a
 * Gitee release. Consumers (e.g. aiti-ui-env) then download from GitHub with
 * the Gitee release as the mirror.
 *
 * Usage:
 *   node scripts/publish-gitee.mjs --tag v2.7.10-aiti.1 --repo aiti-ai/tightvnc-server \
 *     [--gh-repo aiti-ai/tightvnc-server] [--assets dist] [--body-file RELEASE.md]
 *
 * Env:
 *   AITI_GITEE_TOKEN  Gitee personal access token (required, scope: projects)
 *   GITEE_TARGET      target_commitish when the Gitee release must be created (default: main)
 *   GITHUB_TOKEN      optional: raises the GitHub API rate limit when fetching the notes
 *
 * Gitee caps release attachments at 100 MB. This script refuses larger files
 * instead of splitting them: the TightVNC package is ~2 MB.
 */
import { readFileSync, readdirSync, statSync } from "node:fs";
import { basename, join } from "node:path";

const args = process.argv.slice(2);
const opt = (flag) => (args.includes(flag) ? args[args.indexOf(flag) + 1] : null);

const TAG = opt("--tag");
const REPO = opt("--repo");
const GH_REPO = opt("--gh-repo");
const ASSETS = opt("--assets");
const BODY_FILE = opt("--body-file");
const TOKEN = process.env.AITI_GITEE_TOKEN;
const TARGET = process.env.GITEE_TARGET || "main";
const API = (process.env.AITI_GITEE_API_BASE || "https://gitee.com/api/v5").replace(/\/$/, "");
const MAX_ASSET = 100 * 1024 * 1024;

if (!TAG || !REPO) {
  console.error("usage: publish-gitee.mjs --tag <tag> --repo <owner/repo> [--gh-repo owner/repo] [--assets dir] [--body-file file]");
  process.exit(2);
}
if (!TOKEN) {
  console.error("AITI_GITEE_TOKEN is required (Gitee personal access token)");
  process.exit(2);
}

const api = (p, init = {}) => fetch(`${API}/repos/${REPO}${p}`, init);

async function githubNotes() {
  if (!GH_REPO) return "";
  try {
    const headers = { "user-agent": "tightvnc-server-release" };
    if (process.env.GITHUB_TOKEN) headers.authorization = `Bearer ${process.env.GITHUB_TOKEN}`;
    const r = await fetch(`https://api.github.com/repos/${GH_REPO}/releases/tags/${TAG}`, { headers });
    if (!r.ok) return "";
    const d = await r.json();
    return String(d.body || "").trim();
  } catch { return ""; }
}

let notes = "";
if (BODY_FILE) {
  try { notes = readFileSync(BODY_FILE, "utf8").trim(); } catch { /* keep empty */ }
}
if (!notes) notes = await githubNotes();
const mirrorNote = `Prebuilt release mirror of https://github.com/${GH_REPO || REPO}/releases/tag/${TAG} (identical assets).`;
const body = notes ? `${mirrorNote}\n\n---\n\n${notes}` : mirrorNote;

let rel = await (await api(`/releases/tags/${TAG}?access_token=${TOKEN}`)).json();
if (!rel || !rel.id || rel.message) {
  console.log(`[gitee] release ${TAG} not found - creating (target_commitish=${TARGET})`);
  const r = await api("/releases", {
    method: "POST",
    headers: { "content-type": "application/x-www-form-urlencoded" },
    body: new URLSearchParams({ access_token: TOKEN, tag_name: TAG, target_commitish: TARGET, name: TAG, body }),
  });
  rel = await r.json();
  if (!rel.id) throw new Error(`Gitee release create failed: ${JSON.stringify(rel).slice(0, 300)}`);
} else {
  const r = await api(`/releases/${rel.id}`, {
    method: "PATCH",
    headers: { "content-type": "application/x-www-form-urlencoded" },
    body: new URLSearchParams({ access_token: TOKEN, tag_name: TAG, name: rel.name || TAG, body }),
  });
  if (!r.ok) console.error(`[gitee] warning: release body update failed (HTTP ${r.status})`);
}
console.log(`[gitee] release id=${rel.id} tag=${rel.tag_name}`);

if (!ASSETS) {
  console.log("[gitee] no --assets dir - release/notes only");
  process.exit(0);
}

const files = readdirSync(ASSETS).map((f) => join(ASSETS, f)).filter((f) => statSync(f).isFile());
for (const f of files) {
  const size = statSync(f).size;
  if (size > MAX_ASSET) {
    console.error(`[gitee] ${basename(f)} is ${(size / 1048576).toFixed(1)} MB - over the 100 MB attachment cap`);
    process.exit(1);
  }
}

const existing = (await (await api(`/releases/${rel.id}/attach_files?access_token=${TOKEN}`)).json()) || [];
for (const a of existing) {
  if (!files.some((f) => basename(f) === a.name)) continue;
  console.log(`[gitee] replacing attachment ${a.name}`);
  const r = await api(`/releases/${rel.id}/attach_files/${a.id}?access_token=${TOKEN}`, { method: "DELETE" });
  if (!r.ok) throw new Error(`cannot delete ${a.name}: HTTP ${r.status}`);
}

let failed = 0;
for (const f of files) {
  const name = basename(f);
  const form = new FormData();
  form.append("access_token", TOKEN);
  form.append("file", new Blob([readFileSync(f)]), name);
  const r = await api(`/releases/${rel.id}/attach_files`, { method: "POST", body: form });
  const j = await r.json().catch(() => ({}));
  if (r.ok && j.name === name) console.log(`[gitee] uploaded ${name}`);
  else { failed++; console.error(`[gitee] upload ${name} failed: HTTP ${r.status} ${JSON.stringify(j).slice(0, 200)}`); }
}
process.exit(failed ? 1 : 0);

// Puts the same release on GitHub. Doing it again replaces the files and the text.
//   GH_TOKEN=... node packaging/github-release.mjs OWNER/REPO TAG NOTES.md FOLDER
import { readFile, readdir } from "node:fs/promises";
import { execFileSync } from "node:child_process";

const [repo, tag, notes, folder] = process.argv.slice(2);
if (!process.env.GH_TOKEN) throw new Error("No token for GitHub. Add the secret RELEASE_GITHUB_TOKEN to this repository.");
const api = process.env.GITHUB_API ?? "https://api.github.com";

async function call(method, url, body, type = "application/json") {
  const r = await fetch(url.startsWith("http") ? url : api + url, {
    method,
    body: type === "application/json" ? JSON.stringify(body) : body,
    headers: {
      Authorization: `Bearer ${process.env.GH_TOKEN}`, Accept: "application/vnd.github+json",
      "Content-Type": type, "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "release-script",
    },
  });
  if (r.status === 404 && method === "GET") return null;
  if (!r.ok) throw new Error(`GitHub said ${r.status} to ${method} ${url}: ${(await r.text()).slice(0, 300)}`);
  return r.status === 204 ? null : r.json();
}

const found = await call("GET", `/repos/${repo}`);
if (!found) throw new Error(`${repo} isn't on GitHub, or the token can't see it.`);
const name = `/repos/${found.full_name}`; // also right after the repository got another name

// The mirror brings the tag to GitHub. A release without it would make a tag in the wrong place.
const commit = execFileSync("git", ["rev-parse", `${tag}^{commit}`]).toString().trim();
for (let i = 0; ; ++i) {
  const there = await call("GET", `${name}/commits/${encodeURIComponent(tag)}`).catch(() => null);
  if (there?.sha === commit) break;
  if (there) throw new Error(`${tag} on GitHub is another commit (${there.sha}).`);
  if (i === 40) throw new Error(`${tag} isn't on GitHub after 20 minutes. Does the mirror work?`);
  console.log(`Waiting for ${tag} to reach GitHub`);
  await new Promise((r) => setTimeout(r, Number(process.env.WAIT_MS ?? 30000)));
}

const text = { tag_name: tag, name: `KK NohBoard ${tag.slice(1)}`, body: await readFile(notes, "utf8") };
let release = await call("GET", `${name}/releases/tags/${tag}`);
release = release ? await call("PATCH", `${name}/releases/${release.id}`, text) : await call("POST", `${name}/releases`, text);
for (const file of (await readdir(folder)).sort()) {
  const old = release.assets?.find((a) => a.name === file);
  if (old) await call("DELETE", `${name}/releases/assets/${old.id}`);
  const to = release.upload_url.replace(/\{.*/, "") + `?name=${encodeURIComponent(file)}`;
  await call("POST", to, await readFile(`${folder}/${file}`), "application/octet-stream");
  console.log(`${file} is on GitHub`);
}
console.log(release.html_url);

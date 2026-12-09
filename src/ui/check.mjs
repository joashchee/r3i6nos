#!/usr/bin/env node
// Checks an app's vendored ansiapps-ui copies against its lock file, offline.
// sync.mjs copies this file into the app, so its release script and CI can run
// it:   node src/ui/check.mjs [app folder]
import { createHash } from "node:crypto";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve, sep } from "node:path";
import { pathToFileURL, fileURLToPath } from "node:url";

export const LOCK = "ansiapps-ui.lock.json";

/** Line endings don't count, so a Windows checkout still matches. */
export const hash = (data) => createHash("sha256").update(data.toString("utf8").replace(/\r\n/g, "\n")).digest("hex");

/** A path from a lock file, refused if it would leave the app's folder. */
export function inside(app, path) {
  const full = resolve(app, path);
  if (!full.startsWith(resolve(app) + sep)) throw new Error(`${path} is outside ${app}`);
  return full;
}

export const readLock = (app) => (existsSync(join(app, LOCK)) ? JSON.parse(readFileSync(join(app, LOCK), "utf8")) : null);

/** What is wrong with the copies, in words; empty when they match. */
export function check(app) {
  const lock = readLock(app);
  if (!lock) return [`no ${LOCK} in ${app}`];
  const wrong = [];
  for (const [path, want] of Object.entries(lock.files)) {
    const full = inside(app, path);
    if (!existsSync(full)) wrong.push(`missing: ${path}`);
    else if (hash(readFileSync(full)) !== want) wrong.push(`edited here: ${path} (make the change in ansiapps-ui, then sync)`);
  }
  for (const module of lock.modules) {
    const dir = `${lock.dir}/${module}`;
    if (!existsSync(inside(app, dir))) continue;
    for (const name of readdirSync(inside(app, dir))) {
      if (!name.startsWith(".") && !(`${dir}/${name}` in lock.files)) wrong.push(`not from the kit: ${dir}/${name}`);
    }
  }
  return wrong;
}

/** The nearest folder from `start` upwards that has a lock file. */
function findApp(start) {
  for (let d = start; ; d = dirname(d)) {
    if (existsSync(join(d, LOCK))) return d;
    if (dirname(d) === d) return null;
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const app = process.argv[2] ? resolve(process.argv[2]) : findApp(dirname(fileURLToPath(import.meta.url)));
  const wrong = app ? check(app) : [`no ${LOCK} found`];
  if (wrong.length) {
    console.error(`ansiapps-ui check failed:\n  ${wrong.join("\n  ")}`);
    process.exit(1);
  }
  console.log(`ansiapps-ui copies match ${LOCK} (${readLock(app).commit.slice(0, 7)})`);
}

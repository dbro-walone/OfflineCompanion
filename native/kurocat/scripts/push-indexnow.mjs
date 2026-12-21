#!/usr/bin/env node
import fs from "node:fs";
import path from "node:path";

const HOST = "kurocat.cc";
const KEY = "adfc0a118a8071782d6de9e7ec8e4d8b";
const KEY_LOCATION = `https://${HOST}/${KEY}.txt`;
const SITEMAP_PATH = path.resolve(process.cwd(), "homepage/sitemap.xml");

const xml = fs.readFileSync(SITEMAP_PATH, "utf8");
const urls = [...xml.matchAll(/<loc>(.*?)<\/loc>/g)].map((m) => m[1].trim()).filter(Boolean);

const payload = { host: HOST, key: KEY, keyLocation: KEY_LOCATION, urlList: urls };

if (process.argv.includes("--dry-run")) {
  console.log(JSON.stringify(payload, null, 2));
  process.exit(0);
}

const res = await fetch("https://api.indexnow.org/indexnow", {
  method: "POST",
  headers: { "Content-Type": "application/json; charset=utf-8" },
  body: JSON.stringify(payload),
});
console.log(`IndexNow response: HTTP ${res.status}`);
if (!res.ok) {
  console.warn(await res.text());
}

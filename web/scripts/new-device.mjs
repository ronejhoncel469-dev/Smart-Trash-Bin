// Creates a device key and prints the SQL that registers the bin in Supabase.
// The key is shown once here and never stored anywhere; only its HMAC goes into
// the database. Use the SAME DEVICE_KEY_PEPPER as the Vercel project.
//
//   PowerShell:
//   $env:DEVICE_KEY_PEPPER = "<the pepper from Vercel>"
//   node scripts/new-device.mjs BIN-001 "Smart Bin 1" "Main building lobby"
//
// (Later key changes: admin Settings page -> Rotate device key.)
import { createHmac, randomBytes } from "node:crypto";

const [id, name = id, location = ""] = process.argv.slice(2);
const pepper = process.env.DEVICE_KEY_PEPPER ?? "";
if (!id || !/^[A-Za-z0-9_-]{1,32}$/.test(id)) {
  console.error('usage: node scripts/new-device.mjs <DEVICE_ID> ["name"] ["location"]');
  process.exit(1);
}
if (pepper.length < 16) {
  console.error("Set DEVICE_KEY_PEPPER (same value as in Vercel, at least 16 characters) first.");
  process.exit(1);
}
const key = randomBytes(32).toString("base64url");
const hash = createHmac("sha256", pepper).update(key, "utf8").digest("hex");
const q = (s) => `'${String(s).replace(/'/g, "''")}'`;

console.log(`\nDevice key for ${id} (copy it now, it is not saved anywhere):\n\n  ${key}\n`);
console.log("Run this in Supabase -> SQL Editor:\n");
console.log(
  `insert into public.devices (id, name, location, api_key_hash)\nvalues (${q(id)}, ${q(name)}, ${q(location)}, ${q(hash)})\n` +
    `on conflict (id) do update set api_key_hash = excluded.api_key_hash;\n`,
);
console.log(`Then on the bin (USB serial, 115200): set id ${id}   /   set key <the key above>   /   reboot\n`);

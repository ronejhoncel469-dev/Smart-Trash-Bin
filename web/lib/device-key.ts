// Device keys: the bin sends its key in "X-Device-Key"; the database stores
// only HMAC-SHA256(DEVICE_KEY_PEPPER, key) in devices.api_key_hash.
import { createHmac, randomBytes } from "node:crypto";

export function hashDeviceKey(key: string, pepper: string): string {
  return createHmac("sha256", pepper).update(key, "utf8").digest("hex");
}

// 32 random bytes, URL-safe: fits the modem's 256-byte USERDATA header easily.
export function newDeviceKey(): string {
  return randomBytes(32).toString("base64url");
}

export function getPepper(): string {
  const p = process.env.DEVICE_KEY_PEPPER;
  if (!p || p.length < 16) throw new Error("DEVICE_KEY_PEPPER is not set (min 16 chars)");
  return p;
}

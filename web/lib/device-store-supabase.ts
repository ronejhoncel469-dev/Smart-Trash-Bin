import "server-only";

import { createAdminClient } from "./supabase/admin";
import type { DeviceStore, StatusReply } from "./device-store";

function check<T>(r: { data: T | null; error: { message: string } | null }): T {
  if (r.error) throw new Error(r.error.message);
  return r.data as T;
}

export function supabaseDeviceStore(): DeviceStore {
  const db = createAdminClient();
  return {
    async auth(deviceId, keyHash) {
      return check(await db.rpc("device_auth", { p_device: deviceId, p_key_hash: keyHash })) === true;
    },
    async ingestEvents(deviceId, events) {
      return Number(check(await db.rpc("ingest_events", { p_device: deviceId, p_events: events })));
    },
    async ingestLock(deviceId, events) {
      return Number(check(await db.rpc("ingest_lock", { p_device: deviceId, p_events: events })));
    },
    async ingestTap(deviceId, tap) {
      check(await db.rpc("ingest_tap", { p_device: deviceId, p_seq: tap.seq, p_ts: tap.ts, p_uid: tap.uid }));
    },
    async ingestStatus(deviceId, status) {
      return check(await db.rpc("ingest_status", { p_device: deviceId, p_status: status })) as StatusReply;
    },
    async ingestAlert(deviceId, alert) {
      check(await db.rpc("ingest_alert", { p_device: deviceId, p_type: alert.type, p_detail: alert.detail }));
    },
    async config(deviceId) {
      return check(await db.rpc("device_config", { p_device: deviceId })) as Record<string, unknown> | null;
    },
    async cards(deviceId) {
      return check(await db.rpc("device_cards", { p_device: deviceId })) as Record<string, unknown> | null;
    },
  };
}

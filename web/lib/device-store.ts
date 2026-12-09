// Everything the device API needs from the database, behind one interface.
// Production: Supabase RPCs with the service-role key. Tests: the same SQL
// functions running in PGlite (tests/pglite.ts).
import type { AlertBody, EventsBody, LockBody, StatusBody, TapBody } from "./schemas";

export interface StatusReply {
  config_version: number;
  cards_version: number;
  time: number;
}

export interface DeviceStore {
  auth(deviceId: string, keyHash: string): Promise<boolean>;
  ingestEvents(deviceId: string, events: EventsBody["events"]): Promise<number>;
  ingestLock(deviceId: string, events: LockBody["events"]): Promise<number>;
  ingestTap(deviceId: string, tap: Omit<TapBody, "device_id">): Promise<void>;
  ingestStatus(deviceId: string, status: Omit<StatusBody, "device_id">): Promise<StatusReply>;
  ingestAlert(deviceId: string, alert: Omit<AlertBody, "device_id">): Promise<void>;
  config(deviceId: string): Promise<Record<string, unknown> | null>;
  cards(deviceId: string): Promise<Record<string, unknown> | null>;
}

let override: DeviceStore | null = null;

/** Tests inject a PGlite-backed store. */
export function setDeviceStore(store: DeviceStore | null) {
  override = store;
}

export async function getDeviceStore(): Promise<DeviceStore> {
  if (override) return override;
  const { supabaseDeviceStore } = await import("./device-store-supabase");
  return supabaseDeviceStore();
}

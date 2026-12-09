// Request schemas for the device API (docs/PROTOCOL.md, "HTTP API").
// Field names match what the vision node sends (firmware/vision-node/lib/vnlogic).
import { z } from "zod";

export const deviceId = z.string().regex(/^[A-Za-z0-9_-]{1,32}$/);
const seq = z.number().int().positive();
const unixTs = z.number().int().nonnegative(); // 0 = clock not set yet
const uid = z.string().regex(/^(-|[0-9A-Fa-f]{4,20})$/);
const cls = z.string().min(1).max(12);

export const eventSchema = z.object({
  seq,
  ts: unixTs,
  uid,
  fomo_class: cls,
  conf: z.number().min(0).max(1),
  objects: z.number().int().min(0).max(1000),
  inductive: z.boolean(),
  final_class: z.enum(["plastic", "paper", "metal", "unknown"]),
  compartment: z.number().int().min(0).max(4),
});

export const MAX_BATCH = 20;

export const eventsBody = z.object({
  device_id: deviceId,
  events: z.array(eventSchema).min(1).max(MAX_BATCH),
});

export const lockBody = z.object({
  device_id: deviceId,
  events: z
    .array(z.object({ seq, ts: unixTs, uid, action: z.enum(["UNLOCK", "DENIED"]) }))
    .min(1)
    .max(MAX_BATCH),
});

export const tapBody = z.object({
  device_id: deviceId,
  seq,
  ts: unixTs,
  uid: z.string().regex(/^[0-9A-Fa-f]{4,20}$/),
});

const pct = z.number().int().min(0).max(100);
export const statusBody = z.object({
  device_id: deviceId,
  fill: z.tuple([pct, pct, pct, pct]),
  batt_v: z.number().min(0).max(30),
  load_ma: z.number(),
  solar_ma: z.number(),
  rssi: z.number().int().min(-150).max(0),
  fw: z.string().max(48),
  model: z.string().max(48),
  backlog: z.number().int().min(0),
});

export const alertBody = z.object({
  device_id: deviceId,
  type: z.enum(["BIN_FULL", "LOW_BATT", "FAULT", "CLEAR"]),
  detail: z.string().max(48).default(""),
});

export type EventsBody = z.infer<typeof eventsBody>;
export type LockBody = z.infer<typeof lockBody>;
export type TapBody = z.infer<typeof tapBody>;
export type StatusBody = z.infer<typeof statusBody>;
export type AlertBody = z.infer<typeof alertBody>;

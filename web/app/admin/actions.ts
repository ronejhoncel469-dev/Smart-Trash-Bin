"use server";
// Admin server actions. Every action re-checks the caller is an admin
// (requireAdmin) and then uses the user's own session, so RLS applies. Only
// account creation and device-key rotation need the service role.
import { revalidatePath } from "next/cache";
import { z } from "zod";

import { requireAdmin } from "@/lib/auth";
import { getPepper, hashDeviceKey, newDeviceKey } from "@/lib/device-key";
import { studentEmail } from "@/lib/env";
import { createAdminClient } from "@/lib/supabase/admin";
import { createClient } from "@/lib/supabase/server";

export interface ActionState {
  ok?: string;
  error?: string;
  secret?: string; // shown once (new device key)
}

const ENROLL_MINUTES = 2;

function fail(e: unknown): ActionState {
  const msg = e instanceof Error ? e.message : typeof e === "object" && e && "message" in e ? String(e.message) : String(e);
  return { error: msg };
}

// ---- disposals --------------------------------------------------------------
export async function setTestLabel(form: FormData) {
  await requireAdmin();
  const id = Number(form.get("id"));
  const label = String(form.get("label") ?? "");
  const supabase = await createClient();
  await supabase
    .from("disposal_events")
    .update({ test_label: label === "" ? null : label })
    .eq("id", id);
  revalidatePath("/admin/events");
}

// ---- alerts -----------------------------------------------------------------
export async function resolveAlert(form: FormData) {
  const me = await requireAdmin();
  const supabase = await createClient();
  await supabase
    .from("alerts")
    .update({ resolved_at: new Date().toISOString(), resolved_by: me.id })
    .eq("id", Number(form.get("id")));
  revalidatePath("/admin/alerts");
}

// ---- students -----------------------------------------------------------------
const studentSchema = z.object({
  full_name: z.string().trim().min(2).max(120),
  student_no: z.string().trim().regex(/^[A-Za-z0-9-]{3,20}$/, "student number: letters, digits, dashes"),
  course_year: z.string().trim().max(40).optional(),
  section: z.string().trim().max(20).optional(),
  password: z.string().min(8, "password: at least 8 characters").optional(),
});

export async function createStudent(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const parsed = studentSchema.safeParse(Object.fromEntries(form));
  if (!parsed.success) return { error: parsed.error.issues.map((i) => i.message).join("; ") };
  const s = parsed.data;
  if (!s.password) return { error: "password: at least 8 characters" };
  try {
    const admin = createAdminClient();
    const { data, error } = await admin.auth.admin.createUser({
      email: studentEmail(s.student_no),
      password: s.password,
      email_confirm: true,
    });
    if (error) throw error;
    const { error: pErr } = await admin.from("profiles").insert({
      id: data.user.id,
      role: "student",
      full_name: s.full_name,
      student_no: s.student_no,
      course_year: s.course_year || null,
      section: s.section || null,
    });
    if (pErr) {
      await admin.auth.admin.deleteUser(data.user.id);
      throw pErr;
    }
    revalidatePath("/admin/students");
    return { ok: `Created ${s.full_name} (${s.student_no}).` };
  } catch (e) {
    return fail(e);
  }
}

export async function updateStudent(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const id = String(form.get("id"));
  if (!z.uuid().safeParse(id).success) return { error: "Unknown student." };
  const parsed = studentSchema.omit({ password: true }).safeParse(Object.fromEntries(form));
  if (!parsed.success) return { error: parsed.error.issues.map((i) => i.message).join("; ") };
  const supabase = await createClient();
  // Only student accounts are edited here (the password reset below uses the
  // service role, so it must never reach an admin account).
  const { data: target } = await supabase.from("profiles").select("role").eq("id", id).maybeSingle();
  if (target?.role !== "student") return { error: "Unknown student." };
  const { error } = await supabase
    .from("profiles")
    .update({
      full_name: parsed.data.full_name,
      student_no: parsed.data.student_no,
      course_year: parsed.data.course_year || null,
      section: parsed.data.section || null,
    })
    .eq("id", id);
  if (error) return fail(error);
  const password = String(form.get("password") ?? "");
  if (password) {
    if (password.length < 8) return { error: "password: at least 8 characters" };
    const { error: pwErr } = await createAdminClient().auth.admin.updateUserById(id, { password });
    if (pwErr) return fail(pwErr);
  }
  revalidatePath(`/admin/students/${id}`);
  return { ok: "Saved." };
}

// ---- cards --------------------------------------------------------------------
export async function assignCard(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const uid = String(form.get("uid") ?? "").toUpperCase().replace(/[^0-9A-F]/g, "");
  const userId = String(form.get("user_id") ?? "");
  if (uid.length < 4) return { error: "Card UID: hex digits, e.g. 04A1B2C3" };
  const supabase = await createClient();
  const { data, error } = await supabase.rpc("assign_card", { p_uid: uid, p_user: userId });
  if (error) return fail(error);
  revalidatePath("/admin/students");
  revalidatePath(`/admin/students/${userId}`);
  return { ok: `Card ${uid} assigned.${data ? ` ${data} point(s) awarded for earlier items.` : ""}` };
}

export async function markCardLost(form: FormData) {
  await requireAdmin();
  const supabase = await createClient();
  await supabase.rpc("mark_card_lost", { p_uid: String(form.get("uid")) });
  revalidatePath(`/admin/students/${String(form.get("user_id"))}`);
}

export async function startEnroll(form: FormData) {
  await requireAdmin();
  const supabase = await createClient();
  const until = new Date(Date.now() + ENROLL_MINUTES * 60_000).toISOString();
  await supabase.from("devices").update({ enroll_mode_until: until }).eq("id", String(form.get("device_id")));
  revalidatePath("/admin/students");
}

// ---- points ---------------------------------------------------------------------
export async function recordPoints(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const kind = String(form.get("kind"));
  const amount = Number(form.get("amount"));
  const note = String(form.get("note") ?? "").trim();
  if (!Number.isInteger(amount) || amount === 0) return { error: "Enter a whole number of points." };
  const delta = kind === "REDEEMED" ? -Math.abs(amount) : amount;
  const supabase = await createClient();
  const { error } = await supabase.rpc("record_points", {
    p_user: String(form.get("user_id")),
    p_delta: delta,
    p_reason: kind,
    p_note: note || (kind === "REDEEMED" ? "cash-out" : ""),
  });
  if (error) return fail(error);
  revalidatePath("/admin/points");
  return { ok: kind === "REDEEMED" ? `Redeemed ${Math.abs(delta)} point(s) = ₱${Math.abs(delta)}.` : "Adjustment recorded." };
}

// ---- device settings ------------------------------------------------------------
const num = (min: number, max: number) => z.coerce.number().min(min).max(max);
const settingsSchema = z.object({
  min_conf: num(0, 1),
  metal_min_conf: num(0, 1),
  fomo_threshold: num(0.05, 1),
  servo_angle_1: num(0, 180),
  servo_angle_2: num(0, 180),
  servo_angle_3: num(0, 180),
  servo_angle_4: num(0, 180),
  servo_home: num(0, 180),
  flap_level: num(0, 180),
  flap_tilt: num(10, 90),
  empty_depth_1: num(5, 300),
  empty_depth_2: num(5, 300),
  empty_depth_3: num(5, 300),
  empty_depth_4: num(5, 300),
  full_pct: num(50, 100),
  clear_pct: num(0, 49),
  low_batt_v: num(9, 15),
  crit_batt_v: num(9, 15),
  session_s: num(10, 600),
  unlock_ms: num(500, 5000),
  backlight_s: num(5, 3600),
  items_per_point: num(1, 100),
  apn: z.string().trim().min(1).max(40),
  admin_sms: z.string().trim().max(200),
});

export async function saveSettings(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const deviceId = String(form.get("device_id"));
  const parsed = settingsSchema.safeParse(Object.fromEntries(form));
  if (!parsed.success) return { error: parsed.error.issues.map((i) => `${i.path.join(".")}: ${i.message}`).join("; ") };
  const s = parsed.data;
  if (s.crit_batt_v >= s.low_batt_v) return { error: "critical battery voltage must be below the low-battery voltage" };
  const sms = s.admin_sms
    .split(/[\s,;]+/)
    .map((n) => n.trim())
    .filter(Boolean);
  if (sms.some((n) => !/^\+?\d{10,15}$/.test(n))) return { error: "SMS numbers: digits only, e.g. +639171234567" };

  const config = {
    min_conf: s.min_conf,
    metal_min_conf: s.metal_min_conf,
    fomo_threshold: s.fomo_threshold,
    servo_angles: [s.servo_angle_1, s.servo_angle_2, s.servo_angle_3, s.servo_angle_4],
    servo_home: s.servo_home,
    flap_level: s.flap_level,
    flap_tilt: s.flap_tilt,
    empty_depths: [s.empty_depth_1, s.empty_depth_2, s.empty_depth_3, s.empty_depth_4],
    full_pct: s.full_pct,
    clear_pct: s.clear_pct,
    low_batt_v: s.low_batt_v,
    crit_batt_v: s.crit_batt_v,
    session_s: s.session_s,
    unlock_ms: s.unlock_ms,
    backlight_s: s.backlight_s,
    items_per_point: s.items_per_point,
    collect_mode: form.get("collect_mode") === "on",
    apn: s.apn,
    admin_sms: sms,
  };
  const supabase = await createClient();
  const { error } = await supabase.from("devices").update({ config }).eq("id", deviceId);
  if (error) return fail(error);
  revalidatePath("/admin/settings");
  return { ok: "Saved. The bin picks it up at its next status upload (≤ 5 min)." };
}

export async function rotateDeviceKey(_prev: ActionState, form: FormData): Promise<ActionState> {
  await requireAdmin();
  const deviceId = String(form.get("device_id"));
  if (form.get("confirm") !== "ROTATE") return { error: 'Type ROTATE to confirm: the bin stops uploading until you enter the new key on it.' };
  try {
    const key = newDeviceKey();
    const { error } = await createAdminClient()
      .from("devices")
      .update({ api_key_hash: hashDeviceKey(key, getPepper()) })
      .eq("id", deviceId);
    if (error) throw error;
    return { ok: "New key created. Copy it now: it is not stored and cannot be shown again.", secret: key };
  } catch (e) {
    return fail(e);
  }
}

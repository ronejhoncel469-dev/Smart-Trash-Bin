import type { Metadata } from "next";

import { ActionForm } from "@/components/action-form";
import { Card, inputCls } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";

import { rotateDeviceKey, saveSettings } from "../actions";

export const metadata: Metadata = { title: "Settings" };
export const dynamic = "force-dynamic";

type Cfg = Record<string, unknown>;

function Field({ name, label, value, step = "any", hint }: { name: string; label: string; value: unknown; step?: string; hint?: string }) {
  return (
    <label className="text-sm">
      {label}
      <input name={name} type="number" step={step} defaultValue={String(value ?? "")} required className={`${inputCls} block w-full`} />
      {hint && <span className="text-xs text-slate-500">{hint}</span>}
    </label>
  );
}

export default async function SettingsPage() {
  const supabase = await createClient();
  const { data: devices } = await supabase.from("devices").select("id, name, config, config_version").order("id");
  // defaults (same as public.default_device_config()) so the form always has every key
  const defaults: Cfg = {
    min_conf: 0.7, metal_min_conf: 0.6, fomo_threshold: 0.5, servo_angles: [0, 60, 120, 180], servo_home: 0,
    flap_level: 90, flap_tilt: 70, empty_depths: [40, 40, 40, 40], full_pct: 85, clear_pct: 20, low_batt_v: 12.3,
    crit_batt_v: 11.8, session_s: 60, unlock_ms: 5000, backlight_s: 30, items_per_point: 5, collect_mode: false,
    apn: "internet", admin_sms: [],
  };

  return (
    <>
      <h1 className="text-xl font-bold">Device settings</h1>
      {(devices ?? []).map((d) => {
        const c: Cfg = { ...defaults, ...(d.config as Cfg) };
        const angles = c.servo_angles as number[];
        const depths = c.empty_depths as number[];
        return (
          <div key={d.id} className="space-y-4">
            <Card title={`${d.name} (${d.id}) · config v${d.config_version}`}>
              <ActionForm action={saveSettings} className="space-y-4">
                <input type="hidden" name="device_id" value={d.id} />
                <fieldset className="grid gap-3 sm:grid-cols-3">
                  <legend className="mb-1 font-medium">Classification</legend>
                  <Field name="min_conf" label="Plastic/paper min confidence" value={c.min_conf} hint="0–1, default 0.70" />
                  <Field name="metal_min_conf" label="Metal min confidence" value={c.metal_min_conf} hint="0–1, default 0.60" />
                  <Field name="fomo_threshold" label="FOMO box threshold" value={c.fomo_threshold} hint="default 0.5" />
                </fieldset>
                <fieldset className="grid gap-3 sm:grid-cols-4">
                  <legend className="mb-1 font-medium">Servos (degrees)</legend>
                  {["Plastic", "Paper", "Metal", "Unknown"].map((n, i) => (
                    <Field key={n} name={`servo_angle_${i + 1}`} label={`${n} angle`} value={angles[i]} step="1" />
                  ))}
                  <Field name="servo_home" label="Home" value={c.servo_home} step="1" />
                  <Field name="flap_level" label="Flap level" value={c.flap_level} step="1" />
                  <Field name="flap_tilt" label="Flap tilt" value={c.flap_tilt} step="1" hint="10–90" />
                </fieldset>
                <fieldset className="grid gap-3 sm:grid-cols-4">
                  <legend className="mb-1 font-medium">Fill levels</legend>
                  {["Plastic", "Paper", "Metal", "Unknown"].map((n, i) => (
                    <Field key={n} name={`empty_depth_${i + 1}`} label={`${n} empty depth (cm)`} value={depths[i]} />
                  ))}
                  <Field name="full_pct" label="Full at (%)" value={c.full_pct} step="1" />
                  <Field name="clear_pct" label="Clear below (%)" value={c.clear_pct} step="1" />
                </fieldset>
                <fieldset className="grid gap-3 sm:grid-cols-4">
                  <legend className="mb-1 font-medium">Power, session, lock</legend>
                  <Field name="low_batt_v" label="Low battery (V)" value={c.low_batt_v} />
                  <Field name="crit_batt_v" label="Critical battery (V)" value={c.crit_batt_v} />
                  <Field name="session_s" label="Session (s)" value={c.session_s} step="1" />
                  <Field name="unlock_ms" label="Unlock time (ms, max 5000)" value={c.unlock_ms} step="100" />
                  <Field name="backlight_s" label="LCD backlight (s)" value={c.backlight_s} step="1" />
                  <Field name="items_per_point" label="Items per point (LCD)" value={c.items_per_point} step="1" />
                </fieldset>
                <fieldset className="grid gap-3 sm:grid-cols-3">
                  <legend className="mb-1 font-medium">Network and alerts</legend>
                  <label className="text-sm">
                    APN
                    <input name="apn" defaultValue={String(c.apn)} required className={`${inputCls} block w-full`} />
                  </label>
                  <label className="text-sm sm:col-span-2">
                    Admin SMS numbers (comma separated)
                    <input
                      name="admin_sms"
                      defaultValue={(c.admin_sms as string[]).join(", ")}
                      placeholder="+639171234567"
                      className={`${inputCls} block w-full`}
                    />
                  </label>
                  <label className="flex items-center gap-2 text-sm">
                    <input type="checkbox" name="collect_mode" defaultChecked={Boolean(c.collect_mode)} />
                    Collect mode (save every photo to the SD card for the dataset)
                  </label>
                </fieldset>
              </ActionForm>
            </Card>
            <Card title="Rotate device key">
              <p className="mb-2 text-sm text-slate-600">
                Creates a new key and stops the old one. Enter the new key on the bin over USB:{" "}
                <code className="rounded bg-slate-100 px-1">set key &lt;new key&gt;</code> then{" "}
                <code className="rounded bg-slate-100 px-1">reboot</code>.
              </p>
              <ActionForm action={rotateDeviceKey} className="flex flex-wrap items-center gap-2" submit="Rotate key">
                <input type="hidden" name="device_id" value={d.id} />
                <input name="confirm" placeholder="Type ROTATE" className={inputCls} aria-label="confirm" />
              </ActionForm>
            </Card>
          </div>
        );
      })}
    </>
  );
}

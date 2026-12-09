import "server-only";

// Service-role client: bypasses RLS. Used ONLY by the device API and by
// admin server actions after the caller was verified as an admin.
import { createClient } from "@supabase/supabase-js";

import { SUPABASE_URL } from "../env";

export function createAdminClient() {
  const key = process.env.SUPABASE_SERVICE_ROLE_KEY;
  if (!SUPABASE_URL || !key) throw new Error("NEXT_PUBLIC_SUPABASE_URL / SUPABASE_SERVICE_ROLE_KEY not set");
  return createClient(SUPABASE_URL, key, { auth: { persistSession: false, autoRefreshToken: false } });
}

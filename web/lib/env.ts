// Public env (safe in the browser). Server-only secrets are read where used.
export const SUPABASE_URL = process.env.NEXT_PUBLIC_SUPABASE_URL ?? "";
export const SUPABASE_ANON_KEY = process.env.NEXT_PUBLIC_SUPABASE_ANON_KEY ?? "";

/** Student number -> the internal e-mail Supabase Auth uses. */
export function studentEmail(studentNo: string): string {
  return `${studentNo.trim().toLowerCase()}@students.smartbin.local`;
}

/** Admins type an e-mail; students type their student number. */
export function loginEmail(id: string): string {
  return id.includes("@") ? id.trim().toLowerCase() : studentEmail(id);
}

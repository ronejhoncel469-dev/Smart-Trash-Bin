import "server-only";

import { redirect } from "next/navigation";

import { createClient } from "./supabase/server";

export type Role = "admin" | "student";
export interface Me {
  id: string;
  role: Role;
  full_name: string;
  student_no: string | null;
  course_year: string | null;
  section: string | null;
}

/** Current user + profile, or null. */
export async function getMe(): Promise<Me | null> {
  const supabase = await createClient();
  const { data } = await supabase.auth.getClaims();
  const id = data?.claims?.sub as string | undefined;
  if (!id) return null;
  const { data: p } = await supabase
    .from("profiles")
    .select("id, role, full_name, student_no, course_year, section")
    .eq("id", id)
    .maybeSingle();
  return (p as Me | null) ?? null;
}

export async function requireAdmin(): Promise<Me> {
  const me = await getMe();
  if (!me) redirect("/login");
  if (me.role !== "admin") redirect("/me");
  return me;
}

export async function requireUser(): Promise<Me> {
  const me = await getMe();
  if (!me) redirect("/login");
  return me;
}

"use server";

import { redirect } from "next/navigation";

import { loginEmail } from "@/lib/env";
import { createClient } from "@/lib/supabase/server";

export interface LoginState {
  error?: string;
}

export async function signIn(_prev: LoginState, form: FormData): Promise<LoginState> {
  const id = String(form.get("id") ?? "").trim();
  const password = String(form.get("password") ?? "");
  const next = String(form.get("next") ?? "");
  if (!id || !password) return { error: "Enter your student number (or admin e-mail) and password." };
  const supabase = await createClient();
  const { error } = await supabase.auth.signInWithPassword({ email: loginEmail(id), password });
  if (error) return { error: "Wrong student number / e-mail or password." };
  redirect(next.startsWith("/") && !next.startsWith("//") ? next : "/");
}

export async function signOut() {
  const supabase = await createClient();
  await supabase.auth.signOut();
  redirect("/login");
}

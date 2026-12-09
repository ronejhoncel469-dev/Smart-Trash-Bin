// Next.js 16 "proxy" (formerly middleware): refreshes the Supabase session and
// protects /admin/* (admins only) and /me/* (signed-in users).
import type { NextRequest } from "next/server";

import { updateSession } from "@/lib/supabase/proxy";

export async function proxy(request: NextRequest) {
  return updateSession(request);
}

export const config = {
  // Not for the device API, static files or images.
  matcher: ["/((?!api/|_next/static|_next/image|favicon.ico|.*\.(?:svg|png|jpg|jpeg|gif|webp)$).*)"],
};

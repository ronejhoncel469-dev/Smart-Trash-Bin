// Time helpers for server components (kept out of render bodies: request-time
// values, computed once per request).
const MANILA_OFFSET_MS = 8 * 3600_000; // Asia/Manila is UTC+8 all year (no DST)

/** ISO timestamp `ms` milliseconds before now. */
export function isoAgo(ms: number): string {
  return new Date(Date.now() - ms).toISOString();
}

/** ISO timestamp of today's 00:00 in Asia/Manila (servers run in UTC). */
export function startOfTodayManila(now = Date.now()): string {
  const local = now + MANILA_OFFSET_MS;
  return new Date(local - (local % 86400_000) - MANILA_OFFSET_MS).toISOString();
}

/** True if the ISO timestamp is in the future. */
export function isFuture(iso: string | null | undefined): boolean {
  return !!iso && new Date(iso).getTime() > Date.now();
}

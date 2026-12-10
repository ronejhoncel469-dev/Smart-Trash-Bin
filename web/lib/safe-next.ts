// Where to go after signing in: only a path on this site. Anything else
// ("//host", "/\host", absolute URLs, control characters) falls back to "/",
// so a crafted login link cannot bounce a user to another site.
export function safeNext(next: string): string {
  if (!next.startsWith("/") || next.startsWith("//") || /[\\\u0000-\u001f\u007f]/.test(next)) return "/";
  const base = "http://same.invalid";
  try {
    const url = new URL(next, base);
    if (url.origin !== base) return "/";
    return url.pathname + url.search + url.hash;
  } catch {
    return "/";
  }
}

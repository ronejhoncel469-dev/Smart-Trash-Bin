// Runs every supabase/tests/NN_*.sql file against a fresh database. Each file
// raises an exception on the first failed check (see 00_helpers.sql).
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

import { describe, expect, it } from "vitest";

import { freshDb, SUPABASE_DIR } from "./pglite";

const testsDir = join(SUPABASE_DIR, "tests");
const helpers = readFileSync(join(testsDir, "00_helpers.sql"), "utf8");
const files = readdirSync(testsDir)
  .filter((f) => /^\d\d_.+\.sql$/.test(f) && f !== "00_helpers.sql")
  .sort();

describe("database (supabase/tests)", () => {
  it("migrations + seed apply cleanly", async () => {
    const db = await freshDb();
    const r = await db.query<{ n: number }>("select count(*)::int as n from public.profiles");
    expect(r.rows[0].n).toBe(6);
  });

  it("a failed check really fails (guards the harness)", async () => {
    const db = await freshDb();
    await db.exec(helpers);
    await expect(db.exec("do $$ begin perform pg_temp.check(1 = 2, 'boom'); end $$;")).rejects.toThrow(/FAILED: boom/);
    // RLS is really enforced for the authenticated role (logins are transaction-local,
    // so the check runs in the same block, exactly like the test files do)
    await db.exec(`do $$ begin
      perform pg_temp.login('00000000-0000-4000-8000-000000000101');
      perform pg_temp.check((select count(*) from public.profiles) = 1, 'rls');
    end $$;`);
    await expect(
      db.exec(`do $$ begin
        perform pg_temp.login('00000000-0000-4000-8000-000000000101');
        perform pg_temp.check((select count(*) from public.profiles) = 6, 'sees all');
      end $$;`),
    ).rejects.toThrow(/FAILED: sees all/);
  });

  for (const f of files) {
    it(f, async () => {
      const db = await freshDb();
      await db.exec(helpers);
      await db.exec(readFileSync(join(testsDir, f), "utf8"));
    });
  }
});

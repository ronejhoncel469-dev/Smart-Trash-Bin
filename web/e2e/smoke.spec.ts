import { expect, test } from "@playwright/test";

test("login page renders", async ({ page }) => {
  await page.goto("/login");
  await expect(page.getByRole("heading", { name: "Smart Waste Bin" })).toBeVisible();
  await expect(page.getByLabel("Password")).toBeVisible();
});

test("guide is public", async ({ page }) => {
  await page.goto("/guide");
  await expect(page.getByRole("heading", { name: "How to sort" })).toBeVisible();
});

test("admin and student pages require sign-in", async ({ page }) => {
  for (const path of ["/admin", "/admin/reports", "/me"]) {
    await page.goto(path);
    await expect(page).toHaveURL(/\/login/);
  }
});

test("device API rejects requests without a key", async ({ request }) => {
  const r = await request.post("/api/ingest/events", { data: { device_id: "BIN-001", events: [] } });
  expect([400, 401]).toContain(r.status());
});

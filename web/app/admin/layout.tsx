import { Nav, btnGhost } from "@/components/ui";
import { requireAdmin } from "@/lib/auth";

import { signOut } from "../actions";

const LINKS = [
  { href: "/admin", label: "Dashboard" },
  { href: "/admin/events", label: "Disposals" },
  { href: "/admin/alerts", label: "Alerts" },
  { href: "/admin/students", label: "Students" },
  { href: "/admin/points", label: "Points" },
  { href: "/admin/locks", label: "Lock log" },
  { href: "/admin/reports", label: "Reports" },
  { href: "/admin/settings", label: "Settings" },
];

export default async function AdminLayout({ children }: { children: React.ReactNode }) {
  await requireAdmin();
  return (
    <>
      <Nav
        links={LINKS}
        right={
          <form action={signOut}>
            <button className={btnGhost}>Sign out</button>
          </form>
        }
      />
      <main className="mx-auto max-w-6xl space-y-4 px-3 py-4">{children}</main>
    </>
  );
}

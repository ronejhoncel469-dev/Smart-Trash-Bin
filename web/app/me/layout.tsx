import { Nav, btnGhost } from "@/components/ui";
import { requireUser } from "@/lib/auth";

import { signOut } from "../actions";

export default async function StudentLayout({ children }: { children: React.ReactNode }) {
  const me = await requireUser();
  const links = [
    { href: "/me", label: "My points" },
    { href: "/me/history", label: "History" },
    { href: "/me/leaderboard", label: "Leaderboard" },
    { href: "/guide", label: "How to sort" },
    ...(me.role === "admin" ? [{ href: "/admin", label: "Admin" }] : []),
  ];
  return (
    <>
      <Nav
        links={links}
        right={
          <form action={signOut}>
            <button className={btnGhost}>Sign out</button>
          </form>
        }
      />
      <main className="mx-auto max-w-3xl space-y-4 px-3 py-4">{children}</main>
    </>
  );
}

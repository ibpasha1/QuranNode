import type { Metadata } from "next";
import PageHeader from "@/components/PageHeader";
import AdminLogin from "@/components/admin/AdminLogin";
import AdminConsole from "@/components/admin/AdminConsole";
import { adminConfigured, isAdminRequest } from "@/lib/admin";

export const metadata: Metadata = {
  title: "Build console — PalmQuran",
  robots: { index: false, follow: false },
};

// Auth depends on a per-request cookie and runtime env — never prerender.
export const dynamic = "force-dynamic";

export default async function AdminPage() {
  const configured = adminConfigured();
  const authed = configured && (await isAdminRequest());

  return (
    <>
      <PageHeader />
      <main className="min-h-[70vh] bg-paper text-ink">
        {!configured ? (
          <div className="mx-auto max-w-lg px-5 py-24 text-center">
            <h1 className="display text-2xl font-semibold text-ink">Admin isn’t configured yet</h1>
            <p className="mt-3 text-sm text-ink/60">
              Set an <code className="font-mono text-ink">ADMIN_PASSWORD</code> environment
              variable (and restart) to enable the build console.
            </p>
          </div>
        ) : authed ? (
          <AdminConsole />
        ) : (
          <AdminLogin />
        )}
      </main>
    </>
  );
}

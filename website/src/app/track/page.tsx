import type { Metadata } from "next";
import PageHeader from "@/components/PageHeader";
import Footer from "@/components/Footer";
import TrackClient from "@/components/track/TrackClient";

export const metadata: Metadata = {
  title: "Track your order — PalmQuran",
  description:
    "Follow your hand-built PalmQuran through every stage — from reserved, through production and QA, to delivered.",
};

export default async function TrackPage({
  searchParams,
}: {
  searchParams: Promise<{ order?: string }>;
}) {
  const sp = await searchParams;

  return (
    <>
      <PageHeader />
      <main className="bg-paper text-ink">
        <section className="relative overflow-hidden bg-paper">
          <div className="pointer-events-none absolute inset-0 dot-grid opacity-50" />
          <div className="relative mx-auto max-w-7xl px-5 pb-6 pt-28 text-center sm:px-8 sm:pt-32">
            <p className="mb-4 text-sm font-semibold text-moss">Built to order</p>
            <h1 className="display text-5xl font-bold text-ink sm:text-6xl">Track your order</h1>
            <p className="mx-auto mt-5 max-w-md text-lg text-ink-soft">
              Enter your order number and email to see exactly where your unit is in the build.
            </p>
          </div>
        </section>

        <section className="mx-auto max-w-6xl px-5 py-14 sm:px-8 sm:py-20">
          <TrackClient initialOrder={sp.order ?? ""} />
        </section>
      </main>
      <Footer />
    </>
  );
}

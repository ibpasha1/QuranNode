"use client";

import { useState, type FormEvent } from "react";

export default function Newsletter() {
  const [email, setEmail] = useState("");
  const [status, setStatus] = useState<"idle" | "done" | "error">("idle");

  const onSubmit = (e: FormEvent) => {
    e.preventDefault();
    const ok = /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email);
    if (!ok) {
      setStatus("error");
      return;
    }
    // No backend yet — this is a waitlist stub. Wire to an API route later.
    setStatus("done");
    setEmail("");
  };

  return (
    <section id="reserve" className="relative overflow-hidden bg-ink text-white">
      <div className="pointer-events-none absolute inset-0 dot-grid opacity-40" />
      <div className="pointer-events-none absolute right-0 top-0 h-96 w-96 teal-glow" />
      <div className="relative mx-auto max-w-3xl px-5 py-24 text-center sm:px-8 sm:py-32">
        <p className="mb-4 text-xs uppercase tracking-[0.28em] text-teal-bright">
          Be first in line
        </p>
        <h2 className="font-serif text-4xl leading-tight sm:text-5xl">
          Reserve your PalmQuran
        </h2>
        <p className="mx-auto mt-4 max-w-lg text-white/60">
          Join the waitlist to hear when the next batch ships, get early-bird
          pricing, and follow the build.
        </p>

        {status === "done" ? (
          <div className="mx-auto mt-10 max-w-md rounded-2xl border border-teal/40 bg-teal/10 px-6 py-5 text-teal-bright">
            جزاك الله خيرًا — you&apos;re on the list. We&apos;ll be in touch.
          </div>
        ) : (
          <form
            onSubmit={onSubmit}
            className="mx-auto mt-10 flex max-w-md flex-col gap-3 sm:flex-row"
            noValidate
          >
            <input
              type="email"
              inputMode="email"
              value={email}
              onChange={(e) => {
                setEmail(e.target.value);
                if (status === "error") setStatus("idle");
              }}
              placeholder="you@example.com"
              aria-label="Email address"
              className={`flex-1 rounded-full border bg-white/5 px-5 py-3 text-sm text-white placeholder-white/40 outline-none transition-colors focus:border-teal ${
                status === "error" ? "border-red-400/70" : "border-white/15"
              }`}
            />
            <button
              type="submit"
              className="rounded-full bg-teal px-7 py-3 text-sm font-medium text-white transition-all hover:bg-teal-bright hover:shadow-[0_0_26px_rgba(35,201,192,0.4)]"
            >
              Join the waitlist
            </button>
          </form>
        )}
        {status === "error" && (
          <p className="mt-3 text-sm text-red-300">
            Please enter a valid email address.
          </p>
        )}
        <p className="mt-6 text-xs text-white/40">
          No spam. Just occasional updates about the device.
        </p>
      </div>
    </section>
  );
}

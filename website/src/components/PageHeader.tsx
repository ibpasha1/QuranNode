import Link from "next/link";

const LINKS = [
  { label: "The device", href: "/#overview" },
  { label: "Features", href: "/#features" },
  { label: "Track order", href: "/track" },
];

export default function PageHeader() {
  return (
    <header className="sticky top-0 z-50 border-b border-line bg-paper/90 text-ink backdrop-blur-md">
      <nav className="mx-auto flex max-w-7xl items-center justify-between px-5 py-4 sm:px-8">
        <Link href="/" className="flex items-center gap-2.5">
          <span className="grid h-9 w-9 place-items-center rounded-lg bg-ink text-paper">
            <span className="arabic text-xl leading-none">ق</span>
          </span>
          <span className="display text-[17px] font-bold tracking-tight text-ink">
            PalmQuran
          </span>
        </Link>

        <div className="flex items-center gap-5 sm:gap-7">
          {LINKS.map((l) => (
            <Link
              key={l.href}
              href={l.href}
              className="hidden text-sm font-medium text-ink-soft transition-colors hover:text-ink sm:inline"
            >
              {l.label}
            </Link>
          ))}
          <Link
            href="/preorder"
            className="rounded-full bg-ink px-5 py-2.5 text-sm font-semibold text-paper transition-colors hover:bg-moss"
          >
            Pre-order
          </Link>
        </div>
      </nav>
    </header>
  );
}

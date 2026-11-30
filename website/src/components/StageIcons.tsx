import type { SVGProps } from "react";

const base = {
  fill: "none",
  stroke: "currentColor",
  strokeWidth: 1.6,
  strokeLinecap: "round" as const,
  strokeLinejoin: "round" as const,
  viewBox: "0 0 24 24",
};

type P = SVGProps<SVGSVGElement>;

function Check(p: P) {
  return (
    <svg {...base} {...p}>
      <path d="m5 12.5 4.5 4.5L19 7" />
    </svg>
  );
}

function Parts(p: P) {
  return (
    <svg {...base} {...p}>
      <rect x="3.5" y="3.5" width="7" height="7" rx="1" />
      <rect x="13.5" y="3.5" width="7" height="7" rx="1" />
      <rect x="3.5" y="13.5" width="7" height="7" rx="1" />
      <path d="M14 17h6M17 14v6" />
    </svg>
  );
}

function Solder(p: P) {
  return (
    <svg {...base} {...p}>
      <rect x="3" y="7" width="18" height="11" rx="1.5" />
      <path d="M7 7V4M12 7V4M17 7V4M7 18v2M12 18v2M17 18v2" />
      <circle cx="12" cy="12.5" r="1.6" />
    </svg>
  );
}

function Shield(p: P) {
  return (
    <svg {...base} {...p}>
      <path d="M12 3 5 6v5c0 4.4 3 7.6 7 9 4-1.4 7-4.6 7-9V6l-7-3Z" />
      <path d="m9 12 2 2 4-4.5" />
    </svg>
  );
}

function Truck(p: P) {
  return (
    <svg {...base} {...p}>
      <path d="M2.5 6.5h11v9h-11z" />
      <path d="M13.5 9.5h4l3 3v3h-7z" />
      <circle cx="6.5" cy="17.5" r="1.8" />
      <circle cx="17" cy="17.5" r="1.8" />
    </svg>
  );
}

function Home(p: P) {
  return (
    <svg {...base} {...p}>
      <path d="m3.5 11 8.5-7 8.5 7" />
      <path d="M6 9.5V20h12V9.5" />
      <path d="M10.5 20v-5h3v5" />
    </svg>
  );
}

export const STAGE_ICONS: Record<string, (p: P) => React.ReactElement> = {
  check: Check,
  parts: Parts,
  solder: Solder,
  shield: Shield,
  truck: Truck,
  home: Home,
};

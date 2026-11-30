import type { SVGProps } from "react";

type IconProps = SVGProps<SVGSVGElement>;

const base = {
  fill: "none",
  stroke: "currentColor",
  strokeWidth: 1.5,
  strokeLinecap: "round" as const,
  strokeLinejoin: "round" as const,
  viewBox: "0 0 24 24",
};

export function BookIcon(p: IconProps) {
  return (
    <svg {...base} {...p}>
      <path d="M12 6c-1.6-1-3.6-1.5-5.5-1.5S3.5 5 3 5.5v13c.5-.5 2.6-1 4.5-1s3.9.5 4.5 1.5" />
      <path d="M12 6c1.6-1 3.6-1.5 5.5-1.5S20.5 5 21 5.5v13c-.5-.5-2.6-1-4.5-1s-3.9.5-4.5 1.5" />
      <path d="M12 6v13" />
    </svg>
  );
}

export function BookmarkIcon(p: IconProps) {
  return (
    <svg {...base} {...p}>
      <path d="M6 4h12v16l-6-4-6 4V4Z" />
    </svg>
  );
}

export function CapIcon(p: IconProps) {
  return (
    <svg {...base} {...p}>
      <path d="M12 5 2 9l10 4 10-4-10-4Z" />
      <path d="M6 11v4c0 1.1 2.7 2.5 6 2.5s6-1.4 6-2.5v-4" />
      <path d="M22 9v4" />
    </svg>
  );
}

export function SlidersIcon(p: IconProps) {
  return (
    <svg {...base} {...p}>
      <path d="M4 8h9M17 8h3M4 16h3M11 16h9" />
      <circle cx="15" cy="8" r="2" />
      <circle cx="9" cy="16" r="2" />
    </svg>
  );
}

export function DeviceIcon(p: IconProps) {
  return (
    <svg {...base} {...p}>
      <rect x="7" y="3" width="10" height="18" rx="2" />
      <path d="M11 6h2" />
      <circle cx="12" cy="17.5" r="1" />
    </svg>
  );
}

export const BULLET_ICONS: Record<string, (p: IconProps) => React.ReactElement> = {
  book: BookIcon,
  bookmark: BookmarkIcon,
  cap: CapIcon,
  sliders: SlidersIcon,
  device: DeviceIcon,
};

/* ---- Large line-art panels for the feature cards (Torso-style) ---- */

export function ArtRead(p: IconProps) {
  return (
    <svg viewBox="0 0 200 120" fill="none" stroke="currentColor" strokeWidth={1.25} {...p}>
      <rect x="20" y="18" width="160" height="84" rx="4" />
      <path d="M100 18v84" opacity="0.5" />
      {[34, 46, 58, 70, 82].map((y) => (
        <path key={`l${y}`} d={`M34 ${y}h52`} opacity="0.8" />
      ))}
      {[34, 46, 58, 70, 82].map((y) => (
        <path key={`r${y}`} d={`M114 ${y}h52`} opacity="0.8" />
      ))}
    </svg>
  );
}

export function ArtListen(p: IconProps) {
  return (
    <svg viewBox="0 0 200 120" fill="none" stroke="currentColor" strokeWidth={1.5} strokeLinecap="round" {...p}>
      {Array.from({ length: 26 }).map((_, i) => {
        const x = 14 + i * 7;
        const h = 8 + Math.abs(Math.sin(i * 0.9)) * 44;
        return <path key={i} d={`M${x} ${60 - h / 2}V${60 + h / 2}`} opacity={0.85} />;
      })}
    </svg>
  );
}

export function ArtProgress(p: IconProps) {
  return (
    <svg viewBox="0 0 200 120" fill="none" stroke="currentColor" strokeWidth={1.5} strokeLinecap="round" strokeLinejoin="round" {...p}>
      <path d="M14 96h172" opacity="0.4" />
      <path d="M14 96 62 60l34 20 40-44 36 24" />
      <circle cx="62" cy="60" r="2.5" />
      <circle cx="96" cy="80" r="2.5" />
      <circle cx="136" cy="36" r="2.5" />
      <path d="M148 96V70M164 96V52M180 96V60" opacity="0.5" />
    </svg>
  );
}

export function ArtLearn(p: IconProps) {
  return (
    <svg viewBox="0 0 200 120" fill="none" stroke="currentColor" strokeWidth={1.35} strokeLinecap="round" strokeLinejoin="round" {...p}>
      {[
        [30, 34],
        [86, 34],
        [142, 34],
        [58, 78],
        [114, 78],
      ].map(([x, y], i) => (
        <g key={i}>
          <rect x={x} y={y} width="34" height="20" rx="3" />
        </g>
      ))}
      <path d="M47 54v12M64 34 75 78M103 34 92 78M131 78 120 54M159 54l-16 24" opacity="0.4" />
    </svg>
  );
}

export const CARD_ART = {
  read: ArtRead,
  listen: ArtListen,
  progress: ArtProgress,
  learn: ArtLearn,
};

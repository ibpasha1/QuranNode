import type { NextConfig } from "next";

const nextConfig: NextConfig = {
  // better-sqlite3 is a native module — keep it external so it isn't bundled.
  serverExternalPackages: ["better-sqlite3"],
  // Self-hosted on a Raspberry Pi: serve images directly, skip the optimizer.
  images: { unoptimized: true },
};

export default nextConfig;

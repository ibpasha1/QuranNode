# PalmQuran — marketing + pre-order site.
# Built for a Raspberry Pi 5 (arm64) Docker host, but architecture-agnostic.
# syntax=docker/dockerfile:1

# ---- Builder: install deps (incl. native better-sqlite3) and build Next ----
FROM node:22-bookworm-slim AS builder
WORKDIR /app

# Toolchain for compiling native modules (better-sqlite3) if no prebuilt binary.
RUN apt-get update && apt-get install -y --no-install-recommends \
      python3 make g++ ca-certificates \
    && rm -rf /var/lib/apt/lists/*

COPY package.json package-lock.json ./
RUN npm ci

COPY . .
ENV NEXT_TELEMETRY_DISABLED=1
RUN npm run build

# ---- Runner: slim runtime, native module already compiled in builder --------
FROM node:22-bookworm-slim AS runner
WORKDIR /app

ENV NODE_ENV=production \
    NEXT_TELEMETRY_DISABLED=1 \
    PORT=3000 \
    HOSTNAME=0.0.0.0 \
    DATABASE_PATH=/data/orders.db

# Persistent store for the SQLite database (mounted as a volume at runtime).
RUN mkdir -p /data && chown node:node /data

COPY --from=builder /app/node_modules ./node_modules
COPY --from=builder /app/.next ./.next
COPY --from=builder /app/public ./public
COPY --from=builder /app/package.json ./package.json
COPY --from=builder /app/next.config.ts ./next.config.ts
COPY --from=builder /app/tsconfig.json ./tsconfig.json

USER node
VOLUME ["/data"]
EXPOSE 3000

CMD ["npm", "run", "start", "--", "-H", "0.0.0.0", "-p", "3000"]

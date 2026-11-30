// Central copy + data for the PalmQuran landing page.

export const NAV_LINKS = [
  { label: "Overview", href: "#overview" },
  { label: "Features", href: "#features" },
  { label: "Specs", href: "#specs" },
  { label: "Track order", href: "/track" },
];

export const BULLETS = [
  {
    title: "Complete Qur'an",
    body: "Beautiful, crisp Uthmani script — all 114 surahs, offline.",
    icon: "book",
  },
  {
    title: "Bookmarks & Progress",
    body: "Pick up exactly where you left off, every time.",
    icon: "bookmark",
  },
  {
    title: "Learn & Practice",
    body: "Memorization drills and word meanings build your connection.",
    icon: "cap",
  },
  {
    title: "Simple & Focused",
    body: "No feeds, no notifications. A distraction-free design.",
    icon: "sliders",
  },
  {
    title: "Truly Portable",
    body: "Your Qur'an, in your pocket, anywhere you go.",
    icon: "device",
  },
];

export const SHOWCASE = [
  {
    src: "/assets/device-arabic-1.png",
    title: "Beautiful Arabic",
    body: "Clear, crisp Uthmani text designed for comfortable reading.",
  },
  {
    src: "/assets/device-arabic-2.png",
    title: "Focused Reading",
    body: "Large, easy-to-read text for deeper concentration.",
  },
  {
    src: "/assets/device-menu.png",
    title: "Intuitive Navigation",
    body: "Everything you need, nothing you don't.",
  },
];

export type FeatureCard = {
  eyebrow: string;
  title: string;
  body: string;
  art: "read" | "listen" | "progress" | "learn";
};

export const FEATURE_CARDS: FeatureCard[] = [
  {
    eyebrow: "Read",
    title: "The whole Qur'an, distraction-free",
    body: "A calm reading surface with page-accurate mushaf layout. No apps competing for your attention — just the words.",
    art: "read",
  },
  {
    eyebrow: "Listen",
    title: "Recitation that guides you",
    body: "Word-by-word audio with synced highlighting. Follow along with renowned reciters and let the ayah lead your eye.",
    art: "listen",
  },
  {
    eyebrow: "Progress",
    title: "Track every khatm",
    body: "Set a finish-by date and the device paces you. Watch your reading coverage grow, page by page.",
    art: "progress",
  },
  {
    eyebrow: "Learn",
    title: "Memorize and understand",
    body: "Sabaq / sabqi / manzil hifz drills and a word-meaning game turn spare minutes into steady growth.",
    art: "learn",
  },
];

export const SPECS: { group: string; items: { k: string; v: string }[] }[] = [
  {
    group: "Display",
    items: [
      { k: "Screen", v: "3.5\" IPS colour LCD" },
      { k: "Controller", v: "ST7796S, 40 MHz SPI" },
      { k: "Text", v: "Offline-baked Uthmani glyph packs" },
    ],
  },
  {
    group: "Audio",
    items: [
      { k: "Output", v: "Built-in speaker + 3.5 mm" },
      { k: "Recitation", v: "Word-synced highlighting" },
      { k: "Codec", v: "I2S DAC with amp gating" },
    ],
  },
  {
    group: "Platform",
    items: [
      { k: "Processor", v: "ESP32 (WROOM-1U)" },
      { k: "Storage", v: "microSD — full mushaf + audio" },
      { k: "Connectivity", v: "Wi-Fi provisioning + OTA updates" },
    ],
  },
  {
    group: "Physical",
    items: [
      { k: "Form", v: "Slim portrait, one-hand hold" },
      { k: "Enclosure", v: "3D-printed snap-fit clamshell" },
      { k: "Power", v: "USB-C, rechargeable" },
    ],
  },
];

export const TESTIMONIALS = [
  {
    quote: "It goes where my phone shouldn't. I read on the train without ever getting pulled into anything else.",
    name: "A daily reciter",
    detail: "Commuter",
  },
  {
    quote: "My son does his sabaq on it every morning. No games, no apps — just the Qur'an and his progress.",
    name: "A hifz parent",
    detail: "Homeschooling family",
  },
  {
    quote: "The word meanings game finally made the Arabic stick for me. Small steps, every day.",
    name: "A new student",
    detail: "Learning tajweed",
  },
  {
    quote: "The finish-by-date goal kept me honest through Ramadan. I completed my first khatm on it.",
    name: "A Ramadan reader",
    detail: "First khatm",
  },
  {
    quote: "Beautiful, clear text and a battery that lasts. It feels like a mus'haf, not a gadget.",
    name: "A masjid regular",
    detail: "After 'Isha",
  },
];

export const CLOSING_STATS = [
  { value: "114", label: "Surahs, fully offline" },
  { value: "6,236", label: "Ayat at your fingertips" },
  { value: "0", label: "Notifications, ever" },
];

import type { Metadata } from "next";
import { Inter, Space_Grotesk, Geist_Mono } from "next/font/google";
import "./globals.css";

// Body / UI text
const inter = Inter({
  variable: "--font-inter",
  subsets: ["latin"],
  display: "swap",
});

// Display / headings — modern grotesque, the bold product-site voice
const spaceGrotesk = Space_Grotesk({
  variable: "--font-display",
  subsets: ["latin"],
  weight: ["400", "500", "600", "700"],
  display: "swap",
});

// Labels, specs, order numbers
const geistMono = Geist_Mono({
  variable: "--font-geist-mono",
  subsets: ["latin"],
  display: "swap",
});

export const metadata: Metadata = {
  title: "PalmQuran — The Qur'an, always with you",
  description:
    "A distraction-free handheld device for reading, listening to, and memorizing the Qur'an. Beautiful Uthmani text, audio recitation, and progress tracking — anywhere, anytime.",
  keywords: [
    "Quran device",
    "PalmQuran",
    "Quran reader",
    "hifz",
    "Islamic gadget",
    "Quran audio",
  ],
  openGraph: {
    title: "PalmQuran — The Qur'an, always with you",
    description:
      "A distraction-free handheld device for reading, listening to, and memorizing the Qur'an.",
    type: "website",
  },
};

export default function RootLayout({ children }: LayoutProps<"/">) {
  return (
    <html
      lang="en"
      className={`${inter.variable} ${spaceGrotesk.variable} ${geistMono.variable} h-full antialiased`}
    >
      <body className="min-h-full flex flex-col bg-paper text-ink">
        {children}
      </body>
    </html>
  );
}

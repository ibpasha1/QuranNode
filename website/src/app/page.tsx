import Nav from "@/components/Nav";
import Hero from "@/components/Hero";
import Marquee from "@/components/Marquee";
import FeatureBullets from "@/components/FeatureBullets";
import DeviceGallery from "@/components/DeviceGallery";
import Showcase from "@/components/Showcase";
import FeatureCards from "@/components/FeatureCards";
import QuoteBand from "@/components/QuoteBand";
import Specs from "@/components/Specs";
import Testimonials from "@/components/Testimonials";
import PreorderCTA from "@/components/PreorderCTA";
import Footer from "@/components/Footer";

export default function Home() {
  return (
    <>
      <Nav />
      <main className="flex-1">
        <Hero />
        <Marquee />
        <FeatureBullets />
        <DeviceGallery />
        <Showcase />
        <FeatureCards />
        <QuoteBand />
        <Specs />
        <Testimonials />
        <PreorderCTA />
      </main>
      <Footer />
    </>
  );
}

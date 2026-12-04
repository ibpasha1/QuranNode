#!/usr/bin/env python3
"""Generate a KiCad netlist for the QuranNode mainboard with SKiDL, from scratch-
defined parts (no local KiCad symbol libs needed). Footprints are strings KiCad
resolves on import.

    python3 gen_netlist.py   ->  qurannode.net   (KiCad: Pcbnew -> Import Netlist)

INTEGRITY NOTE
  - CONNECTIVITY (pin-function -> net) is faithful to ../netlist.md.
  - PASSIVE pin numbers (1,2 / A,K) are correct.
  - IC PIN NUMBERS are best-effort and **MUST be checked against each datasheet /
    the verified symbol you place** -- see PINOUT-VERIFY.md. A wrong pin number wires
    a net to the wrong pad. This netlist is a verified-*connectivity* scaffold, not a
    verified board.
"""
from skidl import Part, Pin, Net, TEMPLATE, SKIDL, generate_netlist
PAS = Pin.types.PASSIVE; PWR = Pin.types.PWRIN; OUT = Pin.types.OUTPUT
BI  = Pin.types.BIDIR;   INP = Pin.types.INPUT

# ---------------------------------------------------------------- nets
n = {name: Net(name) for name in [
    "+3V3","VSYS","VBAT","VBUS","GND","USB_DP","USB_DM",
    "I2S_BCK","I2S_WS","I2S_DATA","MIC_SCK","MIC_WS","MIC_SD",
    "DISP_CS","DISP_MOSI","DISP_CLK","DISP_DC","DISP_RST","DISP_BL","LCD_LED",
    "TOUCH_SDA","TOUCH_SCL","SD_CS","SD_MOSI","SD_CLK","SD_MISO",
    "NAV_UP","NAV_DN","NAV_L","NAV_R","NAV_MID","NAV_SNS","AMP_EN",
    "OUTL","OUTR","AIN","SPK_P","SPK_N","HP_L","HP_R","HP_DET","HP_SW","SD_D1","SD_D2","DBG_TX","DBG_RX","AINN",
    "EN","IO0","CHG_CHRG","CHG_STBY","PG","VBAT_SENSE",
    "PWR_G","PWR_HOLD","HOLD_G","VBUS_ON",
]}
GND=n["GND"]; V3=n["+3V3"]; VSYS=n["VSYS"]; VBAT=n["VBAT"]; VBUS=n["VBUS"]

# ---------------------------------------------------------------- passive templates
def tmpl(name, ref, fp, pins):
    t = Part(name=name, ref_prefix=ref, dest=TEMPLATE, tool=SKIDL, footprint=fp)
    for num, pname, func in pins: t += Pin(num=num, name=pname, func=func)
    return t
R  = tmpl("R","R","Resistor_SMD:R_0402_1005Metric",[("1","1",PAS),("2","2",PAS)])
C4 = tmpl("C","C","Capacitor_SMD:C_0402_1005Metric",[("1","1",PAS),("2","2",PAS)])
C6 = tmpl("C","C","Capacitor_SMD:C_0603_1608Metric",[("1","1",PAS),("2","2",PAS)])
C8 = tmpl("C","C","Capacitor_SMD:C_0805_2012Metric",[("1","1",PAS),("2","2",PAS)])
Lp = tmpl("L","L","qurannode:MWSA0402S",[("1","1",PAS),("2","2",PAS)])  # matches C408334 land
FB = tmpl("FB","FB","Inductor_SMD:L_0603_1608Metric",[("1","1",PAS),("2","2",PAS)])
LED= tmpl("LED","D","LED_SMD:LED_0603_1608Metric",[("1","K",PAS),("2","A",PAS)])

def r(val,tag): return R(value=val,tag=tag)

# ---------------------------------------------------------------- placement hints
# build_board.py places every passive / small semi hard against the IC pad it serves
# (decoupling at the supply pin, the inductor at the switch pins, ...). Hints are
# written to placement_hints.json in the order given here = placement priority.
HINTS = []
def near(part, target, pad):
    HINTS.append((part, target, str(pad))); return part
def c(val,fp,tag):
    t={"0402":C4,"0603":C6,"0805":C8}[fp]; return t(value=val,tag=tag)

# ---------------------------------------------------------------- ICs (VERIFY pin #s)
def ic(name, ref, fp, pins, tag):
    p = Part(name=name, ref_prefix=ref, dest=TEMPLATE, tool=SKIDL, footprint=fp)
    for num, pname, func in pins: p += Pin(num=num, name=pname, func=func)
    return p(tag=tag)

# ESP32-S3-WROOM-1 -- VERIFIED pin-for-pin against KiCad's RF_Module:ESP32-S3-WROOM-1
# symbol AND JLCPCB's library part C2913202 (they agree). 14 left / 12 bottom / 14 right:
# pin 16 is IO46 and pin 40 is GND. (Until 2026-11-27 this table had a spurious GND at
# pin 16, which shifted IO46..IO1 by one pin -- every signal from there on was routed
# to the wrong GPIO, with SD_CS on a ground pin. 41 = thermal GND pad.)
esp = ic("ESP32-S3-WROOM-1","U","RF_Module:ESP32-S3-WROOM-1",[
    ("1","GND",PWR),("2","3V3",PWR),("3","EN",INP),("4","IO4",BI),("5","IO5",BI),
    ("6","IO6",BI),("7","IO7",BI),("8","IO15",BI),("9","IO16",BI),("10","IO17",BI),
    ("11","IO18",BI),("12","IO8",BI),("13","IO19",BI),("14","IO20",BI),("15","IO3",BI),
    ("16","IO46",BI),("17","IO9",BI),("18","IO10",BI),("19","IO11",BI),("20","IO12",BI),
    ("21","IO13",BI),("22","IO14",BI),("23","IO21",BI),("24","IO47",BI),("25","IO48",BI),
    ("26","IO45",BI),("27","IO0",BI),("28","IO35",BI),("29","IO36",BI),("30","IO37",BI),
    ("31","IO38",BI),("32","IO39",BI),("33","IO40",BI),("34","IO41",BI),("35","IO42",BI),
    ("36","RXD0",BI),("37","TXD0",BI),("38","IO2",BI),("39","IO1",BI),("40","GND",PWR),
    ("41","GND",PWR)], "ESP32")

def check_module_pins():
    """Fail loudly if the table above drifts from KiCad's own symbol (when installed)."""
    import glob, re, os, sys
    lib = glob.glob(os.path.expanduser("~/Applications/KiCad.app/Contents/SharedSupport/symbols/RF_Module.kicad_sym")) + \
          glob.glob("/Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols/RF_Module.kicad_sym")
    if not lib: print("  (KiCad symbols not found: ESP32 pin table NOT cross-checked)"); return
    t = open(lib[0]).read(); i = t.index('(symbol "ESP32-S3-WROOM-1"'); j = t.find('\n\t(symbol "', i + 10)
    ref = {num: {"USB_D-": "IO19", "USB_D+": "IO20"}.get(nm, nm)
           for nm, num in re.findall(r'\(pin \w+ \w+.*?\(name "([^"]*)".*?\(number "([^"]+)"', t[i:j], re.S)}
    bad = [(str(pn.num), pn.name, ref.get(str(pn.num))) for pn in esp.pins if ref.get(str(pn.num)) != pn.name]
    if bad: sys.exit(f"ESP32 pin table disagrees with KiCad's symbol: {bad}")
    print(f"ESP32 pin table matches KiCad's symbol ({len(ref)} pins)")
check_module_pins()

# PCM5102A TSSOP-20 (PW) -- datasheet SLAS859C p5 VERIFIED (was reversed: 19/20 pins wrong).
# pins 1-10 down the left, 11-20 up the right. pin3 CPGND named "GND" (ties to GND plane).
dac = ic("PCM5102A","U","Package_SO:TSSOP-20_4.4x6.5mm_P0.65mm",[
    ("1","CPVDD",PWR),("2","CAPP",PAS),("3","GND",PWR),("4","CAPM",PAS),("5","VNEG",PAS),
    ("6","OUTL",OUT),("7","OUTR",OUT),("8","AVDD",PWR),("9","AGND",PWR),("10","DEMP",INP),
    ("11","FLT",INP),("12","SCK",INP),("13","BCK",INP),("14","DIN",INP),("15","LRCK",INP),
    ("16","FMT",INP),("17","XSMT",INP),("18","LDOO",PAS),("19","DGND",PWR),("20","DVDD",PWR)],
    "DAC")

# PAM8302A MSOP-8 (PAM8302AASCR, no thermal pad) -- datasheet DS41333 p9 VERIFIED
# (was: VDD/GND swapped, VO+/VO- swapped, pin2 tied to GND but it is NC).
amp = ic("PAM8302A","U","Package_SO:MSOP-8_3x3mm_P0.65mm",[
    ("1","SD",INP),("2","NC",PAS),("3","IN+",INP),("4","IN-",INP),
    ("5","VO+",OUT),("6","VDD",PWR),("7","GND",PWR),("8","VO-",OUT)], "AMP")

# TP4056 ESOP-8  [VERIFY -- common: 1 TEMP,2 PROG,3 GND,4 VCC,5 BAT,6 STDBY,7 CHRG,8 CE,9 EP]
chg = ic("TP4056","U","Package_SO:SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.41x3.3mm",[
    ("1","TEMP",INP),("2","PROG",PAS),("3","GND",PWR),("4","VCC",PWR),("5","BAT",PWR),
    ("6","STDBY",OUT),("7","CHRG",OUT),("8","CE",INP),("9","EP",PWR)], "CHG")

# TPS63020 DSJ (VSON-14, 0.5mm pitch) -- datasheet SLVS916 VERIFIED. Custom footprint:
# KiCad's generic VSON-14 is 0.65mm pitch (wrong). EP(15)=PGND, joined to GND on the plane.
reg = ic("TPS63020","U","qurannode:TPS63020_DSJ_VSON14",[
    ("1","VINA",PWR),("2","GND",PWR),("3","FB",INP),("4","VOUT",PWR),("5","VOUT",PWR),
    ("6","L2",PAS),("7","L2",PAS),("8","L1",PAS),("9","L1",PAS),("10","VIN",PWR),
    ("11","VIN",PWR),("12","EN",INP),("13","PS/SYNC",INP),("14","PG",OUT),("15","GND",PWR)], "REG")

# USBLC6-2SC6 SOT-23-6 -- ST DocID11265 VERIFIED. pins 1&6 = one data line (I/O1),
# pins 3&4 = the other (I/O2). (Was cross-wired: D+/D- split across both lines.)
esd = ic("USBLC6-2SC6","U","Package_TO_SOT_SMD:SOT-23-6",[
    ("1","IO1",BI),("2","GND",PWR),("3","IO2",BI),("4","IO2",BI),("5","VBUS",PWR),("6","IO1",BI)],
    "ESD")

# ICS-43434 (TDK) I2S MEMS mic -- INMP441 is out-of-stock; ICS-43434 (C5656610) is the
# pin-compatible successor. KiCad Sensor_Audio symbol pinout below. Footprint ships with
# the acoustic port hole (unlike the INMP441 land).
mic = ic("ICS-43434","MK","Sensor_Audio:InvenSense_ICS-43434-6_3.5x2.65mm",[
    ("1","WS",INP),("2","L/R",INP),("3","GND",PWR),("4","SCK",INP),("5","VDD",PWR),("6","SD",OUT)],
    "MIC")

# Cell protection (DW01A + FS8205A) OMITTED: the EEMB LP603449 ships with its own integrated
# protection PCB, so an on-board series stage is redundant (extra Rds(on) loss + nuisance-trip
# risk) -- and the previous topology was wrong. Cell- ties straight to GND. To re-add, use a
# known-good ref (FS8205: 1 G1,2 S1,3 D,4 G2,5 S2,6 D; OD->cell- FET gate, OC->P- FET gate).

# Connectors (hand-soldered)
usbc = ic("USB-C-16P","J","Connector_USB:USB_C_Receptacle_XKB_U262-16XN-4BVC11",[
    ("A1","GND",PWR),("A4","VBUS",PWR),("A5","CC1",PAS),("A6","DP1",BI),("A7","DM1",BI),("A9","VBUS",PWR),("A12","GND",PWR),
    ("B1","GND",PWR),("B4","VBUS",PWR),("B5","CC2",PAS),("B6","DP2",BI),("B7","DM2",BI),("B9","VBUS",PWR),("B12","GND",PWR),
    ("SH","SH",PWR)], "USBC")
sd  = ic("microSD","J","Connector_Card:microSD_HC_Hirose_DM3AT-SF-PEJM5",[
    ("1","DAT2",BI),("2","CD/DAT3",BI),("3","CMD",BI),("4","VDD",PWR),("5","CLK",INP),
    ("6","GND",PWR),("7","DAT0",BI),("8","DAT1",BI),("SH","SH",PWR)], "SD")
# LCD input rail = the module's real 14-pin 2.54mm header, HORIZONTAL, so the LCD
# solders straight on. Pinout MEASURED from the module silkscreen (1..14).
disp= ic("LCD_HDR_1x14","J","Connector_PinHeader_2.54mm:PinHeader_1x14_P2.54mm_Horizontal",[
    ("1","VCC",PWR),("2","GND",PWR),("3","LCD_CS",INP),("4","LCD_RST",INP),("5","LCD_RS",INP),
    ("6","MOSI",INP),("7","SCK",INP),("8","LED",PWR),("9","MISO",OUT),("10","CTP_SCL",BI),
    ("11","CTP_RST",INP),("12","CTP_SDA",BI),("13","CTP_INT",OUT),("14","SD_CS",INP)], "DISP")
spk = ic("SPK_JST_PH2","J","Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",[
    ("1","P",PAS),("2","N",PAS)], "SPK")
bat = ic("BATT_JST_PH2","J","Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",[
    ("1","P",PWR),("2","N",PWR)], "BATT")
hp  = ic("TRS_3.5","J","Connector_Audio:Jack_3.5mm_PJ31060-I_Horizontal",[
    ("S","GND",PWR),("T","L",PAS),("R1","R",PAS),("R2","NC2",PAS),("TN","TN",PAS),("R1N","R1N",PAS)], "HP")
# Alps SKRHABE010 4-direction + centre-push SMD switch (LCSC C139794, machine-placed).
# Pin functions + land pattern are JLCPCB's own library part for C139794. CENTRE (2) and
# COMMON (5) matter -- the centre press is the power button. Terminal letters follow the
# Alps datasheet circuit (1 A, 2 Center, 3 C, 4 B, 5 Common, 6 D; JLCPCB's symbol swaps
# the B/D labels). Its drawing shows the four operating directions on the body
# DIAGONALS, each toward the corner its terminal exits at, so the part is mounted
# rotated 45 deg (build_board.py) with the A corner pointing up: A=up, D=down, C=left,
# B=right. Confirm at bring-up; a wrong guess is a remap in pin_config.h.
navsw = ic("SKRHABE010","SW","qurannode:SW_Alps_SKRHABE010",[
    ("1","A",PAS),("2","CEN",PAS),("3","C",PAS),("4","B",PAS),("5","COM",PAS),("6","D",PAS),
    ("7","FR1",PAS),("8","FR2",PAS)], "NAV")
rstsw = ic("RST","SW","Button_Switch_SMD:SW_SPST_TL3342",[("1","1",PAS),("2","2",PAS)], "RST")
bootsw= ic("BOOT","SW","Button_Switch_SMD:SW_SPST_TL3342",[("1","1",PAS),("2","2",PAS)], "BOOT")
# soft-latch power (replaces the mechanical on/off switch): center D-pad turns on,
# ESP32 latches itself on via PWR_HOLD (GPIO48) and can power down in software.
qpwr = ic("AO3401A_PFET","Q","Package_TO_SOT_SMD:SOT-23",[("1","G",INP),("2","S",PAS),("3","D",PAS)],"QPWR")
qhold= ic("2N7002_NFET","Q","Package_TO_SOT_SMD:SOT-23",[("1","G",INP),("2","S",PAS),("3","D",PAS)],"QHOLD")
dbtn = ic("BAT54","D","Diode_SMD:D_SOD-323",[("1","K",PAS),("2","A",PAS)],"DBTN")
dsns = ic("BAT54","D","Diode_SMD:D_SOD-323",[("1","K",PAS),("2","A",PAS)],"DSNS")
# USB power-on: VBUS present forces the latch on (see POWER), so the board runs --
# and stays up through resets / the ROM download mode -- whenever USB is plugged in.
qvbus= ic("2N7002_NFET","Q","Package_TO_SOT_SMD:SOT-23",[("1","G",INP),("2","S",PAS),("3","D",PAS)],"QVBUS")

# ==================================================================== POWER
usbc["VBUS"] += VBUS; usbc["GND"] += GND; usbc["SH"] += GND
Rcc1=R(value="5k1",tag="Rcc1"); Rcc2=R(value="5k1",tag="Rcc2")
usbc["CC1"]+=Rcc1[1]; Rcc1[2]+=GND; usbc["CC2"]+=Rcc2[1]; Rcc2[2]+=GND
near(Rcc1,usbc,"A5"); near(Rcc2,usbc,"B5")
# D+ taps line I/O1 (esd pins 1&6), D- taps line I/O2 (pins 3&4). Tie both Type-C sides
# (DP1/DP2, DM1/DM2) so USB data works in either cable orientation.
usbc["DP1"]+=n["USB_DP"]; usbc["DP2"]+=n["USB_DP"]; esd["IO1"]+=n["USB_DP"]
usbc["DM1"]+=n["USB_DM"]; usbc["DM2"]+=n["USB_DM"]; esd["IO2"]+=n["USB_DM"]
esd["VBUS"]+=VBUS; esd["GND"]+=GND
Cvbus=C4(value="100n",tag="Cvbus"); Cvbus[1]+=VBUS; Cvbus[2]+=GND; near(Cvbus,esd,5)

# charger
chg["VCC"]+=VBUS; chg["CE"]+=VBUS; chg["BAT"]+=VBAT; chg["GND"]+=GND; chg["EP"]+=GND
Cin=C8(value="10u",tag="Cchgin"); Cin[1]+=VBUS; Cin[2]+=GND; near(Cin,chg,4)
Cbat=C8(value="10u",tag="Cchgbat"); Cbat[1]+=VBAT; Cbat[2]+=GND; near(Cbat,chg,5)
# PROG = 1k + 1k = 2k -> 600 mA (~0.55C for the 1100 mAh LP603449; was 1k2 = 1 A, too
# hard on the cell and on a 500 mA USB port). Two 1k in series reuse a BOM line.
Rprog=R(value="1k",tag="Rprog"); Rprog2=R(value="1k",tag="Rprog2")
chg["PROG"]+=Rprog[1]; Rprog[2]+=Rprog2[1]; Rprog2[2]+=GND
near(Rprog,chg,2); near(Rprog2,Rprog,2)
Rt1=R(value="10k",tag="Rtemp1"); Rt2=R(value="10k",tag="Rtemp2")
chg["TEMP"]+=Rt1[1],Rt2[1]; Rt1[2]+=VBUS; Rt2[2]+=GND
near(Rt1,chg,1); near(Rt2,chg,1)
chg["CHRG"]+=n["CHG_CHRG"]; chg["STDBY"]+=n["CHG_STBY"]
Dc=LED(value="red",tag="Dchrg"); Rc=R(value="1k",tag="Rchrg"); Dc["A"]+=VBUS; Dc["K"]+=Rc[1]; Rc[2]+=n["CHG_CHRG"]; near(Rc,chg,7); near(Dc,Rc,1)
Ds=LED(value="grn",tag="Dstby"); Rs=R(value="1k",tag="Rstby"); Ds["A"]+=VBUS; Ds["K"]+=Rs[1]; Rs[2]+=n["CHG_STBY"]; near(Rs,chg,6); near(Ds,Rs,1)

# Battery JST: cell+ = VBAT, cell- = GND (the LP603449's own protection PCB sits at the cell).
bat["P"]+=VBAT; bat["N"]+=GND

# soft-latch power path: Q_PWR (P-FET) VBAT -> VSYS, gate PWR_G (held off by R_G).
qpwr["S"]+=VBAT; qpwr["D"]+=VSYS; qpwr["G"]+=n["PWR_G"]
Rgl=R(value="100k",tag="Rglatch"); Rgl[1]+=VBAT; Rgl[2]+=n["PWR_G"]; near(Rgl,qpwr,1)
# press-hold centre D-pad: NAV_MID -> GND (via switch COM) pulls PWR_G low through the
# Schottky -> Q_PWR on. A SECOND Schottky feeds the button to GPIO21 (NAV_SNS): without
# it VBAT leaked through R_G + D_BTN into the unpowered ESP32's GPIO21 clamp diode, which
# dragged PWR_G low and turned Q_PWR back on (device could never switch off). Both
# cathodes sit on the switch; GPIO21 reads ~0.3 V (LOW) when pressed, pull-up otherwise.
dbtn["A"]+=n["PWR_G"]; dbtn["K"]+=n["NAV_MID"]; near(dbtn,qpwr,1)
dsns["A"]+=n["NAV_SNS"]; dsns["K"]+=n["NAV_MID"]; near(dsns,dbtn,1)
# ESP32 latches on: PWR_HOLD (GPIO48) -> Q_HOLD (N-FET) pulls PWR_G low; drop it to power off.
qhold["D"]+=n["PWR_G"]; qhold["S"]+=GND; qhold["G"]+=n["HOLD_G"]
Rh=R(value="10k",tag="Rhold"); Rh[1]+=n["PWR_HOLD"]; Rh[2]+=n["HOLD_G"]
Rhpd=R(value="100k",tag="Rholdpd"); Rhpd[1]+=n["HOLD_G"]; Rhpd[2]+=GND
near(qhold,qpwr,1); near(Rh,qhold,1); near(Rhpd,qhold,1)
# USB plugged in -> Q_VBUS pulls PWR_G low too. GPIO48 floats during every reset and in
# the ROM bootloader, which used to drop the latch mid-flash; now esptool auto-reset,
# esp_restart() and the OTA reboot all keep power while on USB. Gate = VBUS*100k/110k.
qvbus["D"]+=n["PWR_G"]; qvbus["S"]+=GND; qvbus["G"]+=n["VBUS_ON"]
Rvon1=R(value="10k",tag="Rvbuson1"); Rvon1[1]+=VBUS; Rvon1[2]+=n["VBUS_ON"]
Rvon2=R(value="100k",tag="Rvbuson2"); Rvon2[1]+=n["VBUS_ON"]; Rvon2[2]+=GND
near(qvbus,qpwr,1); near(Rvon1,qvbus,1); near(Rvon2,qvbus,1)
esp["IO48"]+=n["PWR_HOLD"]

# buck-boost -> +3V3
reg["VIN"]+=VSYS; reg["VINA"]+=VSYS; reg["EN"]+=VSYS; reg["PS/SYNC"]+=GND
reg["GND"]+=GND; reg["VOUT"]+=V3
L1=Lp(value="1u5",tag="L1"); reg["L1"]+=L1[1]; reg["L2"]+=L1[2]
Rfb1=R(value="560k",tag="Rfb1"); Rfb2=R(value="100k",tag="Rfb2")
reg["FB"]+=Rfb1[2],Rfb2[1]; Rfb1[1]+=V3; Rfb2[2]+=GND
Rpg=R(value="100k",tag="Rpg"); reg["PG"]+=Rpg[1]; Rpg[2]+=V3; reg["PG"]+=n["PG"]
Cvin1=C8(value="10u",tag="Cvin1"); Cvin1[1]+=VSYS; Cvin1[2]+=GND
Cvin2=C8(value="10u",tag="Cvin2"); Cvin2[1]+=VSYS; Cvin2[2]+=GND
Cvo1=C8(value="22u",tag="Cvo1"); Cvo1[1]+=V3; Cvo1[2]+=GND
Cvo2=C8(value="22u",tag="Cvo2"); Cvo2[1]+=V3; Cvo2[2]+=GND
# datasheet (SLVS916) typical circuit: 3 x 22u on VOUT (~30u effective after DC-bias
# derating) and 0.1u right at VINA, the control-stage supply.
Cvo3=C8(value="22u",tag="Cvo3"); Cvo3[1]+=V3; Cvo3[2]+=GND
Cvina=C4(value="100n",tag="Cvina"); Cvina[1]+=VSYS; Cvina[2]+=GND
# layout-critical (2.4 MHz, amps): inductor on the switch pins, caps on VIN/VOUT, FB
# divider on the FB pin -- in that priority.
near(L1,reg,8); near(Cvin1,reg,10); near(Cvo1,reg,4); near(Cvina,reg,1); near(Cvin2,reg,11); near(Cvo2,reg,5)
near(Cvo3,reg,5)
near(Rfb1,reg,3); near(Rfb2,reg,3); near(Rpg,reg,14)

# ==================================================================== MCU
esp["3V3"]+=V3; esp["EN"]+=n["EN"]
for g in ("1","40","41"): esp[g]+=GND
Cbulk=C8(value="22u",tag="Cesp"); Cbulk[1]+=V3; Cbulk[2]+=GND
Cdec=C4(value="100n",tag="Cespd"); Cdec[1]+=V3; Cdec[2]+=GND
Ren=R(value="10k",tag="Ren"); Ren[1]+=V3; Ren[2]+=n["EN"]
Cen=C4(value="1u",tag="Cen"); Cen[1]+=n["EN"]; Cen[2]+=GND
near(Cdec,esp,2); near(Cbulk,esp,2); near(Cen,esp,3); near(Ren,esp,3)
rstsw["1"]+=n["EN"]; rstsw["2"]+=GND
Rio0=R(value="10k",tag="Rio0"); Rio0[1]+=V3; Rio0[2]+=n["IO0"]; esp["IO0"]+=n["IO0"]; near(Rio0,esp,27)
bootsw["1"]+=n["IO0"]; bootsw["2"]+=GND
# UART0 on bare test pads: the only way in if USB ever fails to enumerate (ROM log,
# esptool over a 3V3 USB-serial dongle together with the RST/BOOT buttons).
tptx = ic("TP_TX","TP","TestPoint:TestPoint_Pad_D1.5mm",[("1","1",PAS)],"TPTX")
tprx = ic("TP_RX","TP","TestPoint:TestPoint_Pad_D1.5mm",[("1","1",PAS)],"TPRX")
esp["TXD0"]+=n["DBG_TX"]; tptx["1"]+=n["DBG_TX"]; near(tptx,esp,37)
esp["RXD0"]+=n["DBG_RX"]; tprx["1"]+=n["DBG_RX"]; near(tprx,esp,36)
# USB
esp["IO19"]+=n["USB_DM"]; esp["IO20"]+=n["USB_DP"]
# I2S out / mic / SPI / touch / SD / nav / amp -- by GPIO
esp["IO4"]+=n["I2S_BCK"]; esp["IO5"]+=n["I2S_WS"]; esp["IO6"]+=n["I2S_DATA"]
esp["IO7"]+=n["MIC_SCK"]; esp["IO8"]+=n["MIC_WS"]; esp["IO9"]+=n["MIC_SD"]
esp["IO10"]+=n["DISP_CS"]; esp["IO11"]+=n["DISP_MOSI"]; esp["IO12"]+=n["DISP_CLK"]
esp["IO13"]+=n["DISP_DC"]; esp["IO14"]+=n["DISP_RST"]; esp["IO15"]+=n["DISP_BL"]
esp["IO16"]+=n["TOUCH_SDA"]; esp["IO17"]+=n["TOUCH_SCL"]
esp["IO1"]+=n["SD_CS"]; esp["IO2"]+=n["SD_MOSI"]; esp["IO42"]+=n["SD_CLK"]; esp["IO41"]+=n["SD_MISO"]
esp["IO40"]+=n["NAV_UP"]; esp["IO39"]+=n["NAV_DN"]; esp["IO38"]+=n["NAV_L"]
esp["IO47"]+=n["NAV_R"]; esp["IO21"]+=n["NAV_SNS"]; esp["IO18"]+=n["AMP_EN"]
# Headphone-detect on GPIO46 (module pin 16). GPIO46 is a strapping pin; the detect
# network's 1M pull-up loses to its reset pull-down, so it straps LOW (see AUDIO OUT).
esp["IO46"]+=n["HP_DET"]
# battery voltage sense: VSYS -> 100k/100k divider -> GPIO3 (ADC1_CH2) + 100nF filter.
# Reads VBAT/2 when the device is on; scale x2 in firmware. GPIO3 is a strapping pin.
esp["IO3"]+=n["VBAT_SENSE"]
Rbs1=R(value="100k",tag="Rbsns1"); Rbs1[1]+=VSYS; Rbs1[2]+=n["VBAT_SENSE"]
Rbs2=R(value="100k",tag="Rbsns2"); Rbs2[1]+=n["VBAT_SENSE"]; Rbs2[2]+=GND
Cbs=C4(value="100n",tag="Cbsns"); Cbs[1]+=n["VBAT_SENSE"]; Cbs[2]+=GND
near(Cbs,esp,15); near(Rbs2,esp,15); near(Rbs1,esp,15)

# ==================================================================== AUDIO OUT
for p in ("DVDD","AVDD","CPVDD"): dac[p]+=V3
dac["DGND"]+=GND; dac["AGND"]+=GND; dac["GND"]+=GND
Ccp=C6(value="2u2",tag="Ccap"); dac["CAPP"]+=Ccp[1]; dac["CAPM"]+=Ccp[2]; near(Ccp,dac,2)
Cvn=C6(value="2u2",tag="Cvneg"); dac["VNEG"]+=Cvn[1]; Cvn[2]+=GND; near(Cvn,dac,5)
for tg,pad in (("Cdac1",20),("Cdac2",8),("Cdac3",1)):      # DVDD / AVDD / CPVDD
    cc=C4(value="100n",tag=tg); cc[1]+=V3; cc[2]+=GND; near(cc,dac,pad)
Cldo=C4(value="1u",tag="Cldoo"); dac["LDOO"]+=Cldo[1]; Cldo[2]+=GND; near(Cldo,dac,18)
Cdb=C8(value="10u",tag="Cdacbulk"); Cdb[1]+=V3; Cdb[2]+=GND; near(Cdb,dac,8)
dac["SCK"]+=GND; dac["FMT"]+=GND; dac["FLT"]+=GND; dac["DEMP"]+=GND
Rxs=R(value="10k",tag="Rxsmt"); dac["XSMT"]+=Rxs[1]; Rxs[2]+=V3; near(Rxs,dac,17)
dac["BCK"]+=n["I2S_BCK"]; dac["LRCK"]+=n["I2S_WS"]; dac["DIN"]+=n["I2S_DATA"]
dac["OUTL"]+=n["OUTL"]; dac["OUTR"]+=n["OUTR"]
# line-out series R to the jack. NO DC-block caps: the PCM5102A output is already
# ground-centred (charge pump), and 100R + 2u2 into 32-ohm headphones was a ~550 Hz
# high-pass (no bass).
RolL=R(value="100R",tag="RolL"); RolR=R(value="100R",tag="RolR")
n["OUTL"]+=RolL[1]; RolL[2]+=n["HP_L"]
n["OUTR"]+=RolR[1]; RolR[2]+=n["HP_R"]
near(RolL,dac,6); near(RolR,dac,7)
hp["L"]+=n["HP_L"]; hp["R"]+=n["HP_R"]; hp["GND"]+=GND
# Ring-2 contact -> GND too. With a plain 3-pole plug it lands on the sleeve anyway; with
# a 4-pole phone headset (CTIA: tip L, ring R, ring-2 GND, sleeve mic) it IS the ground,
# and leaving it open returned the audio through the mic capsule (thin, vocals cancel).
hp["NC2"]+=GND
# Headphone-insert detect: the jack's tip-switch (TN) opens when a plug is inserted.
# No plug: the switch ties TN to the tip, i.e. to the audio itself (+/-3 V at full
# scale, 0 V average) -- it must NOT reach GPIO46 directly (negative swings would
# forward-bias the pin's clamp, positive peaks would read as "plug in"). So:
#   TN -> 100k -> HP_DET, 1M pull-up, 1u to GND  (low-pass ~1.7 Hz)
# No plug -> ~0.3 V +/- ripple = LOW. Plug in -> switch open -> 1M charges 1u -> HIGH
# after ~1.5 s. The 1M also loses to GPIO46's reset pull-down, so the strap reads LOW
# (normal ROM messages / BOOT-button download) even with headphones plugged in.
hp["TN"]+=n["HP_SW"]
Rhser=R(value="100k",tag="Rhpser"); Rhser[1]+=n["HP_SW"]; Rhser[2]+=n["HP_DET"]; near(Rhser,hp,"TN")
Rhpu=R(value="1M",tag="Rhpdet"); Rhpu[1]+=n["HP_DET"]; Rhpu[2]+=V3; near(Rhpu,Rhser,2)
Chp=C4(value="1u",tag="Chpdet"); Chp[1]+=n["HP_DET"]; Chp[2]+=GND; near(Chp,Rhser,2)
Rhtip=R(value="20k",tag="Rhptip"); Rhtip[1]+=n["HP_L"]; Rhtip[2]+=GND; near(Rhtip,hp,"T")
# amp: sum L+R into IN+. The amp sits at the SPEAKER connector (short class-D outputs,
# ferrites at the amp); the long run back to the DAC is the low-impedance OUTL/OUTR
# pair, with the summing resistors + coupling caps at the amp input.
# Gain (PAM8302A datasheet): A = 150k / (10k internal + Rin). The DAC is 2.1 Vrms at
# full scale and the bridge clips near 2.8 Vrms on a full cell, so the old 2 x 20k
# (Rin = 10k -> A = 7.5) clipped everything above -15 dBFS. 2 x 100k -> Rin = 50k ->
# A = 2.5 (+8 dB): full output about 5 dB below digital full scale. IN- gets the same
# 50k (2 x 100k in parallel) so the differential input stays balanced. Louder/quieter =
# change these four resistors together.
RsumL=R(value="100k",tag="RsumL"); RsumR=R(value="100k",tag="RsumR")
Rinn1=R(value="100k",tag="Rinn1"); Rinn2=R(value="100k",tag="Rinn2")
Cinp=C4(value="470n",tag="Campin"); Cinn=C4(value="470n",tag="Campinn")
n["OUTL"]+=RsumL[1]; n["OUTR"]+=RsumR[1]; RsumL[2]+=n["AIN"]; RsumR[2]+=n["AIN"]
n["AIN"]+=Cinp[1]; Cinp[2]+=amp["IN+"]
amp["IN-"]+=Cinn[1]; Cinn[2]+=n["AINN"]
Rinn1[1]+=n["AINN"]; Rinn1[2]+=GND; Rinn2[1]+=n["AINN"]; Rinn2[2]+=GND
amp["VDD"]+=VSYS; amp["GND"]+=GND   # PAM8302A MSOP-8 has a single GND (pin7); pin2 is NC
Camp=C8(value="10u",tag="Campvdd"); Camp[1]+=VSYS; Camp[2]+=GND
Campd=C4(value="100n",tag="Campd"); Campd[1]+=VSYS; Campd[2]+=GND
near(Campd,amp,6); near(Camp,amp,6); near(Cinp,amp,3); near(Cinn,amp,4)
near(RsumL,Cinp,1); near(RsumR,Cinp,1); near(Rinn1,Cinn,2); near(Rinn2,Cinn,2)
amp["SD"]+=n["AMP_EN"]; Rsd=R(value="100k",tag="Rampsd"); Rsd[1]+=n["AMP_EN"]; Rsd[2]+=GND; near(Rsd,amp,1)
# ferrite + speaker
Fp=FB(value="600R",tag="Fbp"); Fn=FB(value="600R",tag="Fbn")
amp["VO+"]+=Fp[1]; Fp[2]+=n["SPK_P"]; amp["VO-"]+=Fn[1]; Fn[2]+=n["SPK_N"]
spk["P"]+=n["SPK_P"]; spk["N"]+=n["SPK_N"]; near(Fp,amp,5); near(Fn,amp,8)

# ==================================================================== MIC
mic["VDD"]+=V3; mic["GND"]+=GND; mic["L/R"]+=GND
mic["SCK"]+=n["MIC_SCK"]; mic["WS"]+=n["MIC_WS"]; mic["SD"]+=n["MIC_SD"]
Cmic=C4(value="100n",tag="Cmic"); Cmic[1]+=V3; Cmic[2]+=GND; near(Cmic,mic,5)

# ==================================================================== DISPLAY
disp["VCC"]+=V3; disp["GND"]+=GND
disp["LCD_CS"]+=n["DISP_CS"]; disp["MOSI"]+=n["DISP_MOSI"]; disp["SCK"]+=n["DISP_CLK"]
disp["LCD_RS"]+=n["DISP_DC"]; disp["LCD_RST"]+=n["DISP_RST"]
disp["CTP_SDA"]+=n["TOUCH_SDA"]; disp["CTP_SCL"]+=n["TOUCH_SCL"]; disp["CTP_RST"]+=n["DISP_RST"]
# pin 9 MISO, 13 CTP_INT, 14 SD_CS (module's onboard microSD + touch IRQ) left open:
# we use the mainboard microSD (J2) and poll touch (no free GPIO). See note in DESIGN.md.
Rts=R(value="4k7",tag="Rtsda"); Rts[1]+=n["TOUCH_SDA"]; Rts[2]+=V3; near(Rts,disp,12)
Rtc=R(value="4k7",tag="Rtscl"); Rtc[1]+=n["TOUCH_SCL"]; Rtc[2]+=V3; near(Rtc,disp,10)
# backlight: GPIO15 (LEDC PWM, active-high) drives the module's LED pin through 100R --
# exactly the proven prototype wiring (hardware/prototype/PINOUT.md). The module's LED
# pin is a logic input to its own backlight driver. (The old low-side 2N7002 could only
# pull LED low: dark screen, or inverted PWM on modules with a pull-up.)
Rbl=R(value="100R",tag="Rbl"); Rbl[1]+=n["DISP_BL"]; Rbl[2]+=n["LCD_LED"]; disp["LED"]+=n["LCD_LED"]
near(Rbl,disp,8)
# keep the backlight off while GPIO15 floats (reset, boot, deep sleep) instead of
# letting the module's LED input drift.
Rblpd=R(value="100k",tag="Rblpd"); Rblpd[1]+=n["LCD_LED"]; Rblpd[2]+=GND; near(Rblpd,disp,8)
Cdisp=C8(value="10u",tag="Cdisp"); Cdisp[1]+=V3; Cdisp[2]+=GND; near(Cdisp,disp,1)

# ==================================================================== microSD
sd["VDD"]+=V3; sd["GND"]+=GND; sd["SH"]+=GND
sd["CMD"]+=n["SD_MOSI"]; sd["CLK"]+=n["SD_CLK"]; sd["DAT0"]+=n["SD_MISO"]; sd["CD/DAT3"]+=n["SD_CS"]
Csdd=C4(value="100n",tag="Csdd"); Csdd[1]+=V3; Csdd[2]+=GND; near(Csdd,sd,4)
Csd=C8(value="10u",tag="Csd"); Csd[1]+=V3; Csd[2]+=GND; near(Csd,sd,4)
for name,tg,pad in [("SD_CS","Rsdcs",2),("SD_MOSI","Rsdmosi",3),("SD_MISO","Rsdmiso",7)]:
    rr=R(value="10k",tag=tg); rr[1]+=n[name]; rr[2]+=V3; near(rr,sd,pad)
# DAT1/DAT2 are unused in SPI mode but must not float (card-side inputs; some cards
# misbehave or draw extra current): pull both up.
for pin,name,tg,pad in [("DAT1","SD_D1","Rsdd1",8),("DAT2","SD_D2","Rsdd2",1)]:
    rr=R(value="10k",tag=tg); sd[pin]+=n[name]; rr[1]+=n[name]; rr[2]+=V3; near(rr,sd,pad)

# ==================================================================== NAV
navsw["A"]+=n["NAV_UP"]; navsw["D"]+=n["NAV_DN"]; navsw["C"]+=n["NAV_L"]
navsw["B"]+=n["NAV_R"]; navsw["CEN"]+=n["NAV_MID"]; navsw["COM"]+=GND
navsw["FR1"]+=GND; navsw["FR2"]+=GND          # metal frame tabs

generate_netlist(file_="qurannode.net")
print("wrote qurannode.net")

# placement hints for build_board.py: [ref, target ref, target pad] in priority order,
# plus tag -> ref so build_board can pin the second-tier ICs without hardcoding refs.
import json
ALL = [esp,dac,amp,chg,reg,esd,mic,usbc,sd,disp,spk,bat,hp,navsw,rstsw,bootsw,qpwr,qhold,qvbus]
json.dump({"near": [[p.ref, t.ref, pad] for p,t,pad in HINTS],
           "tag":  {str(p.tag): p.ref for p in ALL}},
          open("placement_hints.json","w"), indent=1)
print(f"wrote placement_hints.json ({len(HINTS)} hints)")
